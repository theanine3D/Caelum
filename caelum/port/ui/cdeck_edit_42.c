/* Batch42: deck selection and online window input, measurement and drawing. */
#include "port.h"
#include <math.h>
#define C42(off) g_f32(ctx,GUEST_R2-(off))

/* Deck editor (TCDeckEdit) object fields. */
enum {
 DECK_FLAGS=0x2558,           /* bit field: 0x20 grid repeat, 0x40/0x2000 mode requests */
 DECK_GRID_REPEAT_A=0x2568,   /* grid cursor repeat counters, cleared when no direction is held */
 DECK_GRID_REPEAT_B=0x256C,
 DECK_OUTLINE_STYLE=0x2560,   /* index into the outline layer table */
 DECK_OUTLINE_TASK=0x24DC,    /* draw-line task of the selection outline */
 DECK_OUTLINE_LAYER=0x24CC,   /* layer the outline is placed relative to */
 DECK_OUTLINE_ENABLED=0xD34,
 DECK_TOGGLE_FLAG=0xC18,
 DECK_RETURN_FLAG=0xCF4,
 DECK_LIST_KIND=0xC24,        /* which card-kind list is shown (0 or 1 hide kinds 3 / 2) */
 DECK_FIRST_POSITIONS=0xC28,  /* list positions of the four special cards */
 DECK_COUNTS_B=0xD3C,         /* per-card count table (second table) */
 DECK_WHEEL_CARD=0x1900,
 DECK_CHILD_STATE=0x62C,      /* child transition state */
 DECK_ACTION=0x630,           /* selected action id */
 DECK_SCREEN_INDEX=0x61C,
 DECK_MENU_MODE=0x624
};
/* Character-selection sub-menu (SelectChara) fields. */
enum {
 SELCHARA_STATE=0x13C, SELCHARA_FLAGS=0x138, CHARA_FADE_TIMER=0x120, CHARA_AE_PACKAGE=0x9C,
 SELCHARA_TYPE_LAYER=0xB8, SELCHARA_CONTROL=0xC4, CHARA_FAILED=0xD4, CHARA_DONE=0xD0
};
/* Information board window fields. */
enum { BOARD_STATE=0x1C, BOARD_OWNER=0x28, BOARD_MAIN_MENU=0x2C, BOARD_PLAYER_LIST=0x30, BOARD_SIDE_WINDOW=0x34, BOARD_KEYBOARD=0x3C, BOARD_REQUEST=0x40 };
/* Float constants in the r2 pool (GUEST_R2 - offset). */
enum {
 POOL_F32_0_0=0x5DDC,   /* f32 0.0 */
 POOL_F32_1E7=0x5DD8,   /* f32 10000000.0: no wrap limit */
 POOL_F32_0_5=0x5DC4,   /* f32 0.5 */
 POOL_F32_M1_0=0x6264,  /* f32 -1.0 */
 POOL_F32_64_0=0x6230,  /* f32 64.0 */
 POOL_F32_32_0=0x624C,  /* f32 32.0: panel cap size */
 POOL_F32_1_256=0x6254, /* f32 0.00390625: texel to uv scale */
 POOL_F32_0_999=0x3C08, /* f32 0.999: outline depth */
 POOL_F32_0_5B=0x3C04,  /* f32 0.5 */
 POOL_F32_1_0=0x3C10,   /* f32 1.0 */
 POOL_F32_255_0=0x3C00, /* f32 255.0: alpha scale */
 POOL_F32_19_0=0x3BFC,  /* f32 19.0: outline inset */
 POOL_F32_0_8=0x3C78,   /* f32 0.8: outline depth */
 POOL_F32_19_0B=0x3C74, /* f32 19.0 */
 POOL_F32_10_0=0x5DD4,  /* f32 10.0: small-font space width */
 POOL_F32_18_0=0x5DCC,  /* f32 18.0: normal-font space width */
 POOL_F32_13_0=0x5DD0,  /* f32 13.0: small-font line height */
 POOL_F32_20_0=0x5DC8,  /* f32 20.0: normal-font line height */
 POOL_F32_7_5_CHOICE=0x6150, /* f32 7.5: age at which choice-window cursor widgets start animating */
 POOL_F32_7_5_VMENU_B=0x6168, /* f32 7.5: same threshold, alternate vertical menu */
 POOL_F32_7_5_VMENU=0x5C14,   /* f32 7.5: same threshold, vertical menu */
 POOL_F32_0_2242=0x6260, /* f32 0.22425: depth bias of the cursor bar */
 POOL_F32_16_0=0x6258,  /* f32 16.0: cursor bar end-cap width */
 POOL_F32_2_0=0x625C,   /* f32 2.0: cursor bar edge overhang */
 POOL_F32_18_0B=0x6250, /* f32 18.0: cursor bar texture height */
 POOL_F32_0_5C=0x623C,  /* f32 0.5 */
 POOL_F32_0_0B=0x6274,  /* f32 0.0 */
 POOL_F32_96_0=0x61C4,  /* f32 96.0: panel middle slice span */
 POOL_F32_0_375=0x61D4, /* f32 0.375: panel bottom cap v */
 POOL_F32_0_125=0x61D8, /* f32 0.125: panel body slice u */
 POOL_F32_0_25=0x6218   /* f32 0.25: panel body slice v */
};
/* Pad button masks used by the menu windows. */
#define PADBTN_CANCEL 2
#define PADBTN_CONFIRM 4
#define PADBTN_UP 0x10
#define PADBTN_DOWN 0x20
#define PADMASK_UP_STICK 0x04000010u    /* up button or stick up */
#define PADMASK_DOWN_STICK 0x08000020u  /* down button or stick down */
/* Common window (TWindow) fields. */
enum {
 WINDOW_SENDER=0x20,     /* s16 id resolving to the pad slot that drives this window */
 WINDOW_PARTS=0x24,      /* window parts block passed to WinParts_DrawAll */
 WINDOW_AGE=0x60,        /* s32 age counter, drives the cursor-widget animation */
 WINDOW_FLAGS=0x74       /* u16: 0x10 = no stick repeat, 0x200 = plain direction masks */
};
enum { WINFLAG_NO_STICK_REPEAT=0x10, WINFLAG_PLAIN_DIRS=0x200 };
/* Live card list (deck editor) fields and card record fields. */
enum { LCL_MODE=0x40, LCL_SLOT_VALIDATOR=0x48, LCL_COUNTS_A=0x50, CARD_REC_KIND=0x44, CARD_ID_LIMIT=0x2F0 };
/* TWindowText fields. */
enum { TEXT_FLAGS=2, TEXT_WIDTH=0x14, TEXT_HEIGHT=0x18, TEXT_STRING=0x24 };
enum { TEXTFLAG_SMALL_FONT=4, TEXTFLAG_NO_WRAP=0x40, TEXTFLAG_NEWLINE_ADVANCES=0x80 };
enum { MW_STK_CHAR=8, MW_STK_DBCS_OK=0xC, MW_STK_CVT=0x10 };   /* MeasureWrap stack slots */
/* Sprite quad layout (f32 x0, y0, x1, y1, u0, v0, u1, v1). */
enum { SPR_Y0=4, SPR_X1=8, SPR_Y1=12, SPR_U0=16, SPR_V0=20, SPR_U1=24, SPR_V1=28 };
/* Menu cursor bar window / row rect fields. */
enum { CBAR_ROW=0x30, CBAR_X=0x10, CBAR_Y=0x14, CBAR_WIDTH=0x18, CBAR_DEPTH=0x38, CBAR_RECT_Y=0x10, CBAR_RECT_HEIGHT=0x18 };
enum { CBAR_STK_UV_NORMAL=8, CBAR_STK_UV_SELECTED=0x10, CBAR_STK_QUAD=0x20 };
/* WinBar panel fields (window + rect). */
enum { PANEL_HEIGHT=0x50, PANEL_RECT_Y=4, PANEL_RECT_SCALE_CENTER=0x24, PANEL_RECT_SCALE=0x2C, PANEL_RECT_COLOR=0x34, PANEL_STK_QUAD=8 };
/* Array object (32 slots) fields. */
enum { ARRAY_SLOTS=0x30, ARRAY_COUNT=0xB0 };
/* TObject header, TCDeckEdit / SelectChara fields and card record fields shared with the other port files. */
enum { TOBJ_FLAGS=4, TOBJ_PARENT=0x10, TOBJ_VTABLE=0x18, AE_ELEM=0x1C };
enum { DECKEDIT_ROOT_LAYER=0x60, DECKEDIT_LAYER_A=0x68, DECKEDIT_LAYER_B=0x6C, CDE_CURSOR=0x84, DECKEDIT_SELKIND_MENU=0x98,
 DECKEDIT_SELCHARA_MENU=0xA0, DECKEDIT_DECK_LAYER=0xB0, DECKEDIT_SELECTED_CHARA=0xC0, DECKEDIT_CARD_VIEWER=0x24,
 DECKEDIT_XFORM_288=0x288, DECKEDIT_XFORM_28C=0x28C, SUBDECK_ARG_B=0x3C };
enum { SELCHARA_KIND=0x1C, SELCHARA_CHARA=0x20, SELCHARA_LAYERS=0xA0 };
enum { CARDREC_RARITY=0x93, CARDREC_CATEGORY=0x96, PADR_CSTICK_Y=0x1A };

static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 at,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,at,x.u);}
static f32 cv42(CPUState* ctx,u32 at,u32 low,u32 bias){
 union{u64 u;f64 d;}x={((u64)0x43300000u<<32)|low},b={((u64)g_u32(ctx,bias)<<32)|g_u32(ctx,bias+4)};
 g_w32(ctx,at,0x43300000u);g_w32(ctx,at+4,low);return (f32)(x.d-b.d);
}
static u32 trunc42(CPUState* ctx,u32 at,f32 value){u64 bits;union{f64 d;u64 u;}x;x.d=value;if(ppc_fctiw(ctx,value,true,&bits))x.u=bits;g_w32(ctx,at,(u32)(x.u>>32));g_w32(ctx,at+4,(u32)x.u);return (u32)x.u;}
static void play_sound(CPUState* ctx,u32 id){guest_call(ctx,PSO3_SE_Play_80130608,id,0,0,0);}
static void delete42(CPUState* ctx,u32 at){u32 p=g_u32(ctx,at);if(p){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,p);g_w32(ctx,at,0);}}
static void close42(CPUState* ctx,u32 at){u32 p=g_u32(ctx,at);if(p){guest_call(ctx,PSO3_Window_Close,p);g_w32(ctx,at,0);}}

/* TCDeckEdit fields (named in readability round 3). */
enum {
    DECKEDIT_MENU_ARG = 0xBC,   /* u32 ctor r5 argument, handed to sub-menus */
};

/** 8027B828 PSO3_TCDeckEdit_OpenSelectCharaSubMenu (159 instructions). Open and drive the character-selection child, preserving deck ownership and selection. */
void port_TCDeckEdit_OpenSelectCharaSubMenu(CPUState* ctx){
 u32 self=ctx->gpr[3];
 /* +62C is the child transition state; +630 identifies the selected action. */
 switch(g_s32(ctx,self+DECK_CHILD_STATE)){
 /* idle: start the transition unless a child exists */
 case 0:if(!g_u32(ctx,self+DECKEDIT_DECK_LAYER))guest_call(ctx,PSO3_Set62C_8027e174,self,1);break;
 case 1:
  /* action 7 and 5 create the deck child, 6 the alternate child, 2 jumps to the name step */
  if(guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,7)){
   u32 deck=guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk2,self,g_u32(ctx,self+DECK_SCREEN_INDEX));
   g_w32(ctx,self+DECKEDIT_DECK_LAYER,guest_call(ctx,PSO3_TCCAeObjDeck_CreateThunk,deck,g_u32(ctx,self+DECKEDIT_ROOT_LAYER)));guest_call(ctx,PSO3_Set62C_8027e174,self,2);
  }
  if(guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,5)){
   u32 deck=guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk2,self,g_u32(ctx,self+DECK_SCREEN_INDEX));
   g_w32(ctx,self+DECKEDIT_DECK_LAYER,guest_call(ctx,PSO3_TCCAeObjDeck_CreateThunk,deck,g_u32(ctx,self+DECKEDIT_ROOT_LAYER)));guest_call(ctx,PSO3_Set62C_8027e174,self,2);
  }else if(guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,6)){
   u32 deck=guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk3,self),text=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x27,0xC);
   g_w32(ctx,self+DECKEDIT_DECK_LAYER,guest_call(ctx,PSO3_TCCAeObjDeck_CreateAlt,self,g_u32(ctx,self+DECKEDIT_ROOT_LAYER),text,0,deck,0));guest_call(ctx,PSO3_Set62C_8027e174,self,4);
  }else if(guest_call(ctx,PSO3_TCDeckEdit_IsState630,self,2))guest_call(ctx,PSO3_Set62C_8027e174,self,5);
  break;
 /* hand over to the kind sub-menu */
 case 2:guest_call(ctx,PSO3_TCDeckEdit_OpenSelectKindSubMenu,self);break;
 /* return to the main screen */
 case 3:guest_call(ctx,PSO3_TCDeckEdit_ReturnToMainScreen,self);break;
 /* character selection: create the child once, then follow its result flags */
 case 4:
  if(!g_u32(ctx,self+DECKEDIT_SELCHARA_MENU)){
   u32 old=g_u32(ctx,self+DECKEDIT_SELKIND_MENU);if(old){guest_call(ctx,g_u32(ctx,g_u32(ctx,old+TOBJ_VTABLE)+8),old,1);g_w32(ctx,self+DECKEDIT_SELKIND_MENU,0);}
   guest_call(ctx,PSO3_TCCAeObjDeck_DestroyLayerAndSelf,self);u32 child=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x154);
   if(child)child=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_Ctor,child,self,g_u32(ctx,self+DECKEDIT_MENU_ARG));g_w32(ctx,self+DECKEDIT_SELCHARA_MENU,child);
   if(g_u32(ctx,self+DECKEDIT_DECK_LAYER)&&(s16)guest_call(ctx,PSO3_CardSlot_GetWheelPosition,g_u32(ctx,self+DECKEDIT_DECK_LAYER))>0){
    u32 pos=guest_call(ctx,PSO3_CardSlot_GetWheelPosition,g_u32(ctx,self+DECKEDIT_DECK_LAYER));guest_call(ctx,PSO3_TCDeckEdit_SelectChara_CommitSelection,g_u32(ctx,self+DECKEDIT_SELCHARA_MENU),pos);
   }
  }
  if(guest_call(ctx,PSO3_Object_GetD0,g_u32(ctx,self+DECKEDIT_SELCHARA_MENU))){
   if(guest_call(ctx,PSO3_Object_GetD4,g_u32(ctx,self+DECKEDIT_SELCHARA_MENU)))guest_call(ctx,PSO3_TCDeckEdit_RebuildMainScreen,self);
   else if(guest_call(ctx,PSO3_Object_GetD8,g_u32(ctx,self+DECKEDIT_SELCHARA_MENU))){
    g_w16(ctx,self+DECKEDIT_SELECTED_CHARA,guest_call(ctx,PSO3_TCDeckEdit_SelectChara_GetSelected,g_u32(ctx,self+DECKEDIT_SELCHARA_MENU)));
    guest_call(ctx,PSO3_TCCAeObjDeck_RebuildCardsUsable,g_u32(ctx,self+DECKEDIT_DECK_LAYER),(u32)g_s16(ctx,self+DECKEDIT_SELECTED_CHARA));guest_call(ctx,PSO3_Set62C_8027e174,self,2);
   }else guest_call(ctx,PSO3_TCDeckEdit_RebuildMainScreen,self);
  }break;
 /* open the name-setting sub-menu */
 case 5:guest_call(ctx,PSO3_TCDeckEdit_OpenSetNameSubMenu,self);break;
 }
}

/** 80281414 PSO3_LiveCardList_AddFromRecord (160 instructions). Build the filtered live card list in table order, retaining empty slots and category indices. */
void port_LiveCardList_AddFromRecord(CPUState* ctx){
 u32 self=ctx->gpr[3],counts=ctx->gpr[4],filter=ctx->gpr[5],seen=ctx->gpr[6];
 s32 ids[0x400],position=0;const s32 limit=card_catalog_ids(ctx,ids,0x400);   /* catalog order + modpack new cards */
 /* walk every catalog id, skipping unplayable, hidden and already listed cards */
 for(s32 i=0;i<limit;++i){
  s32 id=ids[i];if(id<=-1||id>CARD_ID_LIMIT)continue;
  u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)(s32)(s16)id);if(!guest_call(ctx,PSO3_Card_IsPlayablePredicate2,record))continue;
  s32 category=(s32)guest_call(ctx,PSO3_Card_GetActionCategory,(u32)id);if(category==5||category==-1)continue;
  u32 index=(u32)id*4;if(g_u32(ctx,seen+index))continue;
  if(g_s32(ctx,counts+index)<=0&&(g_s32(ctx,self+LCL_MODE)!=3||g_u8(ctx,record+CARDREC_RARITY)==4)){++position;continue;}
  s32 kind=g_s8(ctx,record+CARD_REC_KIND);if(kind>=2&&kind<=5&&!(filter&(1u<<(kind-2))))continue;
  if((kind==3&&g_s32(ctx,self+DECK_LIST_KIND)==0)||(kind==2&&g_s32(ctx,self+DECK_LIST_KIND)==1)){++position;continue;}
  u32 valid=guest_call(ctx,PSO3_Slot_ValidateAndProcess,g_u32(ctx,self+LCL_SLOT_VALIDATOR),(u32)(s32)(s16)id);
  /* add the entry with the columns this list mode shows */
  switch(g_s32(ctx,self+LCL_MODE)){
  case 0:if(g_u32(ctx,self+DECK_WHEEL_CARD)){
   u32 wheel=guest_call(ctx,PSO3_CardSlot_GetWheelPosition,g_u32(ctx,self+DECK_WHEEL_CARD));
   guest_call(ctx,PSO3_LiveCardList_CreateAndAdd,self,(u32)id,(u32)position,g_u32(ctx,self+DECK_COUNTS_B+index),g_u32(ctx,self+LCL_COUNTS_A+index),valid,wheel);
  }break;
  case 1:guest_call(ctx,PSO3_LiveCardList_CreateAndAdd,self,(u32)id,(u32)position,g_u32(ctx,self+DECK_COUNTS_B+index),0,0,0);break;
  case 2:case 3:guest_call(ctx,PSO3_LiveCardList_CreateAndAdd,self,(u32)id,(u32)position,0,g_u32(ctx,self+LCL_COUNTS_A+index),valid,0);break;
  }
  /* remember the list positions of the four special cards */
  for(u32 j=0;j<4;++j)if(id==g_s16(ctx,G_LIVE_CARD_FIRST_IDS+j*2))g_w32(ctx,self+DECK_FIRST_POSITIONS+j*4,(u32)position);
  ++position;g_w32(ctx,seen+index,1);
 }
}

static void reset_grid42(CPUState* ctx,u32 self){g_w32(ctx,self+DECK_GRID_REPEAT_A,0);g_w32(ctx,self+DECK_GRID_REPEAT_B,0);g_w32(ctx,self+DECK_FLAGS,g_u32(ctx,self+DECK_FLAGS)&~0x20u);}
/** 80283EB4 PSO3_TCDeckEdit_UpdateCardViewer (162 instructions). Refresh card-viewer text and process close, reset and repeated grid navigation. */
void port_TCDeckEdit_UpdateCardViewer(CPUState* ctx){
 u32 self=ctx->gpr[3];if(!g_u32(ctx,self+DECKEDIT_CARD_VIEWER))return;u32 sp=port_frame_enter(ctx,0x20);
 if(guest_call(ctx,PSO3_TCDeckEdit_Is255C,self,0)){
  g_w32(ctx,sp+8,0);if(guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry,self,sp+8)){
   s32 id=(s16)guest_call(ctx,PSO3_Object_GetSignedHalf1cB,g_u32(ctx,sp+8));u32 wheel=guest_call(ctx,PSO3_Object_GetSignedHalf46,g_u32(ctx,sp+8));
   u32 value=guest_call(ctx,PSO3_LiveCard_GetWheelPosition,g_u32(ctx,sp+8));u32 positive=((0u-value)&~value)>>31;
   if(id!=(s16)guest_call(ctx,PSO3_Object_GetSignedHalf1c,g_u32(ctx,self+DECKEDIT_CARD_VIEWER)))guest_call(ctx,PSO3_TAeViewCardImage_SetCardText,g_u32(ctx,self+DECKEDIT_CARD_VIEWER),(u32)id,(u32)(s32)(s16)wheel,positive);
  }
 }
 u32 slot=guest_call(ctx,PSO3_TCDeckEdit_GetC20UnlessPlayerBusy,self),pad=G_PAD_MAIN+slot*0x50;
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,2)){
  guest_call(ctx,PSO3_TAeViewCardImage_SetupDrawLine,g_u32(ctx,self+DECKEDIT_CARD_VIEWER));g_w32(ctx,self+DECK_FLAGS,g_u32(ctx,self+DECK_FLAGS)&~0x2000u);
  guest_call(ctx,PSO3_TCDeckEdit_Set255C,self,9);guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,1);play_sound(ctx,0x51426);
 }else if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,4))guest_call(ctx,PSO3_CardObj_ResetAeAndSetFlags,g_u32(ctx,self+DECKEDIT_CARD_VIEWER));
 else if(!guest_call(ctx,PSO3_Object_GetDcBit0,g_u32(ctx,self+DECKEDIT_CARD_VIEWER)))reset_grid42(ctx,self);
 else{
  if(guest_call(ctx,PSO3_TCDeckEdit_Is255C,self,0)){
   if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,pad,0xA0,11,1))guest_call(ctx,PSO3_TCDeckEdit_UpdateGridCursor,self,0);
   if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,pad,0x50,11,1))guest_call(ctx,PSO3_TCDeckEdit_UpdateGridCursor,self,1);
  }
  if(guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)||!guest_call(ctx,PSO3_Pad_IsHeldWithStick,pad,0xF0))reset_grid42(ctx,self);
 }
 port_frame_leave(ctx,0x20);
}

/* All three menu variants test the keyboard only if the controller did not fire. */
static void menu_input42(CPUState* ctx,u32 self,u32 slot,u32 up,u32 down,u32 confirm,u32 cancel){
 u32 flags=g_u16(ctx,self+WINDOW_FLAGS),pad=G_PAD_STATE+slot*0x50;
 u32 repeat=(flags&WINFLAG_NO_STICK_REPEAT)?PSO3_Pad_IsPressedRepeat:PSO3_Pad_IsPressedRepeatWithStick;
 u32 upmask=(flags&WINFLAG_PLAIN_DIRS)?PADBTN_UP:PADMASK_UP_STICK,downmask=(flags&WINFLAG_PLAIN_DIRS)?PADBTN_DOWN:PADMASK_DOWN_STICK;
 if(guest_call(ctx,repeat,pad,upmask,6,1)||guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,PADBTN_UP,6,1))guest_call(ctx,up,self);
 if(guest_call(ctx,repeat,pad,downmask,6,1)||guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,PADBTN_DOWN,6,1))guest_call(ctx,down,self);
 if(guest_call(ctx,PSO3_Pad_IsPressed,pad,PADBTN_CONFIRM)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PADBTN_CONFIRM))guest_call(ctx,confirm,self);
 if(guest_call(ctx,PSO3_Pad_IsPressed,pad,PADBTN_CANCEL)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PADBTN_CANCEL))guest_call(ctx,cancel,self);
}
static void animate_children42(CPUState* ctx,u32 self,u32 sp,u32 bias,u32 threshold,u32 child_offset){
 /* once the window is old enough, start both owned cursor widgets */
 f32 age=cv42(ctx,sp+8,g_u32(ctx,self+WINDOW_AGE)^0x80000000u,bias);
 if(age>=g_f32(ctx,GUEST_R2-threshold)){
  u32 p=g_u32(ctx,self+child_offset);if(p)guest_call(ctx,PSO3_Object_ProcessQ,p);
  p=g_u32(ctx,self+child_offset+4);if(p)guest_call(ctx,PSO3_Object_Inc8,p);
 }
}
/** 80153D54 PSO3_TWindowChoiceSetting_Update (168 instructions). Handle choice-window controller/keyboard input and animate owned cursor widgets. */
void port_TWindowChoiceSetting_Update(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
 if(!guest_call(ctx,PSO3_TWindowChoiceSetting_GetFlag20,self)&&!guest_call(ctx,PSO3_TWindowChoiceSetting_GetFlag2,self)){
  /* controller and keyboard navigation: up, down, confirm, cancel */
  /* This variant always includes the alternate directional buttons. */
  u32 repeat=(g_u16(ctx,self+WINDOW_FLAGS)&0x10)?PSO3_Pad_IsPressedRepeat:PSO3_Pad_IsPressedRepeatWithStick;
  if(guest_call(ctx,repeat,G_PAD_STATE,PADMASK_UP_STICK,6,1)||guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,PADBTN_UP,6,1))guest_call(ctx,PSO3_TWindowMenu_CursorPrev,self);
  if(guest_call(ctx,repeat,G_PAD_STATE,PADMASK_DOWN_STICK,6,1)||guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,PADBTN_DOWN,6,1))guest_call(ctx,PSO3_TWindowMenu_CursorNext,self);
  if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,PADBTN_CONFIRM)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PADBTN_CONFIRM))guest_call(ctx,PSO3_TWindow_PlaySEAndRefreshWidget,self);
  if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,PADBTN_CANCEL)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PADBTN_CANCEL))guest_call(ctx,PSO3_TWindowChoiceSetting_PlaySEOnFlag,self);
 }
 /* animate cursor widgets, then refresh the window frame, cursor and parts */
 animate_children42(ctx,self,sp,G_F64_I2D_BIAS_2C28,POOL_F32_7_5_CHOICE,0x7C);
 guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_TWindowChoiceSetting_UpdateCursorY,self);guest_call(ctx,PSO3_TWindow_AnimateRect,self);
 guest_call(ctx,PSO3_Object_UpdateFloat70,self);guest_call(ctx,PSO3_Float_ClampGap_ThunkB,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);port_frame_leave(ctx,0x20);
}
/** 8015377C PSO3_TVerticalMenuWindowB_Update (178 instructions). Update the alternate vertical menu with sender-specific input and scrolling. */
void port_TVerticalMenuWindowB_Update(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),slot=guest_call(ctx,PSO3_Chat_ResolveSenderId,(u32)g_s16(ctx,self+WINDOW_SENDER));
 if(!guest_call(ctx,PSO3_Object_Get74Bit5,self)&&!guest_call(ctx,PSO3_Field74_Bit1,self)&&guest_call(ctx,PSO3_TWindow_IsIdleAndNotFlag4,self)){
  /* Unlike the base class, bit200 does not alter the direction masks. */
  u32 repeat=(g_u16(ctx,self+WINDOW_FLAGS)&0x10)?PSO3_Pad_IsPressedRepeat:PSO3_Pad_IsPressedRepeatWithStick,pad=G_PAD_STATE+slot*0x50;
  if(guest_call(ctx,repeat,pad,PADMASK_UP_STICK,6,1)||guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,PADBTN_UP,6,1))guest_call(ctx,PSO3_TVerticalMenuWindow_CursorUp,self);
  if(guest_call(ctx,repeat,pad,PADMASK_DOWN_STICK,6,1)||guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,PADBTN_DOWN,6,1))guest_call(ctx,PSO3_TVerticalMenuWindow_CursorDown,self);
  if(guest_call(ctx,PSO3_Pad_IsPressed,pad,PADBTN_CONFIRM)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PADBTN_CONFIRM))guest_call(ctx,PSO3_TWindow_HandlePadAndGetEntry_Thunk,self);
  if(guest_call(ctx,PSO3_Pad_IsPressed,pad,PADBTN_CANCEL)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,PADBTN_CANCEL))guest_call(ctx,PSO3_TVerticalMenuWindow_OnCancel,self);
 }
 /* keep the scroll in step with the cursor, then animate and redraw */
 guest_call(ctx,PSO3_TVerticalMenuWindow_UpdateScrollFromCursor,self);animate_children42(ctx,self,sp,G_F64_I2D_BIAS_2C00,POOL_F32_7_5_VMENU_B,0x84);
 guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_Window_AnimateRectStep,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);port_frame_leave(ctx,0x20);
}
/** 8016E5C0 PSO3_TVerticalMenuWindow_Update (185 instructions). Process vertical-menu input, animate its cursor and clamp scroll position. */
void port_TVerticalMenuWindow_Update(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),slot=guest_call(ctx,PSO3_Chat_ResolveSenderId,(u32)g_s16(ctx,self+WINDOW_SENDER));
 if(!guest_call(ctx,PSO3_Object_Get74Bit5,self)&&!guest_call(ctx,PSO3_Field74_Bit1,self)&&guest_call(ctx,PSO3_TWindow_IsIdleAndNotFlag4,self))menu_input42(ctx,self,slot,PSO3_TVerticalMenuWindow_CursorUp,PSO3_TVerticalMenuWindow_CursorDown,PSO3_TVerticalMenuWindow_OnConfirm,PSO3_TVerticalMenuWindow_OnCancel);
 /* animate cursor widgets, then update cursor bar, rect, scroll and parts */
 animate_children42(ctx,self,sp,G_F64_S32_MAGIC_WINDOW,POOL_F32_7_5_VMENU,0x84);
 guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_TVerticalMenuWindow_UpdateCursorBarY,self);guest_call(ctx,PSO3_TWindow_AnimateRect,self);
 guest_call(ctx,PSO3_TVerticalMenuWindow_UpdateScrollFromCursor,self);guest_call(ctx,PSO3_TVerticalMenuWindow_ClampScrollBar,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);port_frame_leave(ctx,0x20);
}

/** 801619A4 PSO3_TWindowText_MeasureWrap (180 instructions). Measure escaped proportional text, wrapping lines and honoring small-font and newline flags. */
void port_TWindowText_MeasureWrap(CPUState* ctx){
 u32 self=ctx->gpr[3],text=g_u32(ctx,self+TEXT_STRING);double requested=ctx->fpr[1];u32 sp=port_frame_enter(ctx,0xA0);
 if(!text||!g_u8(ctx,text)){write_f32(ctx,self+TEXT_WIDTH,C42(POOL_F32_0_0));write_f32(ctx,self+TEXT_HEIGHT,C42(POOL_F32_0_0));port_frame_leave(ctx,0xA0);return;}
 /* wrap limit: the requested width, or unlimited when wrapping is off */
 double wrap=(g_u16(ctx,self+TEXT_FLAGS)&TEXTFLAG_NO_WRAP)?C42(POOL_F32_1E7):requested;
 g_w32(ctx,sp+MW_STK_DBCS_OK,g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)==0);int small=(g_u16(ctx,self+TEXT_FLAGS)&TEXTFLAG_SMALL_FONT)!=0;
 f32 space=small?C42(POOL_F32_10_0):C42(POOL_F32_18_0),line=small?C42(POOL_F32_13_0):C42(POOL_F32_20_0);
 f32 height=small?line:space,width=C42(POOL_F32_0_0),maximum=width;
 /* walk the string: newlines start a line, spaces add half a space, glyphs add their advance */
 while(g_u8(ctx,text)){
  text=guest_call(ctx,PSO3_TNECFontEORFunction_ParseEscapeCodes_800A2068,text,sp+MW_STK_DBCS_OK,0,sp+MW_STK_CHAR);u32 ch=g_u16(ctx,sp+MW_STK_CHAR);
  if(!ch){ch=g_u8(ctx,text);if(!ch)continue;++text;g_w16(ctx,sp+MW_STK_CHAR,ch);}
  if(ch=='\n'){
   if(g_u16(ctx,self+TEXT_FLAGS)&TEXTFLAG_NEWLINE_ADVANCES)width=fmaf(space,C42(POOL_F32_0_5),width);
   else{if(width>maximum)maximum=width;height=(f32)(height+line);width=C42(POOL_F32_0_0);}continue;
  }
  if(ch==' '){width=fmaf(space,C42(POOL_F32_0_5),width);continue;}
  if(g_u32(ctx,sp+MW_STK_DBCS_OK)&&((ch&0xE0)==0x80||(ch&0xE0)==0xE0)){ch=(ch<<8)|g_u8(ctx,text++);g_w16(ctx,sp+MW_STK_CHAR,ch);}
  u32 glyph,advance;
  if(small){glyph=guest_call(ctx,PSO3_Stub_Nop_FH,ch&0xFF)&0xFF;g_w16(ctx,sp+MW_STK_CHAR,glyph);advance=guest_call(ctx,PSO3_Table_GetScaledInt,glyph);}
  else{glyph=guest_call(ctx,PSO3_SJIS_ToGlyphIndex_800A2700,ch);g_w16(ctx,sp+MW_STK_CHAR,glyph);advance=guest_call(ctx,PSO3_Text_GetCharWidthClass_800A2678,glyph&0xFFFF);}
  f32 amount=cv42(ctx,sp+MW_STK_CVT,advance&0xFF,G_I2D_MAGIC_U_TEXT_WRAP);
  if((f32)(width+amount)>wrap){if(width>maximum)maximum=width;width=C42(POOL_F32_0_0);height=(f32)(height+line);}
  amount=cv42(ctx,sp+MW_STK_CVT,advance&0xFF,G_I2D_MAGIC_U_TEXT_WRAP);width=(f32)(width+amount);
 }
 /* drop an empty trailing line, then publish width (capped at the request) and height */
 if(width<=C42(POOL_F32_0_0))height=(f32)(height-line);if(width>maximum)maximum=width;
 write_f32(ctx,self+TEXT_WIDTH,maximum>requested?requested:maximum);write_f32(ctx,self+TEXT_HEIGHT,height);port_frame_leave(ctx,0xA0);
}

/** 801CBDF4 PSO3_TWindowSubInformationBoard_Update (180 instructions). Drive information-board requests, player/message windows and keyboard submission. */
void port_TWindowSubInformationBoard_Update(CPUState* ctx){
 u32 self=ctx->gpr[3];
 switch(g_u8(ctx,self+BOARD_STATE)){
 /* 0-2: main menu with help line; picking an entry sets the next state */
 case 0:case 1:
  if(!g_u32(ctx,self+BOARD_MAIN_MENU))g_w32(ctx,self+BOARD_MAIN_MENU,guest_call(ctx,PSO3_TWindowSubInformationBoard_CreateMainMenu,self));
  if(!g_u32(ctx,self+BOARD_SIDE_WINDOW))g_w32(ctx,self+BOARD_SIDE_WINDOW,guest_call(ctx,PSO3_TWindowSubInformationBoard_CreateHelpWindow,self));
  guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,self+BOARD_MAIN_MENU));g_w8(ctx,self+BOARD_STATE,2);
  /* fall through */
 case 2:{
  u32 entry=guest_call(ctx,PSO3_TWindowMainMenu_GetCounter7c,g_u32(ctx,self+BOARD_MAIN_MENU));guest_call(ctx,PSO3_TWindowSubInformationBoard_ShowMenuHelpLine,self,(u32)(s32)(s16)entry);
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,self+BOARD_MAIN_MENU))){u32 owner=g_u32(ctx,self+BOARD_OWNER);guest_call(ctx,g_u32(ctx,g_u32(ctx,owner+TOBJ_VTABLE)+0x24),owner);g_w8(ctx,self+BOARD_STATE,12);}
  else if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,self+BOARD_MAIN_MENU))){close42(ctx,self+BOARD_SIDE_WINDOW);g_w8(ctx,self+BOARD_STATE,guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+BOARD_MAIN_MENU)));}
  break;
 }
 /* 3-5: request the board contents, cancel with the back button */
 case 3:guest_call(ctx,PSO3_TWindowSubInformationBoard_RequestBoard,self+BOARD_REQUEST);g_w8(ctx,self+BOARD_STATE,4);
  /* fall through */
 case 4:
  if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,2)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,2)){play_sound(ctx,0x51426);g_w8(ctx,self+BOARD_STATE,5);}
  if(guest_call(ctx,PSO3_TWindowSubInformationBoard_GetBoardData))g_w8(ctx,self+BOARD_STATE,6);break;
 case 5:guest_call(ctx,PSO3_TWindowSubInformationBoard_ReleaseBoardOwner,self+BOARD_REQUEST);g_w8(ctx,self+BOARD_STATE,1);break;
 /* 6-8: show the player list and the selected message */
 case 6:
  if(!g_u32(ctx,self+BOARD_PLAYER_LIST))g_w32(ctx,self+BOARD_PLAYER_LIST,guest_call(ctx,PSO3_TWindowSubInformationBoard_CreatePlayerList));
  if(!g_u32(ctx,self+BOARD_SIDE_WINDOW))g_w32(ctx,self+BOARD_SIDE_WINDOW,guest_call(ctx,PSO3_TWindowSubInformationBoard_CreateMessageWindow,self));g_w8(ctx,self+BOARD_STATE,7);
  /* fall through */
 case 7:{
  u32 entry=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+BOARD_PLAYER_LIST));guest_call(ctx,PSO3_TWindowSubInformationBoard_ShowSelectedMessage,self,entry);
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,self+BOARD_PLAYER_LIST)))g_w8(ctx,self+BOARD_STATE,8);break;
 }
 case 8:close42(ctx,self+BOARD_PLAYER_LIST);g_w8(ctx,self+BOARD_STATE,5);break;
 /* 9-11: keyboard entry, then send the written message */
 case 9:close42(ctx,self+BOARD_MAIN_MENU);if(!g_u32(ctx,self+BOARD_KEYBOARD))g_w32(ctx,self+BOARD_KEYBOARD,guest_call(ctx,PSO3_TWindowSubInformationBoard_CreateKeyboard,self));g_w8(ctx,self+BOARD_STATE,10);
  /* fall through */
 case 10:
  if(guest_call(ctx,PSO3_Object_ProcessSub20C,g_u32(ctx,self+BOARD_KEYBOARD)))g_w8(ctx,self+BOARD_STATE,11);
  else if(guest_call(ctx,PSO3_Object_ProcessSub20B,g_u32(ctx,self+BOARD_KEYBOARD))){
   u32 text=guest_call(ctx,PSO3_TWindowChat_NewEncodedInput,g_u32(ctx,self+BOARD_KEYBOARD));guest_call(ctx,PSO3_TWindowSubInformationBoard_SetOwnMessage,text);guest_call(ctx,PSO3_TWindowSubInformationBoard_SendBoardWriteIfDirty);guest_call(ctx,PSO3_OperatorDelete_800A546C,text);g_w8(ctx,self+BOARD_STATE,11);
  }break;
 case 11:delete42(ctx,self+BOARD_KEYBOARD);g_w8(ctx,self+BOARD_STATE,1);break;
 }
}

/** 80282CE8 PSO3_TCDeckEdit_SubMenu_SelectCard_Input_Mode0 (182 instructions). Process deck-grid cancel, card mode toggles and sub-menu commands in priority order. */
void port_TCDeckEdit_SubMenu_SelectCard_Input_Mode0(CPUState* ctx){
 u32 self=ctx->gpr[3];if(!guest_call(ctx,PSO3_TCDeckEdit_Is255C,self,0)||!guest_call(ctx,PSO3_TCDeckEdit_IsMode,self,1))return;
 u32 slot=guest_call(ctx,PSO3_TCDeckEdit_GetC20UnlessPlayerBusy,self),pad=G_PAD_MAIN+slot*0x50;
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,2)){
  if(guest_call(ctx,PSO3_TCDeckEdit_IsMode,self,1)){g_w32(ctx,self+DECK_FLAGS,g_u32(ctx,self+DECK_FLAGS)|0x40);guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,9);}play_sound(ctx,0x51426);return;
 }
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,0x30000)){
  if(guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry,self,0))g_w32(ctx,self+DECK_TOGGLE_FLAG,1);return;
 }
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,4)){g_w32(ctx,self+DECK_TOGGLE_FLAG,g_u32(ctx,self+DECK_TOGGLE_FLAG)==0);play_sound(ctx,0x51424);return;}
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,8)&&guest_call(ctx,PSO3_TCDeckEdit_IsMode,self,1)){
  u32 parent=g_u32(ctx,self+SUBDECK_ARG_B);if(!parent)guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,9);
  else switch((s32)guest_call(ctx,PSO3_Object_Get630,parent)){
   case 5:guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,7);break;
   case 6:guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,9);g_w32(ctx,self+DECK_RETURN_FLAG,0);break;
   case 7:guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,9);break;
  }
  play_sound(ctx,0x51424);return;
 }
 s32 held=0;if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))held=g_s16(ctx,pad+PADR_CSTICK_Y);
 if(!held&&!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,pad,0x400)){guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,3);play_sound(ctx,0x51424);}
}

static void char_big42(CPUState* ctx,u32 self){guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_MarkLayersForDelete,self);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_BuildLayoutBig,self);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,3);}
/** 80288DD8 PSO3_TCDeckEdit_SubMenu_SelectChara_RunState (186 instructions). Advance character-selection loading, introductory fades, selection refresh and exit states. */
void port_TCDeckEdit_SubMenu_SelectChara_RunState(CPUState* ctx){
 u32 self=ctx->gpr[3];
 switch(g_u32(ctx,self+SELCHARA_STATE)){
 case 0:{
  u32 package=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x5C);if(package)package=guest_call(ctx,PSO3_AePackage_Ctor,package,self,G_STR_DECK_EDIT_SUB_SELECT_CHAR,1);g_w32(ctx,self+CHARA_AE_PACKAGE,package);
  if(!package){g_w32(ctx,self+CHARA_FAILED,1);g_w32(ctx,self+SELCHARA_STATE,7);break;}
  u32 view=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xF4);if(view)view=guest_call(ctx,PSO3_DeckCardView_Ctor,view,self,g_u32(ctx,self+SELCHARA_KIND),0);g_w32(ctx,self+SELCHARA_CONTROL,view);
  if(view){guest_call(ctx,PSO3_TCardDetailPage_ApplyCardSpriteFlags_Thunk,view);guest_call(ctx,PSO3_TObjControl_SetFlag8,g_u32(ctx,self+SELCHARA_CONTROL));}
  guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_BuildLayoutIntro,self);g_w32(ctx,self+CHARA_FADE_TIMER,0);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,1);break;
 }
 case 1:
  if(g_u32(ctx,self+SELCHARA_FLAGS)&0x20){char_big42(ctx,self);break;}
  g_w32(ctx,self+CHARA_FADE_TIMER,g_u32(ctx,self+CHARA_FADE_TIMER)+1);
  if(g_s32(ctx,self+CHARA_FADE_TIMER)>=g_s32(ctx,G_SELCHARA_FADE_FRAMES)){
   s32 current=g_s32(ctx,self+SELCHARA_CHARA);if(current!=-1){
    u32 card=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,sc_list_card(ctx,(u32)current));if(!card)break;
    u32 type=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_MapTypeToIndex,self,(u32)g_s16(ctx,card+CARDREC_CATEGORY));delete42(ctx,self+SELCHARA_TYPE_LAYER);
    g_w32(ctx,self+SELCHARA_TYPE_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+CHARA_AE_PACKAGE),g_u32(ctx,G_SELCHARA_TYPE_LAYER_IDS_BIG+type*4),0x10));
   }guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,2);
  }guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_FadeOutLayers,self);break;
 case 2:
  guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_FadeOutLayers,self);
  if(!(g_u32(ctx,self+SELCHARA_FLAGS)&0x20)){
   if(!guest_call(ctx,PSO3_CardObjFlags_Test80,g_u32(ctx,self+SELCHARA_LAYERS)+AE_ELEM))break;
   if(g_u32(ctx,self+SELCHARA_TYPE_LAYER)&&!guest_call(ctx,PSO3_CardObjFlags_Test80,g_u32(ctx,self+SELCHARA_TYPE_LAYER)+AE_ELEM))break;
  }char_big42(ctx,self);break;
 case 3:guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_StateRefreshSelection,self);break;
 case 4:{
  if(!(g_u32(ctx,self+SELCHARA_FLAGS)&2)&&g_u32(ctx,self+SELCHARA_TYPE_LAYER)&&!guest_call(ctx,PSO3_CardObjFlags_Test80,g_u32(ctx,self+SELCHARA_TYPE_LAYER)+AE_ELEM))break;
  s32 current=g_s32(ctx,self+SELCHARA_CHARA);if(current!=-1){
   u32 card=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,sc_list_card(ctx,(u32)current));if(!card)break;
   delete42(ctx,self+SELCHARA_TYPE_LAYER);u32 type=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_MapTypeToIndex,self,(u32)g_s16(ctx,card+CARDREC_CATEGORY));
   g_w32(ctx,self+SELCHARA_TYPE_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+CHARA_AE_PACKAGE),g_u32(ctx,G_SELCHARA_TYPE_LAYER_IDS_SMALL+type*4),1));
  }guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,3);break;
 }
 case 5:guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_StateConfirmQuit,self);break;
 case 6:guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_StateFadeOutExit,self);break;
 case 7:g_w32(ctx,self+CHARA_DONE,1);break;
 }
}

/** 8028473C PSO3_TCDeckEdit_SubMenu_SelectCard_Render (163 instructions). Draw the card-grid selection outline, including viewer-relative placement and pulsing alpha. */
void port_TCDeckEdit_SubMenu_SelectCard_Render(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x40),quad=0x804EBE88u;
 guest_call(ctx,SDK_memset,quad,0,0x30);
 int active=0;
 if(g_u32(ctx,self+DECK_OUTLINE_ENABLED)&&!guest_call(ctx,PSO3_TCDeckEdit_Is255C,self,5)&&!guest_call(ctx,PSO3_TCDeckEdit_Is255C,self,6))active=guest_call(ctx,PSO3_TCDeckEdit_IsMode,self,1)||guest_call(ctx,PSO3_TCDeckEdit_IsMode,self,2);
 if(!active){if(g_u32(ctx,self+DECK_OUTLINE_TASK))guest_call(ctx,PSO3_Mem_MoveThunk10,g_u32(ctx,self+DECK_OUTLINE_TASK),0,quad);port_frame_leave(ctx,0x40);return;}
 guest_call(ctx,PSO3_TAeLayer_DrawTransformed_8024ED4C,g_u32(ctx,self+DECK_OUTLINE_LAYER)+AE_ELEM,g_u32(ctx,G_DECK_OUTLINE_STYLE_IDS+g_u32(ctx,self+DECK_OUTLINE_STYLE)*4),quad);
 if(guest_call(ctx,PSO3_TCDeckEdit_IsMode,self,2)){
  g_w32(ctx,sp+8,0);if(!guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry,self,sp+8)){
   if(g_u32(ctx,self+DECK_OUTLINE_TASK))guest_call(ctx,PSO3_Mem_MoveThunk10,g_u32(ctx,self+DECK_OUTLINE_TASK),0,quad);port_frame_leave(ctx,0x40);return;
  }
  u32 other=0x804EBEB8u;guest_call(ctx,PSO3_TAeLayer_DrawTransformedZeroed,g_u32(ctx,sp+8),other);
  f32 x=g_f32(ctx,quad),y=g_f32(ctx,quad+4);
  for(u32 i=0;i<4;++i){write_f32(ctx,other+i*12,(f32)(g_f32(ctx,other+i*12)+x));write_f32(ctx,other+i*12+4,(f32)(g_f32(ctx,other+i*12+4)+y));}
 }
 for(u32 i=0;i<4;++i)write_f32(ctx,quad+i*12+8,C42(POOL_F32_0_999));
 f32 tick=cv42(ctx,sp+0x10,(g_u32(ctx,G_GAME_FIGURE_TICK)&0xFFFF)^0x80000000u,G_INT_TO_DOUBLE_BIAS_DECKEDIT);
 f32 speed=g_f32(ctx,G_DECKEDIT_SPIN_SPEED),minimum=g_f32(ctx,G_DECKEDIT_SPIN_MIN);
 u32 angle=trunc42(ctx,sp+0x18,(f32)(tick*speed));guest_call(ctx,PSO3_Nj_Sin_80384780,angle);
 f32 pulse=(f32)(C42(POOL_F32_0_5B)*(f32)(C42(POOL_F32_1_0)+(f32)ctx->fpr[1]));
 f32 alpha=(f32)(C42(POOL_F32_255_0)*fmaf((f32)(C42(POOL_F32_1_0)-minimum),pulse,minimum));
 for(u32 i=0;i<4;++i){u32 off=(u32[]){0x10,0x18,0x24,0x28}[i];write_f32(ctx,quad+off,(f32)(g_f32(ctx,quad+off)-C42(POOL_F32_19_0)));}
 u32 color=((trunc42(ctx,sp+0x20,alpha)<<24)|0x00FFFFFFu)&0xFFFF0000u;
 if(g_u32(ctx,self+DECK_OUTLINE_TASK))guest_call(ctx,PSO3_Mem_MoveThunk10,g_u32(ctx,self+DECK_OUTLINE_TASK),color,quad);port_frame_leave(ctx,0x40);
}

/** 8027DA54 PSO3_TCDeckEdit_MainMenu_Render (187 instructions). Draw the deck main-menu background and update its animated selection outline. */
void port_TCDeckEdit_MainMenu_Render(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x80),quad=0x804EBE58u;
 for(u32 i=0;i<16;++i)g_w32(ctx,sp+8+i*4,g_u32(ctx,G_DECKMENU_RENDER_STACK_TEMPLATE+i*4));
 guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,0);guest_call(ctx,PSO3_Nj_UnitMatrix_80387358,0);guest_call(ctx,PSO3_Nj_Draw2DSprites,sp+8,4,1);guest_call(ctx,PSO3_Nj_PopMatrixN_80387EE0,1);
 int visible=0;
 if(!guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsMode,self,3)&&!guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsMode,self,4)){
  if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,2)||guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,3)||guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,4))visible=g_s32(ctx,self+DECK_MENU_MODE)<9&&g_u32(ctx,self+DECKEDIT_LAYER_A)&&g_u32(ctx,self+DECKEDIT_LAYER_B);
 }
 if(!visible){if(g_u32(ctx,self+CDE_CURSOR))guest_call(ctx,PSO3_UIObject_SetFlag0x10_80018538,g_u32(ctx,self+CDE_CURSOR));port_frame_leave(ctx,0x80);return;}
 if(!guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirtyViaThunk,self)){port_frame_leave(ctx,0x80);return;}
 int primary=guest_call(ctx,PSO3_Object_ProcessSub61c,self)!=0;
 guest_call(ctx,PSO3_TAeLayer_DrawTransformed_8024ED4C,g_u32(ctx,self+(primary?DECKEDIT_LAYER_A:DECKEDIT_LAYER_B))+AE_ELEM,g_u32(ctx,G_DECKEDIT_SCREEN_LAYER_ELEM_IDS+g_u32(ctx,self+DECK_SCREEN_INDEX)*4),quad);
 for(u32 i=0;i<4;++i){u32 v=quad+i*12;if(!primary){write_f32(ctx,v,(f32)(g_f32(ctx,v)+g_f32(ctx,self+DECKEDIT_XFORM_288)));write_f32(ctx,v+4,(f32)(g_f32(ctx,v+4)+g_f32(ctx,self+DECKEDIT_XFORM_28C)));}write_f32(ctx,v+8,C42(POOL_F32_0_8));}
 f32 tick=cv42(ctx,sp+0x48,(g_u32(ctx,G_GAME_FIGURE_TICK)&0xFFFF)^0x80000000u,G_DECKMENU_I2F_MAGIC_F64);
 f32 speed=g_f32(ctx,G_DECKEDIT_SPIN_SPEED),minimum=g_f32(ctx,G_DECKEDIT_SPIN_MIN);u32 angle=trunc42(ctx,sp+0x50,(f32)(tick*speed));
 for(u32 i=0;i<4;++i){u32 off=(u32[]){0x10,0x18,0x24,0x28}[i];write_f32(ctx,quad+off,(f32)(g_f32(ctx,quad+off)-C42(POOL_F32_19_0B)));}
 guest_call(ctx,PSO3_Nj_Sin_80384780,angle);
 f32 pulse=(f32)(C42(0x3C70)*(f32)(C42(0x3C7C)+(f32)ctx->fpr[1]));
 f32 alpha=(f32)(C42(0x3C6C)*fmaf((f32)(C42(0x3C7C)-minimum),pulse,minimum));
 u32 color=((trunc42(ctx,sp+0x58,alpha)<<24)|0x00FFFFFFu)&0xFFFF0000u;
 if(g_u32(ctx,self+CDE_CURSOR)){guest_call(ctx,PSO3_TAdDrawLineTask_ClearFlag10_80018220,g_u32(ctx,self+CDE_CURSOR));guest_call(ctx,PSO3_Mem_MoveThunk10,g_u32(ctx,self+CDE_CURSOR),color,quad);}
 port_frame_leave(ctx,0x80);
}

static void cursor_quad42(CPUState* ctx,u32 self,u32 q,f32 depth){if(guest_call(ctx,PSO3_TGaugeBar_ClipAndScaleRect_80158AD8,self,q)){set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,q);}}
/** 8014F0D0 PSO3_TWindowMenu_DrawCursorBar (169 instructions). Draw the clipped three-piece menu cursor bar with the selected texture coordinates. */
void port_TWindowMenu_DrawCursorBar(CPUState* ctx){
 u32 self=ctx->gpr[3],rect=ctx->gpr[4],selected=ctx->gpr[5],sp=port_frame_enter(ctx,0x90),q=sp+CBAR_STK_QUAD;
 /* copy the two uv pairs (normal and selected) to the stack */
 for(u32 i=0;i<6;++i)g_w32(ctx,sp+CBAR_STK_UV_NORMAL+i*4,g_u32(ctx,G_CURSORBAR_UV_NORMAL+i*4));
 if(g_s32(ctx,self+CBAR_ROW)<0){port_frame_leave(ctx,0x90);return;}
 /* pick the uv pair, derive the depth from the window z and the position from the window and row rect */
 u32 uv=sp+(selected?CBAR_STK_UV_SELECTED:CBAR_STK_UV_NORMAL);f32 depth=(f32)(C42(POOL_F32_M1_0)/(f32)(C42(POOL_F32_0_2242)+g_f32(ctx,self+CBAR_DEPTH)));
 f32 x=g_f32(ctx,self+CBAR_X),y=(f32)(g_f32(ctx,self+CBAR_Y)+g_f32(ctx,rect+CBAR_RECT_Y));
 guest_call(ctx,PSO3_Nj_SetAlphaBlendDefault_8009F5B8);guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,2,0xFFFFFFFFu);
 /* three sprites: left cap, right cap, stretched middle */
 f32 cap=C42(POOL_F32_16_0),edge=C42(POOL_F32_2_0),scale=C42(POOL_F32_1_256),vheight=C42(POOL_F32_18_0B);
 f32 u=g_f32(ctx,uv),v=g_f32(ctx,uv+4),inner=(f32)((f32)(cap+x)-edge);
 write_f32(ctx,q,(f32)(x-edge));write_f32(ctx,q+SPR_Y0,y);write_f32(ctx,q+SPR_X1,inner);write_f32(ctx,q+SPR_Y1,(f32)(y+g_f32(ctx,rect+CBAR_RECT_HEIGHT)));
 write_f32(ctx,q+SPR_U0,(f32)(u*scale));write_f32(ctx,q+SPR_V0,(f32)(v*scale));write_f32(ctx,q+SPR_U1,(f32)((f32)(cap+u)*scale));write_f32(ctx,q+SPR_V1,(f32)((f32)(vheight+v)*scale));cursor_quad42(ctx,self,q,depth);
 f32 end=(f32)(x+g_f32(ctx,self+CBAR_WIDTH));u=(f32)(C42(POOL_F32_32_0)+g_f32(ctx,uv));v=g_f32(ctx,uv+4);
 f32 rightstart=(f32)(edge+(f32)(end-cap));write_f32(ctx,q,rightstart);write_f32(ctx,q+SPR_Y0,y);write_f32(ctx,q+SPR_X1,(f32)(edge+end));write_f32(ctx,q+SPR_Y1,(f32)(y+g_f32(ctx,rect+CBAR_RECT_HEIGHT)));
 write_f32(ctx,q+SPR_U0,(f32)(u*scale));write_f32(ctx,q+SPR_V0,(f32)(v*scale));write_f32(ctx,q+SPR_U1,(f32)((f32)(cap+u)*scale));write_f32(ctx,q+SPR_V1,(f32)((f32)(vheight+v)*scale));cursor_quad42(ctx,self,q,depth);
 u=(f32)(cap+g_f32(ctx,uv));v=g_f32(ctx,uv+4);write_f32(ctx,q,inner);write_f32(ctx,q+SPR_Y0,y);write_f32(ctx,q+SPR_X1,(f32)(edge+(f32)((f32)(x+g_f32(ctx,self+CBAR_WIDTH))-cap)));write_f32(ctx,q+SPR_Y1,(f32)(y+g_f32(ctx,rect+CBAR_RECT_HEIGHT)));
 write_f32(ctx,q+SPR_U0,(f32)(u*scale));write_f32(ctx,q+SPR_V0,(f32)(v*scale));write_f32(ctx,q+SPR_U1,(f32)((f32)(cap+u)*scale));write_f32(ctx,q+SPR_V1,(f32)((f32)(vheight+v)*scale));cursor_quad42(ctx,self,q,depth);
 guest_call(ctx,PSO3_Nj_End2D_8038D650);guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);port_frame_leave(ctx,0x90);
}

static void panel_y42(CPUState* ctx,u32 q,u32 rect){f32 center=g_f32(ctx,rect+PANEL_RECT_SCALE_CENTER),scale=g_f32(ctx,rect+PANEL_RECT_SCALE);write_f32(ctx,q+SPR_Y0,fmaf(scale,(f32)(g_f32(ctx,q+SPR_Y0)-center),center));write_f32(ctx,q+SPR_Y1,fmaf(scale,(f32)(g_f32(ctx,q+SPR_Y1)-center),center));}
/** 801509BC PSO3_WinBar_DrawPanel (176 instructions). Draw a scalable window panel with end caps and repeated interior slices, then its border. */
void port_WinBar_DrawPanel(CPUState* ctx){
 u32 self=ctx->gpr[3],rect=ctx->gpr[4],sp=port_frame_enter(ctx,0xC0),q=sp+PANEL_STK_QUAD;
 guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,1,g_u32(ctx,rect+PANEL_RECT_COLOR));
 /* panel height rounded up to a multiple of 4 */
 u32 height=trunc42(ctx,sp+0x28,g_f32(ctx,self+PANEL_HEIGHT));height+=((4-(height&3))&3);
 f32 h=cv42(ctx,sp+0x30,height^0x80000000u,G_F64_I2D_BIAS),cap;
 if(h<C42(POOL_F32_64_0)){h=cv42(ctx,sp+0x38,height^0x80000000u,G_F64_I2D_BIAS);cap=(f32)(C42(POOL_F32_0_5C)*h);}else cap=C42(POOL_F32_32_0);
 /* top cap (shorter than 32 when the panel is small) */
 f32 y=g_f32(ctx,rect+PANEL_RECT_Y);write_f32(ctx,q+SPR_Y0,y);write_f32(ctx,q+SPR_Y1,(f32)(y+cap));write_f32(ctx,q+SPR_V0,C42(POOL_F32_0_0B));write_f32(ctx,q+SPR_V1,(f32)(cap*C42(POOL_F32_1_256)));panel_y42(ctx,q,rect);guest_call(ctx,PSO3_WinBar_DrawThreeSlice,self,q,rect);
 /* bottom cap */
 h=cv42(ctx,sp+0x40,height^0x80000000u,G_F64_I2D_BIAS);f32 span=(f32)(C42(POOL_F32_96_0)-cap);f32 h2=cv42(ctx,sp+0x48,height^0x80000000u,G_F64_I2D_BIAS);y=g_f32(ctx,rect+PANEL_RECT_Y);
 write_f32(ctx,q+SPR_Y0,(f32)((f32)(y+h)-cap));write_f32(ctx,q+SPR_Y1,(f32)(y+h2));write_f32(ctx,q+SPR_V0,(f32)(span*C42(POOL_F32_1_256)));write_f32(ctx,q+SPR_V1,C42(POOL_F32_0_375));panel_y42(ctx,q,rect);guest_call(ctx,PSO3_WinBar_DrawThreeSlice,self,q,rect);
 /* repeat the interior slice down the panel */
 cap=C42(POOL_F32_32_0);y=(f32)(cap+g_f32(ctx,rect+PANEL_RECT_Y));write_f32(ctx,q+SPR_Y0,y);write_f32(ctx,q+SPR_V0,C42(POOL_F32_0_125));write_f32(ctx,q+SPR_V1,C42(POOL_F32_0_25));
 f32 scale=g_f32(ctx,rect+PANEL_RECT_SCALE),center=g_f32(ctx,rect+PANEL_RECT_SCALE_CENTER),step=(f32)(cap*scale);write_f32(ctx,q+SPR_Y0,fmaf(scale,(f32)(y-center),center));
 h=cv42(ctx,sp+0x50,height^0x80000000u,G_F64_I2D_BIAS);f32 remaining=(f32)(h-C42(POOL_F32_64_0));
 while(remaining>=C42(POOL_F32_0_0B)){
  if(remaining<cap){step=(f32)(remaining*g_f32(ctx,rect+PANEL_RECT_SCALE));write_f32(ctx,q+SPR_V1,(f32)((f32)(cap+remaining)*C42(POOL_F32_1_256)));}
  write_f32(ctx,q+SPR_Y1,(f32)(g_f32(ctx,q+SPR_Y0)+step));guest_call(ctx,PSO3_WinBar_DrawThreeSlice,self,q,rect);remaining=(f32)(remaining-cap);write_f32(ctx,q+SPR_Y0,(f32)(g_f32(ctx,q+SPR_Y0)+step));
 }
 /* finish the 2D batch and draw the border */
 guest_call(ctx,PSO3_Nj_End2D_8038D650);guest_call(ctx,PSO3_Ui_DrawBlendedLineStrip,self,rect);port_frame_leave(ctx,0xC0);
}

/** 801318A0 PSO3_EnvSound_SetField88_Thunk (8 instructions). Forward the environmental sound index and value to its setter. */
void port_EnvSound_SetField88_Thunk(CPUState* ctx){guest_call(ctx,PSO3_EnvSound_SetField88,ctx->gpr[3],ctx->gpr[4]);}
/** 802A2690 PSO3_ByteSwap16At2_Thunk49 (8 instructions). Forward a packet field to the 16-bit byte-swap helper. */
void port_ByteSwap16At2_Thunk49(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap16AtPlus2,ctx->gpr[3]);}
/** 801CA26C PSO3_ByteSwap16And32_Alt12 (9 instructions). Convert the nested network record beginning four bytes into the input. */
void port_ByteSwap16And32_Alt12(CPUState* ctx){guest_call(ctx,PSO3_ByteSwap16And32_Alt6,ctx->gpr[3]+4);}
/** 801D6B84 PSO3_Array_PushSelf (10 instructions). Append this object to the global per-frame array. */
void port_Array_PushSelf(CPUState* ctx){guest_call(ctx,PSO3_Array_Push30,g_u32(ctx,G_FIELD_ITEM_LIST),ctx->gpr[3]);}
/** 801D7310 PSO3_Array30_Init32xMinus1 (10 instructions). Reset 32 array slots to minus one and clear the used count. */
void port_Array30_Init32xMinus1(CPUState* ctx){u32 self=ctx->gpr[3];for(u32 i=0;i<32;++i)g_w32(ctx,self+ARRAY_SLOTS+i*4,0xFFFFFFFFu);g_w32(ctx,self+ARRAY_COUNT,0);}
/** 80131CFC PSO3_Audio_StopBgm (10 instructions). Query the global BGM controller's stop-state predicate. */
void port_Audio_StopBgm(CPUState* ctx){guest_call(ctx,PSO3_Object_Check298Is1,G_SOUND_OBJ);}
/** 8013453C PSO3_TObject_IsAliveChain (11 instructions). Return whether every object in the parent chain is free of the deletion flag. */
void port_TObject_IsAliveChain(CPUState* ctx){u32 p=ctx->gpr[3];while(p){if(g_u16(ctx,p+TOBJ_FLAGS)&1){ctx->gpr[3]=0;return;}p=g_u32(ctx,p+TOBJ_PARENT);}ctx->gpr[3]=1;}
/** 801AC888 PSO3_Mode_StubbedModeFlag (11 instructions). Return whether the split-screen predicate is exactly one. */
void port_Mode_StubbedModeFlag(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)==1;}
/** 801CAF8C PSO3_Struct474_Copy (11 instructions). Copy the board record as one leading word and 282 word pairs in forward order. */
void port_Struct474_Copy(CPUState* ctx){u32 dst=ctx->gpr[3],src=ctx->gpr[4];g_w32(ctx,dst,g_u32(ctx,src));for(u32 i=0;i<282;++i){u32 a=g_u32(ctx,src+4+i*8),b=g_u32(ctx,src+8+i*8);g_w32(ctx,dst+4+i*8,a);g_w32(ctx,dst+8+i*8,b);}}
/** 802A4874 PSO3_State_AdvanceGlobal (11 instructions). Advance the global battle sequence if it exists. */
void port_State_AdvanceGlobal(CPUState* ctx){u32 p=g_u32(ctx,G_TRADE_STATE_OBJECT);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_State_Advance24,p);}
/** 80196018 PSO3_EffSlot_DispatchViaThunk (12 instructions). Dispatch the object's effect slot with the forwarded parameters and zero defaults. */
void port_EffSlot_DispatchViaThunk(CPUState* ctx){guest_call(ctx,PSO3_EffSlot_Dispatch,g_u8(ctx,ctx->gpr[3]+0x1C),ctx->gpr[4],ctx->gpr[5],0,ctx->gpr[6],0);}
/** 8019C6D4 PSO3_TObjPathObj_Update (12 instructions). Invoke the path object's virtual update method at vtable offset34. */
void port_TObjPathObj_Update(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,g_u32(ctx,g_u32(ctx,self+TOBJ_VTABLE)+0x34),self);}
/** 803070A8 PSO3_Mem_MoveThunk10 (12 instructions). Set the draw-line color and copy its four three-component points. */
void port_Mem_MoveThunk10(CPUState* ctx){u32 self=ctx->gpr[3],src=ctx->gpr[5];g_w32(ctx,self+0x1C,ctx->gpr[4]);guest_call(ctx,SDK_memmove,self+0x20,src,0x30);}
/* DeckEditEntry fields (named in readability round 3). */
enum {
    DECKENTRY_ACTIVE = 0x48,   /* u8 active flag: 1 set by Activate2, 0 by ClearFlag48 */
};

/** 80285320 PSO3_Object_Activate2 (12 instructions). Activate the live card, snapshot its position and set its active state. */
void port_Object_Activate2(CPUState* ctx){u32 self=ctx->gpr[3];g_w8(ctx,self+DECKENTRY_ACTIVE,1);g_w16(ctx,self+0x42,g_u16(ctx,self+0x40));guest_call(ctx,PSO3_Object_Set20One,self);}
/** 801C1944 PSO3_Table_Init8x6 (13 instructions). Initialize eight six-word row descriptors with the supplied depth and minus-one IDs. */
void port_Table_Init8x6(CPUState* ctx){u32 p=ctx->gpr[3];double depth=ctx->fpr[1];for(u32 i=0;i<8;++i,p+=0x18){write_f32(ctx,p,C42(0x4CD0));write_f32(ctx,p+4,C42(0x4CD0));write_f32(ctx,p+8,depth);write_f32(ctx,p+12,C42(0x4CD0));write_f32(ctx,p+16,C42(0x4CD0));g_w32(ctx,p+20,0xFFFFFFFFu);}ctx->gpr[3]=p;}
/** 801AC7A4 PSO3_Mode_StubbedModeFlagOrTrue (13 instructions). Return the global mode flag in split-screen mode, otherwise true. */
void port_Mode_StubbedModeFlagOrTrue(CPUState* ctx){if(guest_call(ctx,PSO3_Mode_StubbedModeFlag)==1)guest_call(ctx,PSO3_GetGlobal7A98);else ctx->gpr[3]=1;}
/** 8027A268 PSO3_TCDeckEdit_DeleteGlobal42A0 (13 instructions). Delete and clear the globally owned deck-edit UI object. */
void port_TCDeckEdit_DeleteGlobal42A0(CPUState* ctx){u32 p=g_u32(ctx,G_DECKEDIT_YESNO_POPUP);ctx->gpr[3]=p;if(p){guest_call(ctx,PSO3_UIObject_DeleteWrap,p);g_w32(ctx,G_DECKEDIT_YESNO_POPUP,0);}}
/** 8014D5FC PSO3_Text_CountCommas (13 instructions). Return the text cursor after enough commas to reach the requested field, or its terminator. */
void port_Text_CountCommas(CPUState* ctx){u32 text=ctx->gpr[3],field=ctx->gpr[4]+1;while((s32)field<(s32)ctx->gpr[5]){u32 ch=g_u8(ctx,text);if(!ch)break;++text;if(ch==',')++field;}ctx->gpr[3]=text;}
/** 802A472C PSO3_Battle_SetStateFromSlotIfActive (13 instructions). Apply the supplied slot to the global battle state when present. */
void port_Battle_SetStateFromSlotIfActive(CPUState* ctx){u32 slot=ctx->gpr[3],p=g_u32(ctx,G_TRADE_STATE_OBJECT);if(p)guest_call(ctx,PSO3_Battle_SetStateFromSlot,p,slot);}
/** 801C97BC PSO3_SE_Play_Thunk6 (13 instructions). Play the information-menu sound51433 with default parameters. */
void port_SE_Play_Thunk6(CPUState* ctx){play_sound(ctx,0x51433);}
/** 80279A24 PSO3_Text27_GetOrDefault (14 instructions). Return text from group27, or the default string for a negative index. */
void port_Text27_GetOrDefault(CPUState* ctx){s32 id=(s32)ctx->gpr[3];if(id<0)ctx->gpr[3]=g_u32(ctx,G_TEXT27_EMPTY_STRING);else guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x27,(u32)id);}
/** 80173784 PSO3_Object_InitAndClear8 (14 instructions). Initialize the two-component position and clear its animation counter; return the object. */
void port_Object_InitAndClear8(CPUState* ctx){u32 self=ctx->gpr[3],src=ctx->gpr[4];guest_call(ctx,PSO3_CopyPairOrDefault,self,src);g_w32(ctx,self+8,0);ctx->gpr[3]=self;}
/** 8015479C PSO3_ShortCut_Call1547d4IfActive (14 instructions). Set the shortcut child's flag when the shortcut manager and child exist. */
void port_ShortCut_Call1547d4IfActive(CPUState* ctx){u32 p=g_u32(ctx,G_WINCTRL_INSTANCE);if(p)p=g_u32(ctx,p+0x3C);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_Object_Set1eBit3,p);}
/** 801547E4 PSO3_ShortCut_Call15481cIfActive (14 instructions). Clear shortcut-child flags when the shortcut manager and child exist. */
void port_ShortCut_Call15481cIfActive(CPUState* ctx){u32 p=g_u32(ctx,G_WINCTRL_INSTANCE);if(p)p=g_u32(ctx,p+0x3C);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_Object_Clear1eBits,p);}
/** 801C9548 PSO3_Vec2_CopyViaThunk12 (14 instructions). Copy the constant position to a non-null indexed window child. */
void port_Vec2_CopyViaThunk12(CPUState* ctx){u32 p=g_u32(ctx,ctx->gpr[3]+0x64+ctx->gpr[4]*4);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_Vec2_Copy_Thunk12,p,g_u32(ctx,GUEST_R2-0x4DB0));}
/** 802719C8 PSO3_TCShopDeckSequence_OnOpen (14 instructions). Open the card-shop base sequence and mark the shop window active. */
void port_TCShopDeckSequence_OnOpen(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_TShopSequence_OnOpen,self);guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,1);}
static void free42(CPUState* ctx){u32 self=ctx->gpr[3];if(self&&(s16)ctx->gpr[4]>0)guest_call(ctx,PSO3_SysFree_8002C634,self);ctx->gpr[3]=self;}
/** 80173748 PSO3_SysFree_Thunk30 (15 instructions). Free a non-null position object only for a positive signed destructor flag, returning self. */
void port_SysFree_Thunk30(CPUState* ctx){free42(ctx);}
/** 801829C8 PSO3_SysFree_Thunk29 (15 instructions). Free a non-null UI object only for a positive signed destructor flag, returning self. */
void port_SysFree_Thunk29(CPUState* ctx){free42(ctx);}
/** 80172D90 PSO3_SysFree_Thunk31 (15 instructions). Free a non-null widget object only for a positive signed destructor flag, returning self. */
void port_SysFree_Thunk31(CPUState* ctx){free42(ctx);}
/** 8014E94C PSO3_Vec2_Copy_Thunk8 (15 instructions). Copy a target size to both the target and current window size pairs. */
void port_Vec2_Copy_Thunk8(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+0x3C,ctx->gpr[4]);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+0x4C,self+0x3C);}
/** 8014E988 PSO3_Vec2_Copy_Thunk7 (15 instructions). Copy a target position to both the target and current window position pairs. */
void port_Vec2_Copy_Thunk7(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+0x34,ctx->gpr[4]);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,self+0x44,self+0x34);}
/** 801C9DEC PSO3_Str_AppendTextId (15 instructions). Look up a text ID and forward its string to bounded append. */
void port_Str_AppendTextId(CPUState* ctx){u32 dst=ctx->gpr[4],size=ctx->gpr[5],text=guest_call(ctx,PSO3_TextTable_GetString,ctx->gpr[3]);guest_call(ctx,PSO3_Str_AppendBounded,text,dst,size);}
/** 8027E39C PSO3_Vt80486574_Ctor (15 instructions). Initialize the base object and install the deck-layer vtable; return self. */
void port_Vt80486574_Ctor(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Vt8036eb24_Init,self,ctx->gpr[4]);g_w32(ctx,self+TOBJ_VTABLE,0x80486574u);ctx->gpr[3]=self;}
/** 80285358 PSO3_Vt80486568_Ctor (15 instructions). Initialize the base object and install the live-card vtable; return self. */
void port_Vt80486568_Ctor(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Vt8036eb24_Init,self,ctx->gpr[4]);g_w32(ctx,self+TOBJ_VTABLE,0x80486568u);ctx->gpr[3]=self;}
/* TCDeckEdit fields (named in readability round 3). */
enum {
    SUBDECK_PAD_SLOT = 0xC20,   /* u32 controller slot of the editing player */
};

/** 80280DD0 PSO3_TCDeckEdit_GetC20UnlessPlayerBusy (16 instructions). Return zero while a local player exists, otherwise the deck editor's controller slot. */
void port_TCDeckEdit_GetC20UnlessPlayerBusy(CPUState* ctx){u32 self=ctx->gpr[3];ctx->gpr[3]=guest_call(ctx,PSO3_TObjPlayer_GetLocalPlayer)?0:g_u32(ctx,self+SUBDECK_PAD_SLOT);}
/** 80152F38 PSO3_GameData_GetEntry58ViaThunk (16 instructions). Resolve a game-data entry and install its rectangle in the window part. */
void port_GameData_GetEntry58ViaThunk(CPUState* ctx){u32 self=ctx->gpr[3],entry=guest_call(ctx,PSO3_GameData_GetEntry58,ctx->gpr[4]);guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect_Thunk,self,entry);}
