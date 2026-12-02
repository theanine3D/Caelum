/* Batch41: symbol-chat drawing, deck/window controls and shared online UI helpers. */
#include "port.h"
#include <math.h>
#define C41(off) g_f32(ctx,GUEST_R2-(off))
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 a,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,a,x.u);}
static f32 cv41(CPUState* ctx,u32 at,u32 lo,u32 magic){union{u64 u;f64 d;}m={((u64)g_u32(ctx,magic)<<32)|g_u32(ctx,magic+4)},x={((u64)0x43300000u<<32)|lo};g_w32(ctx,at,0x43300000);g_w32(ctx,at+4,lo);return (f32)(x.d-m.d);}
static void draw41(CPUState* ctx,u32 owner,u32 q,f32 depth){guest_call(ctx,PSO3_Window_ScaleRect_801585A0,owner,q);set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,q);}
/* Constants from the constant pool (named by value). */
#define K_F32_32 0x5870 /* r2-0x5870: f32 32 */
#define K_F32_185 0x586C /* r2-0x586C: f32 185 */
#define K_F32_22 0x5868 /* r2-0x5868: f32 22 */
#define K_F32_0_5 0x5864 /* r2-0x5864: f32 0.5 */
#define K_F32_40 0x5894 /* r2-0x5894: f32 40 */
#define K_F32_10 0x5880 /* r2-0x5880: f32 10 */
#define K_F32_9 0x588C /* r2-0x588C: f32 9 */
#define K_F32_16 0x5890 /* r2-0x5890: f32 16 */
#define K_F32_0_166667 0x5918 /* r2-0x5918: f32 0.166666672 */
#define K_F32_N1 0x5910 /* r2-0x5910: f32 -1 */
#define K_F32_0_2691 0x590C /* r2-0x590C: f32 0.269099981 */
#define K_F32_12 0x5914 /* r2-0x5914: f32 12 */
#define K_F32_0_871094 0x5908 /* r2-0x5908: f32 0.87109375 */
#define K_F32_0 0x5904 /* r2-0x5904: f32 0 */
#define K_F32_0_917969 0x5900 /* r2-0x5900: f32 0.91796875 */
#define K_F32_0_046875 0x58FC /* r2-0x58FC: f32 0.046875 */
#define K_F32_0_964844 0x58F8 /* r2-0x58F8: f32 0.96484375 */
#define K_F32_0_09375 0x58F4 /* r2-0x58F4: f32 0.09375 */
#define K_F32_N1_B 0x58E0 /* r2-0x58E0: f32 -1 */
#define K_F32_0_1794 0x58DC /* r2-0x58DC: f32 0.179399997 */
#define K_F32_0_9375 0x58D8 /* r2-0x58D8: f32 0.9375 */
#define K_F32_0_152344 0x58D4 /* r2-0x58D4: f32 0.15234375 */
#define K_F32_0_992188 0x58D0 /* r2-0x58D0: f32 0.9921875 */
#define K_F32_0_207031 0x58CC /* r2-0x58CC: f32 0.20703125 */
#define K_F32_12_B 0x58C4 /* r2-0x58C4: f32 12 */
#define K_F32_112 0x58C8 /* r2-0x58C8: f32 112 */
#define K_F32_50 0x58C0 /* r2-0x58C0: f32 50 */
#define K_F32_14 0x58BC /* r2-0x58BC: f32 14 */
#define K_F32_0_871094_B 0x58B8 /* r2-0x58B8: f32 0.87109375 */
#define K_F32_0_925781 0x58B4 /* r2-0x58B4: f32 0.92578125 */
#define K_F32_0_0598 0x5CD4 /* r2-0x5CD4: f32 0.059799999 */
#define K_F32_1 0x5D10 /* r2-0x5D10: f32 1 */
#define K_F32_26 0x5CF4 /* r2-0x5CF4: f32 26 */
#define K_F32_3 0x5CD0 /* r2-0x5CD0: f32 3 */
#define K_F32_304 0x5CCC /* r2-0x5CCC: f32 304 */
#define K_F32_133 0x5CC8 /* r2-0x5CC8: f32 133 */
#define K_F32_N1_C 0x5CF0 /* r2-0x5CF0: f32 -1 */
#define K_F32_2 0x5CDC /* r2-0x5CDC: f32 2 */
#define K_F32_20 0x5CC4 /* r2-0x5CC4: f32 20 */
#define K_F32_0_B 0x4CC0 /* r2-0x4CC0: f32 0 */
#define K_F32_0_2 0x4CBC /* r2-0x4CBC: f32 0.200000003 */
#define K_F32_20_B 0x4DE0 /* r2-0x4DE0: f32 20 */
#define K_F32_18 0x4DB4 /* r2-0x4DB4: f32 18 */
#define K_F32_0_015625 0x4DB8 /* r2-0x4DB8: f32 0.015625 */
#define K_F32_1_B 0x4CB8 /* r2-0x4CB8: f32 1 */
#define K_F32_N260 0x4D70 /* r2-0x4D70: f32 -260 */
#define K_F32_240 0x4D8C /* r2-0x4D8C: f32 240 */
#define K_F32_50_B 0x4D94 /* r2-0x4D94: f32 50 */
#define K_F32_700 0x5CAC /* r2-0x5CAC: f32 700 */
#define K_F32_N1_D 0x5F58 /* r2-0x5F58: f32 -1 */
#define K_F32_0_22425 0x5F54 /* r2-0x5F54: f32 0.224249989 */
#define K_F32_0_5_B 0x5F6C /* r2-0x5F6C: f32 0.5 */
#define K_F32_7 0x5F60 /* r2-0x5F60: f32 7 */
#define K_F32_1_C 0x5F5C /* r2-0x5F5C: f32 1 */
#define K_F32_15 0x5F50 /* r2-0x5F50: f32 15 */
#define K_F32_0_00390625 0x5F48 /* r2-0x5F48: f32 0.00390625 */
#define K_F32_14_B 0x5F4C /* r2-0x5F4C: f32 14 */
#define K_F32_12_C 0x5F64 /* r2-0x5F64: f32 12 */
#define K_F32_21 0x5E48 /* r2-0x5E48: f32 21 */
#define K_F32_7_5 0x5E44 /* r2-0x5E44: f32 7.5 */
#define K_F32_17 0x5E40 /* r2-0x5E40: f32 17 */
#define K_F32_0_C 0x5E4C /* r2-0x5E4C: f32 0 */
#define K_F32_N1_E 0x5E3C /* r2-0x5E3C: f32 -1 */
#define K_F32_0_299 0x5E38 /* r2-0x5E38: f32 0.298999995 */
#define K_F32_0_5_C 0x420C /* r2-0x420C: f32 0.5 */
#define K_F32_0_D 0x4210 /* r2-0x4210: f32 0 */
#define K_F32_255 0x4204 /* r2-0x4204: f32 255 */
#define K_F32_20_C 0x4200 /* r2-0x4200: f32 20 */
#define I2D_MAGIC_803F37D0 G_F64_INT_BIAS_803F37D0 /* int->double conversion constant 0x4330000080000000 (2^52+2^31) */
#define I2D_MAGIC_803F3718 G_I2D_MAGIC_803F3718 /* int->double conversion constant 0x4330000080000000 (2^52+2^31) */
#define I2D_MAGIC_803F37A8 G_I2D_MAGIC_803F37A8 /* int->double conversion constant 0x4330000080000000 (2^52+2^31) */
#define I2D_MAGIC_803F3278 G_INT_TO_F64_BIAS_A /* int->double conversion constant 0x4330000080000000 (2^52+2^31) */
#define I2D_MAGIC_803F3030 G_I2D_MAGIC_803F3030 /* int->double conversion constant 0x4330000080000000 (2^52+2^31) */

/* Draw parameters (the "rect" the window system passes to draw functions). */
enum{
 DRAWP_X=0x10,       /* f32 window origin x */
 DRAWP_Y=0x14,       /* f32 window origin y */
 DRAWP_SCALE_Y=0x2C,   /* f32 */
 DRAWP_TIME=0x30,    /* s32 frames since opening (negative = not shown yet) */
 DRAWP_COLOR=0x34,   /* u32 ARGB, the alpha byte fades the window */
 DRAWP_DEPTH=0x38    /* f32 z */
};
/* Sprite quad record read by Nj_DrawSpriteQuad: two corners and their texture coordinates. */
enum{ SPQ_X0=0, SPQ_Y0=4, SPQ_X1=8, SPQ_Y1=0xC, SPQ_U0=0x10, SPQ_V0=0x14, SPQ_U1=0x18, SPQ_V1=0x1C };
#define COLOR_WHITE_ARGB 0xFFFFFFFFu
#define COLOR_GREY_ARGB 0xFF808080u
#define COLOR_RED_ARGB 0xFFFF0000u
#define COLOR_DARK_GREY_ARGB 0xFF333333u
/* Symbol chat (TWindowSubSymbolChat*): window fields, the chat record and window parts. */
enum{
 SYMCHAT_ENABLED_BITS=0x64,   /* u8 which button groups are available (1, 2, 4) */
 SYMCHAT_COLOR_SEL_PTR=0x68,  /* u32 -> s8 index of the selected palette color */
 SCREC_DECOR=4,               /* chat record: u16[4] packed decoration parts (id / flags) */
 SCREC_FACES=0xC,             /* chat record: face parts, 4 bytes each (id, ..., flags at +3) */
 SPART_X=0xC, SPART_Y=0x10, SPART_W=0x14, SPART_H=0x18,
 SPART_COLOR=0x30,            /* u32 ARGB tint */
 SPART_MODE=0x38              /* u32 draw mode (0 or 7) */
};
/* TCDeckEdit fields. */
enum{
 DECKEDIT_SCROLLBAR=0x1C, DECKEDIT_CARD_VIEWER=0x24, DECKEDIT_SORT_MENU=0x34, DECKEDIT_INFO_PANEL=0x94,
 DECKEDIT_HINT_LAYOUT=0x68,   /* layout element whose hint icons depend on the cursor */
 DECKEDIT_HELP_TEXT=0x150, DECKEDIT_HELP_COLOR=0x154,
 DECKEDIT_SELECTED=0x61C,     /* u32 index of the selected card object */
 DECKEDIT_CARD_COUNT=0xD34, DECKEDIT_PACKAGE=0x24C8, DECKEDIT_CURSOR=0x24DC
};
#define KB_FRAME_RGB 0xA6B3 /* line color of the soft keyboard frame (alpha comes from the window) */
/* Select-panel (TWindowThunkA) fields. */
enum{ SELPANEL_SCALE=0x58, SELPANEL_DISABLED=0x64, SELPANEL_THRESHOLD=0x68, SELPANEL_CURRENT=0x6C };
/* Player slot flags kept by TCCMenuSeqBase (RuleFlags_Test / Set/ClearPlayerSlotFlags). */
enum{ PSLOT_ACTIVE=1, PSLOT_ENABLE_PENDING=4, PSLOT_ENABLED=8, PSLOT_DISABLE_PENDING=0x10, PSLOT_LEFT=0x20, STK_PRESENT=8 };
#define PLAYER_SELECT_WINDOW G_PLAYERSEL_WINDOW /* the player-selection window (0 = none) */
/* WordSelect window fields. */
enum{ WSEL_WINDOW_SLOT=0x20, WSEL_WINDOWS=0x24, WSEL_SENTENCE_WIN=0x80, WSEL_WORD_INDEX=0x8C, WSEL_PREVIEW_INDEX=0x90,
 WSEL_PREV_CATEGORY=0xB0, WSEL_CATEGORY=0xB4, WSEL_FIELD_COUNT=0xBC, WSEL_PAGE_READY=0xAC };
/* TWindowMainMenu fields and item ids. */
enum{ MMENU_MESSAGE_WIN=0x24, MMENU_STATUS_WIN=0x28, MMENU_KEYS_WIN=0x2C, MMENU_BOOK_WIN=0x30, MMENU_HOVER=0x54, MMENU_PLAYER=0x60,
 MMITEM_KEYS=7, MMITEM_STATUS=30, MMITEM_BOOK=34 };
/* Number-entry arrows. */
enum{ STK_UV_TABLE=8, STK_UV_TABLE_B=0x10, STK_QUAD=0x18 };
/* TNumberWidget fields. */
enum{ NUMW_FLAGS=2, NUMW_X=0xC, NUMW_Y=0x10, NUMW_Z=0x1C, NUMW_COLOR=0x20, NUMW_VALUE=0x24 };
/* LayoutElem text drawing: self fields and stack slots. */
enum{ LAYOUT_ELEMS=4, LAYOUT_ELEM_STRIDE=0x3C, LAYOUT_ELEM_WIDTH=8, LAYOUT_TEXT_POS=0xC,
 LAYOUT_R=0x14, LAYOUT_G=0x18, LAYOUT_B=0x1C, LAYOUT_A=0x20,
 STK_FONT_FLAGS=8, STK_POS_X=0xC, STK_POS_Y=0x10, STK_POS_Z=0x14, STK_VEC_X=0x18, STK_VEC_Y=0x1C, STK_VEC_Z=0x20, STK_LINE=0x24 };
 /* names shared with the other files */
enum{ WINDOW_PARTS=0x24, AE_ELEM=0x1C, MSG_SLOT_TABLE=0x80, WINDOW_CUR_INDEX=0x78,
 SELCHARA_LIST_INDEX=0x8C, SELCHARA_GLOW_SCALE=0x98, CHARA_AE_PACKAGE=0x9C, SELCHARA_LAYER_GLOW=0xA8, SELCHARA_LAYER_LIST=0xAC,
 SELCHARA_LAYER_INFO=0xB4, CHARA_TYPE_LAYER=0xB8, SELCHARA_LAYER_ATTR=0xBC,
 DECKEDIT_ROOT_LAYER=0x60, DECKEDIT_MODE=0x630, DECKEDIT_NEXT_MODE=0x634, DECKEDIT_PROTECTED=0x638, DECKEDIT_SAVED_MODE=0x670,
 CARDDEF_CLASS=0x96, CR_KIND=0x44 };

/** 80180104 PSO3_TWindowSubSymbolChatHelp_DrawButtonHints (164 instructions). Draw button icons and glyphs, dimming unavailable actions. Pass 0 also draws the color palette via DrawColoredScaledQuadAlt. */
void port_TWindowSubSymbolChatHelp_DrawButtonHints(CPUState* ctx){
 /* Nothing to draw until the window is shown (DRAWP_TIME < 0). */
 u32 self=ctx->gpr[3],rect=ctx->gpr[4];if(g_s32(ctx,rect+DRAWP_TIME)<0)return;
 /* Pass 0 draws the icons from the window-icon texture list, pass 1 the button glyphs. */
 for(u32 pass=0;pass<2;++pass){guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);if(!pass)guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));else guest_call(ctx,PSO3_Nj_SetTexList_Thunk2);guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,pass?1:2,COLOR_WHITE_ARGB);
  u32 fn=pass?PSO3_TWindowSubSymbolChatHelp_DrawButtonGlyph:PSO3_SymbolChatHelp_DrawIcon;guest_call(ctx,fn,self,rect,0,COLOR_WHITE_ARGB);guest_call(ctx,fn,self,rect,1,COLOR_WHITE_ARGB);
  /* Buttons 2..5 are drawn white when their enable bit is set, otherwise dimmed grey. */
  for(u32 i=2;i<6;++i){u32 flag=i==2?1:i==3?2:4;guest_call(ctx,fn,self,rect,i,(g_u8(ctx,self+SYMCHAT_ENABLED_BITS)&flag)?COLOR_WHITE_ARGB:COLOR_GREY_ARGB);}
  if(!pass)guest_call(ctx,PSO3_Ui_DrawColoredScaledQuadAlt,self,rect);guest_call(ctx,PSO3_Nj_End2D_8038D650);
 }
}

/* Global_Get5d70 block fields (named in readability round 3). */
enum {
    GLOBAL5D70_CHAT_RECORD = 0x1C,   /* offset of the symbol chat record (SCREC_*) in the block */
};

/** 80180D44 PSO3_TWindowSubSymbolChatParts_DrawCurrentFace (172 instructions). Lay out face parts and decorations in a four-column preview grid. The record holds up to four decorations and the face parts. */
void port_TWindowSubSymbolChatParts_DrawCurrentFace(CPUState* ctx){
 u32 self=ctx->gpr[3],rect=ctx->gpr[4],sp=port_frame_enter(ctx,0xA0),data=guest_call(ctx,PSO3_Global_Get5d70)+GLOBAL5D70_CHAT_RECORD;
 /* The three part windows: face (entry 1), decoration (entry 2) and the background (entry 0). */
 u32 face=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,1),decor=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,2),back=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,0);
 /* Set up the face and background parts; the background is scaled to its size. */
 g_w32(ctx,face+SPART_MODE,7);g_w32(ctx,face+SPART_COLOR,0xFFFFFFFFu);g_w32(ctx,back+SPART_COLOR,0xFFFFFFFFu);write_f32(ctx,back+SPART_W,C41(K_F32_32));write_f32(ctx,back+SPART_H,C41(K_F32_32));set_fpr(ctx,1,C41(K_F32_185));set_fpr(ctx,2,C41(K_F32_22));guest_call(ctx,PSO3_TWindowPart_SetScaledRect,back);
 /* Faces: place each used face part on a four-column grid, background first, and draw it. */
 g_w32(ctx,back+SPART_MODE,0);write_f32(ctx,back+0x1C,C41(K_F32_0_5));guest_call(ctx,PSO3_WinFlags2_Clear2,back);s32 n=(s32)guest_call(ctx,PSO3_Object_GetFreeSlots);guest_call(ctx,PSO3_WinFlags2_Set2,decor);u32 col=0,row=0;
 for(s32 i=0;i<n;++i){f32 x=cv41(ctx,sp+8,col^0x80000000u,I2D_MAGIC_803F37D0),y=cv41(ctx,sp+0x10,row^0x80000000u,I2D_MAGIC_803F37D0);
  write_f32(ctx,back+SPART_X,fmaf(C41(K_F32_40),x,C41(K_F32_10)));write_f32(ctx,back+SPART_Y,fmaf(C41(K_F32_40),y,C41(K_F32_9)));write_f32(ctx,face+SPART_X,(f32)(C41(K_F32_16)+g_f32(ctx,back+SPART_X)));write_f32(ctx,face+SPART_Y,(f32)(C41(K_F32_16)+g_f32(ctx,back+SPART_Y)));
  u32 part=data+SCREC_FACES+(u32)i*4,flags=g_u8(ctx,part+3);guest_call(ctx,PSO3_TWindowPart_SetFlagAndRectAlt,face,(u32)g_s8(ctx,part),flags&1,(flags>>1)&1);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,rect);if(++col>=4){col=0;++row;}
 }
 /* Decorations: continue the grid with the packed decoration parts (0xFF = empty slot). */
 g_w32(ctx,back+SPART_MODE,7);u32 start=n>0?0:(u32)-n;
 for(u32 i=start;i<4;++i){u32 packed=g_u16(ctx,data+SCREC_DECOR+i*2);if((packed&0xFF)==0xFF)continue;
  f32 x=cv41(ctx,sp+0x10,col^0x80000000u,I2D_MAGIC_803F37D0),y=cv41(ctx,sp+8,row^0x80000000u,I2D_MAGIC_803F37D0);write_f32(ctx,face+SPART_X,fmaf(C41(K_F32_40),x,C41(K_F32_10)));write_f32(ctx,face+SPART_Y,fmaf(C41(K_F32_40),y,C41(K_F32_9)));
  guest_call(ctx,PSO3_TWindowPart_SetFlagAndRect,face,decor,back,packed&0xFF,(packed>>8)&7,(packed>>11)&1,(packed>>12)&1,i);guest_call(ctx,PSO3_WinParts_UpdateAll,self,self+WINDOW_PARTS,rect);if(++col>=4){col=0;++row;}
 }port_frame_leave(ctx,0xA0);
}

/** 8017F6A0 PSO3_SymbolChat_DrawCursorFrame (173 instructions). Draw four animated cursor corners with the opening alpha ramp. */
void port_SymbolChat_DrawCursorFrame(CPUState* ctx){
 u32 self=ctx->gpr[3],pos=ctx->gpr[4];f32 size=(f32)ctx->fpr[1],speed=(f32)ctx->fpr[2];s32 age=g_s32(ctx,self+DRAWP_TIME);if(age<0)return;
 /* Alpha ramps up over the first 6 frames after opening (age*255 scaled by 1/6). */
 u32 sp=port_frame_enter(ctx,0xB0),q=sp+8,color=0xFF000000u;
 if(age<6){f32 v=cv41(ctx,sp+0x28,((u32)age*255)^0x80000000u,I2D_MAGIC_803F3718);set_fpr(ctx,1,(f32)(C41(K_F32_0_166667)*v));color=guest_call(ctx,SDK___cvt_fp2unsigned)<<24;}
 /* Corner positions: window origin plus pos, pulsing in and out with the 16-frame figure tick. */
 f32 depth=(f32)(C41(K_F32_N1)/(f32)(C41(K_F32_0_2691)+g_f32(ctx,self+DRAWP_DEPTH))),phase=cv41(ctx,sp+0x28,(g_u32(ctx,G_GAME_FIGURE_TICK)&15)^0x80000000u,I2D_MAGIC_803F3718);
 f32 x=(f32)(g_f32(ctx,self+DRAWP_X)+g_f32(ctx,pos)),y=(f32)(g_f32(ctx,self+DRAWP_Y)+g_f32(ctx,pos+4)),inset=(f32)(size-C41(K_F32_12)),pulse=(f32)(phase*speed),left=(f32)(x+pulse),top=(f32)(y+pulse),cap=C41(K_F32_12);
 /* Draw the top-left, top-right, bottom-right and bottom-left corner sprites, flipping the UVs each time. */
 guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,2,color|0xFFFFFFu);
 write_f32(ctx,q,left);write_f32(ctx,q+SPQ_Y0,top);write_f32(ctx,q+SPQ_X1,(f32)(cap+left));write_f32(ctx,q+SPQ_Y1,(f32)(cap+top));write_f32(ctx,q+SPQ_U0,C41(K_F32_0_871094));write_f32(ctx,q+SPQ_V0,C41(K_F32_0));write_f32(ctx,q+SPQ_U1,C41(K_F32_0_917969));write_f32(ctx,q+SPQ_V1,C41(K_F32_0_046875));draw41(ctx,self,q,depth);
 f32 right=(f32)(inset+(f32)(x-pulse));write_f32(ctx,q,right);write_f32(ctx,q+SPQ_Y0,top);write_f32(ctx,q+SPQ_X1,(f32)(cap+right));write_f32(ctx,q+SPQ_Y1,(f32)(cap+top));write_f32(ctx,q+SPQ_U0,C41(K_F32_0_917969));write_f32(ctx,q+SPQ_U1,C41(K_F32_0_964844));draw41(ctx,self,q,depth);
 f32 bottom=(f32)(inset+(f32)(y-pulse));write_f32(ctx,q,right);write_f32(ctx,q+SPQ_Y0,bottom);write_f32(ctx,q+SPQ_X1,(f32)(cap+right));write_f32(ctx,q+SPQ_Y1,(f32)(cap+bottom));write_f32(ctx,q+SPQ_V0,C41(K_F32_0_046875));write_f32(ctx,q+SPQ_V1,C41(K_F32_0_09375));draw41(ctx,self,q,depth);
 write_f32(ctx,q,left);write_f32(ctx,q+SPQ_Y0,bottom);write_f32(ctx,q+SPQ_X1,(f32)(cap+left));write_f32(ctx,q+SPQ_Y1,(f32)(cap+bottom));write_f32(ctx,q+SPQ_U0,C41(K_F32_0_871094));write_f32(ctx,q+SPQ_U1,C41(K_F32_0_917969));draw41(ctx,self,q,depth);guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0xB0);
}

/** 8017FCB8 PSO3_Ui_DrawColoredScaledQuadAlt (139 instructions). Draw eight palette chips and the selected-color outline. */
void port_Ui_DrawColoredScaledQuadAlt(CPUState* ctx){
 u32 self=ctx->gpr[3],rect=ctx->gpr[4],sp=port_frame_enter(ctx,0xA0),q=sp+8;f32 depth=(f32)(C41(K_F32_N1_B)/(f32)(C41(K_F32_0_1794)+g_f32(ctx,rect+DRAWP_DEPTH)));
 write_f32(ctx,q+SPQ_U0,C41(K_F32_0_9375));write_f32(ctx,q+SPQ_V0,C41(K_F32_0_152344));write_f32(ctx,q+SPQ_U1,C41(K_F32_0_992188));write_f32(ctx,q+SPQ_V1,C41(K_F32_0_207031));
 /* One chip per palette entry (two tables, chosen by enable bit 2), laid out in a row. */
 for(u32 i=0;i<8;++i){u32 color=guest_call(ctx,(g_u8(ctx,self+SYMCHAT_ENABLED_BITS)&2)?PSO3_Table_GetPointer6:PSO3_Table_GetPointer7,i);guest_call(ctx,PSO3_Nj_SetColorARGB_8038D954,color);f32 n=cv41(ctx,sp+0x28,i^0x80000000u,I2D_MAGIC_803F37A8);
  f32 x=fmaf(C41(K_F32_12_B),n,(f32)(C41(K_F32_112)+g_f32(ctx,rect+DRAWP_X))),y=(f32)(C41(K_F32_50)+g_f32(ctx,rect+DRAWP_Y));write_f32(ctx,q,x);write_f32(ctx,q+SPQ_Y0,y);write_f32(ctx,q+SPQ_X1,(f32)(C41(K_F32_14)+x));write_f32(ctx,q+SPQ_Y1,(f32)(C41(K_F32_14)+y));draw41(ctx,rect,q,depth);
 }
 /* Outline sprite over the selected chip (grey when the palette is disabled). */
 guest_call(ctx,PSO3_Nj_SetColorARGB_8038D954,(g_u8(ctx,self+SYMCHAT_ENABLED_BITS)&2)?COLOR_WHITE_ARGB:COLOR_GREY_ARGB);f32 n=cv41(ctx,sp+0x28,(u32)g_s8(ctx,g_u32(ctx,self+SYMCHAT_COLOR_SEL_PTR))^0x80000000u,I2D_MAGIC_803F37A8);
 f32 x=fmaf(C41(K_F32_12_B),n,(f32)(C41(K_F32_112)+g_f32(ctx,rect+DRAWP_X))),y=(f32)(C41(K_F32_50)+g_f32(ctx,rect+DRAWP_Y));write_f32(ctx,q,x);write_f32(ctx,q+SPQ_Y0,y);write_f32(ctx,q+SPQ_X1,(f32)(C41(K_F32_14)+x));write_f32(ctx,q+SPQ_Y1,(f32)(C41(K_F32_14)+y));write_f32(ctx,q+SPQ_U0,C41(K_F32_0_871094_B));write_f32(ctx,q+SPQ_V0,C41(K_F32_0_152344));write_f32(ctx,q+SPQ_U1,C41(K_F32_0_925781));write_f32(ctx,q+SPQ_V1,C41(K_F32_0_207031));draw41(ctx,rect,q,depth);port_frame_leave(ctx,0xA0);
}

/* TCDeckEdit SelectChara submenu: scrolling character list. */
enum{
 SELCHARA_CHARA=0x20,         /* u32 current character id (-1 = none) */
 SELCHARA_PREV=0x24,        /* u32 previous character id (-1 = none) */
 SELCHARA_SCROLL_STEP=0x90, /* f32 distance the list must move per step */
 SELCHARA_SCROLL_POS=0x94,  /* f32 distance moved so far */
 SELCHARA_REPEAT=0x124,     /* u32 consecutive scroll repeats (fast scroll at 3+) */
 SELCHARA_FLAGS=0x138,
 SELCHARA_SCROLL_DIR=0x140, /* u32 scroll direction (3 up / 4 down in this code) */
 SELCHARA_LAST_DIR=0x144,
 SELCHARA_FLAG_REFRESH=1,   /* selection layers need refreshing */
 SELCHARA_FLAG_FAST=2       /* fast scrolling */
};
/** 80289264 PSO3_TCDeckEdit_SubMenu_SelectChara_HandleScrollInput (140 instructions). Begin character scrolling, accelerating repeated direction input. Returns whether scrolling began. */
void port_TCDeckEdit_SubMenu_SelectChara_HandleScrollInput(CPUState* ctx){
 u32 self=ctx->gpr[3];g_w32(ctx,self+SELCHARA_FLAGS,g_u32(ctx,self+SELCHARA_FLAGS)&~1u);
 if(!guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_IsState,self,3)||!guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_IsScrollDir,self,0)){ctx->gpr[3]=0;return;}
 /* Poll up/down with key repeat; no input ends the fast-scroll run. */
 u32 slot=guest_call(ctx,PSO3_ReturnZero_80279a1c),pad=G_PAD_MAIN+slot*0x50;int up=0,down=0;
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))up=guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,pad,0x10,6,1)!=0;
 if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))down=guest_call(ctx,PSO3_Pad_IsPressedRepeatWithStick,pad,0x20,6,1)!=0;
 if(!up&&!down){g_w32(ctx,self+SELCHARA_REPEAT,0);g_w32(ctx,self+SELCHARA_LAST_DIR,0);g_w32(ctx,self+SELCHARA_FLAGS,g_u32(ctx,self+SELCHARA_FLAGS)&~2u);ctx->gpr[3]=0;return;}
 /* Start a scroll step: play the cursor sound, track repeat count (3+ = fast) and shift current to previous. */
 guest_call(ctx,PSO3_SE_Play_80130608,0x5145C,0,0,0);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetScrollDir,self,up?4:3);
 g_w32(ctx,self+SELCHARA_REPEAT,g_u32(ctx,self+SELCHARA_LAST_DIR)!=g_u32(ctx,self+SELCHARA_SCROLL_DIR)?1:g_u32(ctx,self+SELCHARA_REPEAT)+1);
 u32 flags=g_u32(ctx,self+SELCHARA_FLAGS);g_w32(ctx,self+SELCHARA_FLAGS,g_s32(ctx,self+SELCHARA_REPEAT)>=3?flags|2:flags&~2u);g_w32(ctx,self+SELCHARA_LAST_DIR,g_u32(ctx,self+SELCHARA_SCROLL_DIR));g_w32(ctx,self+SELCHARA_PREV,g_u32(ctx,self+SELCHARA_CHARA));g_w32(ctx,self+SELCHARA_CHARA,guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_GetCharaAtScrollDir,self,g_u32(ctx,self+SELCHARA_SCROLL_DIR)));
 g_w32(ctx,self+SELCHARA_FLAGS,(g_u32(ctx,self+SELCHARA_FLAGS)|1)&~8u);write_f32(ctx,self+SELCHARA_GLOW_SCALE,C41(0x3BD4));u32 sp=port_frame_enter(ctx,0x30);for(u32 i=0;i<4;++i)g_w32(ctx,sp+8+i*4,g_u32(ctx,G_SELCHARA_SCROLL_VEC_INIT+i*4));guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,g_u32(ctx,self+SELCHARA_LAYER_GLOW)+AE_ELEM,sp+8);port_frame_leave(ctx,0x30);ctx->gpr[3]=1;
}

/* GetComCard window (guild-card receive popup) fields and states. */
enum{
 GETCOMCARD_TEXT=0x1C,      /* message window shown while the card arrives */
 GETCOMCARD_PROMPT=0x20,    /* yes/no prompt window (0 until created) */
 GETCOMCARD_STATE=0x24,
 GETCOMCARD_TIMER=0x28,     /* countdown (ticks) of the timeout state; 0 = unused */
 GETCOMCARD_ST_SHOW_TEXT=0, /* message printing */
 GETCOMCARD_ST_SHOW_TEXT_DONE=1,
 GETCOMCARD_ST_OPEN_PROMPT=2,
 GETCOMCARD_ST_WAIT_ANSWER=3,
 GETCOMCARD_ST_SAVING=4,    /* memory card write in progress */
 GETCOMCARD_ST_TIMEOUT=5,
 GETCOMCARD_ST_DISMISSED=6
};
/* Remove the lobby room entry, delete the popup and mark it dismissed. */
static void dismiss41(CPUState* ctx,u32 self){guest_call(ctx,PSO3_LobbyRoom_RemoveAndClear);guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,self);g_w32(ctx,self+GETCOMCARD_STATE,GETCOMCARD_ST_DISMISSED);}
/** 8015C8D8 PSO3_TWindowGetComCard_Update (145 instructions). Drive guild-card receipt, confirmation, memory-card completion and dismissal. */
void port_TWindowGetComCard_Update(CPUState* ctx){
 u32 self=ctx->gpr[3],sender=guest_call(ctx,PSO3_Chat_ResolveSenderId,g_u32(ctx,G_GAME_HUD_SEAT));s32 state=g_s32(ctx,self+GETCOMCARD_STATE);
 /* Popup state machine: print text, ask yes/no, save to the memory card, or time out. */
 switch(state){
 case GETCOMCARD_ST_SHOW_TEXT:case GETCOMCARD_ST_SHOW_TEXT_DONE:
  if(guest_call(ctx,PSO3_TWindowText_AllEntriesFinished,g_u32(ctx,self+GETCOMCARD_TEXT)))g_w32(ctx,self+GETCOMCARD_STATE,GETCOMCARD_ST_OPEN_PROMPT);
  if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,4)){guest_call(ctx,PSO3_TWindow_ResetLines,g_u32(ctx,self+GETCOMCARD_TEXT));g_w32(ctx,self+GETCOMCARD_STATE,GETCOMCARD_ST_OPEN_PROMPT);}break;
 case GETCOMCARD_ST_OPEN_PROMPT:
  if(g_u32(ctx,self+GETCOMCARD_TIMER)){g_w32(ctx,self+GETCOMCARD_STATE,GETCOMCARD_ST_TIMEOUT);break;}
  /* Create the yes/no prompt once, then reset its confirm flag. */
  if(!g_u32(ctx,self+GETCOMCARD_PROMPT)){g_w32(ctx,self+GETCOMCARD_PROMPT,guest_call(ctx,PSO3_TWindowMenu_CreateYesNo_Thunk,G_GETCOMCARD_YESNO_DESC));guest_call(ctx,PSO3_TWindowBase_SetFlag10,g_u32(ctx,self+GETCOMCARD_PROMPT));}
  guest_call(ctx,PSO3_TCameraEditor_ClearConfirmFlagAndRefresh,g_u32(ctx,self+GETCOMCARD_PROMPT));g_w32(ctx,self+GETCOMCARD_STATE,GETCOMCARD_ST_WAIT_ANSWER);
  /* The newly opened prompt is also examined this tick. */
  /* fall through */
 case GETCOMCARD_ST_WAIT_ANSWER:
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag4,g_u32(ctx,self+GETCOMCARD_PROMPT))){dismiss41(ctx,self);break;}
  if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,g_u32(ctx,self+GETCOMCARD_PROMPT))){u32 answer=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+GETCOMCARD_PROMPT));if(!answer)g_w32(ctx,self+GETCOMCARD_STATE,GETCOMCARD_ST_SAVING);if(answer==1)dismiss41(ctx,self);}break;
 case GETCOMCARD_ST_SAVING:
  /* Save finished: add the guild-card owner to the lobby and close. Otherwise B (pad bit 2) cancels back to the prompt. */
  if(!guest_call(ctx,PSO3_MemCard_GetOpState)){u32 card=guest_call(ctx,PSO3_Global_GetAddr466f70);guest_call(ctx,PSO3_Lobby_AddPlayerFromGuildCard,card);dismiss41(ctx,self);break;}
  if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE+sender*0x50,2)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,2)){guest_call(ctx,PSO3_SE_Play_80130608,0x51428,0,0,0);g_w32(ctx,self+GETCOMCARD_STATE,GETCOMCARD_ST_OPEN_PROMPT);}break;
 case GETCOMCARD_ST_TIMEOUT:{s32 left=g_s32(ctx,self+GETCOMCARD_TIMER);g_w32(ctx,self+GETCOMCARD_TIMER,(u32)left-1);if(left<=0||guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,4))dismiss41(ctx,self);break;}
 default:break;
 }
}

/* TCDeckEdit_SubMenu_SelectCard fields (named in readability round 3). */
enum {
    SELCARD_SORT_STATE = 0xCC4,   /* sort settings record handed to the sort window */
};

/** 80284384 PSO3_TCDeckEdit_EnterSelectCard (146 instructions). Load the card-selection package and create its scrollbar, cursor, sort menu and card viewer. */
void port_TCDeckEdit_EnterSelectCard(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x60);
 /* Load the Ae animation package once. */
 if(!g_u32(ctx,self+DECKEDIT_PACKAGE)){g_w32(ctx,self+DECKEDIT_PACKAGE,guest_call(ctx,PSO3_AePackage_CreateForLang,self,G_STR_DECK_EDIT_SUB_SELECT_CARD,0,5));guest_call(ctx,PSO3_AePackage_Create,self);}
 if(!guest_call(ctx,PSO3_AuctionUi_EnsureLayersIfField28,self)){port_frame_leave(ctx,0x60);return;}
 /* Build the info panel and card list, then the three layers the scrollbar is made from. */
 guest_call(ctx,PSO3_DeckInfoPanel_BuildContents,self);guest_call(ctx,PSO3_LiveCardList_BuildFromRecords_Thunk,self);
 u32 track=guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+DECKEDIT_PACKAGE),0xA,1),thumb=guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+DECKEDIT_PACKAGE),0xE,1),arrows=guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+DECKEDIT_PACKAGE),0xC,1);
 /* Scrollbar: track bounds come from layer 0xA; one page = 4 cards. */
 if(track&&thumb&&arrows){guest_call(ctx,PSO3_TAeLayer_DrawTransformed_8024ED4C,track+AE_ELEM,0xA,sp+0x18);for(u32 i=0;i<2;++i){g_w32(ctx,sp+0x10+i*4,g_u32(ctx,G_SELCARD_SCROLL_PAIR_A+i*4));g_w32(ctx,sp+8+i*4,g_u32(ctx,G_SELCARD_SCROLL_PAIR_B+i*4));}
  g_w32(ctx,sp+0x10,g_u32(ctx,sp+0x18));g_w32(ctx,sp+0x14,g_u32(ctx,sp+0x1C));g_w32(ctx,sp+8,g_u32(ctx,sp+0x3C));g_w32(ctx,sp+0xC,g_u32(ctx,sp+0x40));s32 count=g_s32(ctx,self+DECKEDIT_CARD_COUNT);u32 pages=count>0?(u32)((count-1)/4+1):0;
  u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x60);if(obj)obj=guest_call(ctx,PSO3_TAeScrollBar_Ctor,obj,arrows,thumb,sp+0x10,sp+8,pages,2);g_w32(ctx,self+DECKEDIT_SCROLLBAR,obj);
 }
 /* The track layer is only needed for its bounds; then create the cursor, sort menu and card viewer. */
 if(track)guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,track);u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x50);if(obj)obj=guest_call(ctx,PSO3_TDrawCursor_Ctor,obj,self);g_w32(ctx,self+DECKEDIT_CURSOR,obj);
 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xB8);if(obj)obj=guest_call(ctx,PSO3_TCCWindowSelCardSort_Ctor,obj,self,self+SELCARD_SORT_STATE);g_w32(ctx,self+DECKEDIT_SORT_MENU,obj);
 if(g_u32(ctx,self+DECKEDIT_SORT_MENU)){u32 card=guest_call(ctx,PSO3_TCDeckEdit_GetC20UnlessPlayerBusy,self);guest_call(ctx,PSO3_Object_SetA4,g_u32(ctx,self+DECKEDIT_SORT_MENU),card);}
 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xE0);if(obj)obj=guest_call(ctx,PSO3_TAeViewCardImage_Ctor,obj,self);g_w32(ctx,self+DECKEDIT_CARD_VIEWER,obj);if(g_u32(ctx,self+DECKEDIT_CARD_VIEWER))guest_call(ctx,PSO3_TAeLayer_CreateWithFlags,g_u32(ctx,self+DECKEDIT_CARD_VIEWER),g_u32(ctx,self+DECKEDIT_PACKAGE));guest_call(ctx,PSO3_TCDeckEdit_Set255C,self,9);guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,1);port_frame_leave(ctx,0x60);
}

/* TKeyBoardControl fields. */
enum{
 KBCTL_VTABLE=0x18,
 KBCTL_MODE_BITS=0x1C,   /* u16 input-mode flag bits (2, 10, 18, 32 per mode) */
 KBCTL_PLAYER=0x1E,      /* u16 owning player slot */
 KBCTL_BASE_KB=0x20,     /* TWindowKeyBoardBase (text input line) */
 KBCTL_HARD_KB=0x24,     /* TWindowKeyBoardHard; 0 in mode 5 */
 KBCTL_SOFT_KB=0x28      /* TWindowKeyBoardSoft */
};
/** 8008CA6C PSO3_TKeyBoardControl_Ctor (146 instructions). Create the text-entry owner plus hardware/software keyboards and apply its requested input mode. Returns self. */
void port_TKeyBoardControl_Ctor(CPUState* ctx){
 u32 self=ctx->gpr[3],parent=ctx->gpr[4],text=ctx->gpr[5],limit=ctx->gpr[6],mode=ctx->gpr[7],player=ctx->gpr[8];guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,parent,text,limit,mode,player);
 g_w32(ctx,self+KBCTL_VTABLE,VTABLE_TKeyBoardControl);g_w32(ctx,self,g_u32(ctx,G_CLASSNAME_TKEYBOARDCONTROL));g_w16(ctx,self+KBCTL_MODE_BITS,0);g_w16(ctx,self+KBCTL_PLAYER,player);g_w32(ctx,self+KBCTL_BASE_KB,0);g_w32(ctx,self+KBCTL_HARD_KB,0);g_w32(ctx,self+KBCTL_SOFT_KB,0);
 /* Base keyboard (text line) is always created. */
 u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xBC);if(obj)obj=guest_call(ctx,PSO3_TWindowKeyBoardBase_Ctor,obj,player);g_w32(ctx,self+KBCTL_BASE_KB,obj);guest_call(ctx,PSO3_TWindowChat_InitInputLine,g_u32(ctx,self+KBCTL_BASE_KB),text,limit);guest_call(ctx,PSO3_TKeyBoardControl_SetFlag66_8,g_u32(ctx,self+KBCTL_BASE_KB));
 /* Hardware keyboard exists in every mode except 5; the soft keyboard always. */
 mode&=0xFF;if(mode!=5){obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x78);if(obj)obj=guest_call(ctx,PSO3_TWindowKeyBoardHard_Ctor,obj,g_u32(ctx,self+KBCTL_BASE_KB),player);g_w32(ctx,self+KBCTL_HARD_KB,obj);guest_call(ctx,PSO3_Object_SetFlag100,g_u32(ctx,self+KBCTL_HARD_KB));}
 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x74);if(obj)obj=guest_call(ctx,PSO3_TWindowKeyBoardSoft_Ctor,obj,g_u32(ctx,self+KBCTL_BASE_KB),player);g_w32(ctx,self+KBCTL_SOFT_KB,obj);
 /* Apply the mode to all three keyboards via per-mode helper tables. */
 if(mode<=3||mode==5){u32 m=mode==5?0:mode;static const u16 bits[]={2,10,18,32};static const u32 base[]={PSO3_Object_SetB8_12,PSO3_Object_SetFlagB880,PSO3_Object_SetFlagB8100,PSO3_Object_SetB8_212},hard[]={PSO3_SoftKb_CloseSub74,PSO3_SoftKb_CloseSub74_ThunkA,PSO3_SoftKb_CloseSub74_ThunkB,PSO3_SoftKb_CloseSub74_ThunkC},soft[]={PSO3_SoftKb_CloseSub70,PSO3_SoftKb_CloseSub70_ThunkA,PSO3_SoftKb_CloseSub70_ThunkB,PSO3_SoftKb_CloseSub70_ThunkC};
  /* Modes1/2 set bit2 before their extra mode bit, as in the original. */
  g_w16(ctx,self+KBCTL_MODE_BITS,g_u16(ctx,self+KBCTL_MODE_BITS)|(m==3?32:2));if(m==1||m==2)g_w16(ctx,self+KBCTL_MODE_BITS,g_u16(ctx,self+KBCTL_MODE_BITS)|(bits[m]&~2u));
  obj=g_u32(ctx,self+KBCTL_BASE_KB);if(obj)guest_call(ctx,base[m],obj);obj=g_u32(ctx,self+KBCTL_HARD_KB);if(obj)guest_call(ctx,hard[m],obj);obj=g_u32(ctx,self+KBCTL_SOFT_KB);if(obj)guest_call(ctx,soft[m],obj);
 }ctx->gpr[3]=self;
}

/* TWindow text-log fields and entry (WEntry) fields used by AddLine. */
enum{
 TWIN_WIDTH=0x4C,        /* f32 */
 TWIN_HEIGHT=0x50,       /* f32 */
 TWIN_ORIGIN_Y=0x70,     /* f32 */
 TWIN_NEXT_Y=0x84,       /* f32 y where the next line goes */
 TWIN_MAX_SCROLL=0x88,   /* f32 scroll limit */
 TWIN_NEXT_ENTRY=0x8C,   /* circular index of the next entry */
 TWIN_ENTRY_COUNT=0x90,
 WENTRY_X=0xC,
 WENTRY_Y=0x10,
 WENTRY_WIDTH=0x14,
 WENTRY_HEIGHT=0x18,
 WENTRY_COLOR=0x28
};
/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_FLAGS = 0x30,   /* u32 window flags (0x80 = narrower wrap width) */
};

/* TWindowMessage fields (named in readability round 3). */
enum {
    TWIN_LINE_VALUE = 0x7C,   /* u32 value stored with each line's flags in the slot table */
};

/** 8016FF20 PSO3_TWindow_AddLineImpl (147 instructions). Append a wrapped line to the circular entry list, updating indentation and scroll limits. Returns success. */
void port_TWindow_AddLineImpl(CPUState* ctx){
 u32 self=ctx->gpr[3],text=ctx->gpr[4],flags=ctx->gpr[5],color=ctx->gpr[6];if(!text){ctx->gpr[3]=0;return;}
 u32 e=guest_call(ctx,PSO3_TWindowBase_GetEntry,self,g_u32(ctx,self+TWIN_NEXT_ENTRY)),slot=g_u32(ctx,self+MSG_SLOT_TABLE)+(g_u32(ctx,self+TWIN_NEXT_ENTRY)<<3);if(guest_call(ctx,PSO3_WEntry_GetText,e))guest_call(ctx,PSO3_TWindow_SetTextInEntry,self,e);
 /* Place the new entry at the cursor y (flag 0x80 resets it to the origin; 0x10 clamps it to the bottom). */
 if(flags&0x80)g_w32(ctx,self+TWIN_NEXT_Y,g_u32(ctx,self+TWIN_ORIGIN_Y));if(flags&0x10){f32 bottom=(f32)((f32)(g_f32(ctx,self+TWIN_ORIGIN_Y)+g_f32(ctx,self+TWIN_HEIGHT))-C41(0x5BC0));if(g_f32(ctx,self+TWIN_NEXT_Y)<bottom)write_f32(ctx,self+TWIN_NEXT_Y,bottom);}
 if(flags&8){if(g_u32(ctx,self+WINDOW_CUR_INDEX)==g_u32(ctx,self+TWIN_NEXT_ENTRY))flags&=~8u;else guest_call(ctx,PSO3_WEntry_SetFlag8,e);}
 g_w32(ctx,e+WENTRY_Y,g_u32(ctx,self+TWIN_NEXT_Y));g_w32(ctx,e+WENTRY_COLOR,color);guest_call(ctx,PSO3_WEntry_SetText,e,text,(flags&2)?0x20:0);
 if(flags&0x20)guest_call(ctx,PSO3_WEntry_SetFlag1,e);if(flags&0x40)guest_call(ctx,PSO3_WEntry_SetFlag40,e);if(flags&0x100)guest_call(ctx,PSO3_Object_Set2Bit80,e);if(flags&0x400)guest_call(ctx,PSO3_WEntry_SetFlag200,e);
 /* Wrap width = window width minus margins; then measure the text and set x (right-aligned with flag 0x200). */
 f32 width=(f32)(g_f32(ctx,self+TWIN_WIDTH)-C41(0x5BC4));if(g_u32(ctx,self+WINDOW_FLAGS)&0x80)width=(f32)(width-C41(0x5BBC));set_fpr(ctx,1,width);guest_call(ctx,PSO3_TWindowText_MeasureWrap,e);write_f32(ctx,e+WENTRY_X,(flags&0x200)?(f32)(width-g_f32(ctx,e+WENTRY_WIDTH)):C41(0x5BDC));
 /* Record flags in the circular list, advance the cursor y and keep the scroll limit up to date. */
 g_w32(ctx,slot,flags);g_w32(ctx,slot+4,g_u32(ctx,self+TWIN_LINE_VALUE));g_w32(ctx,self+TWIN_NEXT_ENTRY,g_u32(ctx,self+TWIN_NEXT_ENTRY)+1);if(g_s32(ctx,self+TWIN_NEXT_ENTRY)>=g_s32(ctx,self+TWIN_ENTRY_COUNT))g_w32(ctx,self+TWIN_NEXT_ENTRY,0);
 write_f32(ctx,self+TWIN_NEXT_Y,(f32)(g_f32(ctx,self+TWIN_NEXT_Y)+(f32)(C41(0x5BE0)+g_f32(ctx,e+WENTRY_HEIGHT))));
 if(flags&1)write_f32(ctx,self+TWIN_MAX_SCROLL,(f32)((f32)(g_f32(ctx,self+TWIN_NEXT_Y)-g_f32(ctx,e+WENTRY_HEIGHT))-C41(0x5BE0)));
 else{f32 bottom=(f32)((f32)(g_f32(ctx,self+TWIN_ORIGIN_Y)+g_f32(ctx,self+TWIN_HEIGHT))-C41(0x5BC0)),y=g_f32(ctx,self+TWIN_NEXT_Y);if(y>bottom){f32 scroll=(f32)(y-(f32)(g_f32(ctx,self+TWIN_HEIGHT)-C41(0x5BC0)));if(g_f32(ctx,self+TWIN_MAX_SCROLL)<scroll)write_f32(ctx,self+TWIN_MAX_SCROLL,scroll);}}
 ctx->gpr[3]=1;
}

static void outline41(CPUState* ctx,u32 rect,u32 sp,f32 x0,f32 y0,f32 x1,f32 y1,f32 depth){
 write_f32(ctx,sp+0x2C,x0);write_f32(ctx,sp+0x30,y0);write_f32(ctx,sp+0x34,x1);write_f32(ctx,sp+0x38,y0);write_f32(ctx,sp+0x3C,x1);write_f32(ctx,sp+0x40,y1);write_f32(ctx,sp+0x44,x0);write_f32(ctx,sp+0x48,y1);
 for(u32 i=0;i<4;++i)guest_call(ctx,PSO3_Vec2_ScaleAboutPivot,rect,sp+0x2C+i*8);g_w32(ctx,sp+0x4C,g_u32(ctx,sp+0x2C));g_w32(ctx,sp+0x50,g_u32(ctx,sp+0x30));set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Gfx_DrawLineStrip2D_800FBD6C,sp+8,5,0x14);
}
/** 80168E38 PSO3_TWindowKeyBoardSoft_DrawFrameLines (152 instructions). Draw closed line-strip outlines around the keyboard's two key regions. */
void port_TWindowKeyBoardSoft_DrawFrameLines(CPUState* ctx){
 u32 self=ctx->gpr[3],rect=ctx->gpr[4],sp=port_frame_enter(ctx,0x90),layout=g_u32(ctx,G_LANG_TEXT_ARCHIVE);f32 depth=(f32)(C41(K_F32_0_0598)+g_f32(ctx,rect+DRAWP_DEPTH));
 /* Line-strip descriptor on the stack: points, colors, first index, 5 points; every color is the window alpha plus the frame RGB. */
 g_w32(ctx,sp+8,sp+0x2C);g_w32(ctx,sp+0xC,sp+0x18);g_w32(ctx,sp+0x10,0);g_w32(ctx,sp+0x14,5);u32 color=(g_u32(ctx,rect+DRAWP_COLOR)&0xFF000000u)|KB_FRAME_RGB;for(u32 i=0;i<5;++i)g_w32(ctx,sp+0x18+i*4,color);
 f32 x=(f32)((f32)(C41(K_F32_1)+g_f32(ctx,rect))-C41(K_F32_1)),y=(f32)((f32)(C41(K_F32_26)+g_f32(ctx,rect+4))-C41(K_F32_1));
 /* Outline around the first (upper) key region. */
 outline41(ctx,rect,sp,x,y,(f32)(C41(K_F32_3)+(f32)(C41(K_F32_304)+x)),(f32)(C41(K_F32_3)+(f32)(C41(K_F32_133)+y)),depth);
 /* Outline around the second region, whose width comes from the layout height and the key grid size. */
 guest_call(ctx,PSO3_SoftKb_GetLayoutHeight,self);x=(f32)((f32)(g_f32(ctx,rect)+ctx->fpr[1])-C41(K_F32_1));y=(f32)((f32)(C41(K_F32_N1_C)+g_f32(ctx,rect+4))-C41(K_F32_1));
 u32 cells=g_u8(ctx,layout)*g_u8(ctx,layout+1);f32 a=cv41(ctx,sp+0x58,cells^0x80000000u,I2D_MAGIC_803F3278),b=cv41(ctx,sp+0x60,cells^0x80000000u,I2D_MAGIC_803F3278);
 /* Both edge conversions/stores are retained even though they hold equal values. */
 write_f32(ctx,sp+0x2C,x);write_f32(ctx,sp+0x30,y);write_f32(ctx,sp+0x34,(f32)(C41(K_F32_3)+(f32)(x+a)));write_f32(ctx,sp+0x38,y);write_f32(ctx,sp+0x3C,(f32)(C41(K_F32_3)+(f32)(x+b)));write_f32(ctx,sp+0x40,(f32)(C41(K_F32_2)+(f32)(C41(K_F32_20)+y)));write_f32(ctx,sp+0x44,x);g_w32(ctx,sp+0x48,g_u32(ctx,sp+0x40));
 for(u32 i=0;i<4;++i)guest_call(ctx,PSO3_Vec2_ScaleAboutPivot,rect,sp+0x2C+i*8);g_w32(ctx,sp+0x4C,g_u32(ctx,sp+0x2C));g_w32(ctx,sp+0x50,g_u32(ctx,sp+0x30));set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Gfx_DrawLineStrip2D_800FBD6C,sp+8,5,0x14);port_frame_leave(ctx,0x90);
}

/** 801C1AA8 PSO3_TWindowThunkA_Render (152 instructions). Render a three-row selection panel, highlighting its row and tinting locked rows. */
void port_TWindowThunkA_Render(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x130),rect=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);if(g_s32(ctx,rect+DRAWP_TIME)<0){port_frame_leave(ctx,0x130);return;}
 /* Panel background: corner quads, then three row strips; the current row (unless disabled) gets the highlighted texture pairs. */
 guest_call(ctx,PSO3_Ui_BuildCornerQuads,self,rect);set_fpr(ctx,1,g_f32(ctx,self+SELPANEL_SCALE));set_fpr(ctx,2,C41(K_F32_0_B));guest_call(ctx,PSO3_Math_DivFmaf);u32 rows=sp+0x28;guest_call(ctx,PSO3_Table_Init8x6,rows,0xFFFFFFFFu);guest_call(ctx,PSO3_Ui_FillEightPairs,rows,0);guest_call(ctx,PSO3_Ui_BuildUvBands,rect,rows);guest_call(ctx,PSO3_Ui_BuildRows30,rect,rows,0);
 u32 tex=guest_call(ctx,PSO3_Object_GetNested0,g_u32(ctx,G_GAME_WINICON_TEXLIST));s32 selected=g_u32(ctx,self+SELPANEL_DISABLED)?-1:g_s32(ctx,self+SELPANEL_CURRENT);
 for(u32 i=0;i<3;++i){guest_call(ctx,PSO3_Ui_BuildRows30,rect,rows,i);if((s32)i==selected)guest_call(ctx,PSO3_Ui_FillEightPairs,rows,1);guest_call(ctx,PSO3_Nj_DrawWithSetup,rows,8,tex,1);if((s32)i==selected)guest_call(ctx,PSO3_Ui_FillEightPairs,rows,0);}
 /* Row labels: one sprite per row, stepping down and along the texture; locked rows are grey, the current row black. */
 set_fpr(ctx,1,g_f32(ctx,self+SELPANEL_SCALE));set_fpr(ctx,2,C41(K_F32_0_2));guest_call(ctx,PSO3_Math_DivFmaf);f64 depth=ctx->fpr[1];guest_call(ctx,PSO3_Ui_BuildRows30,rect,rows,0);
 f32 scale=g_f32(ctx,rect+DRAWP_SCALE_Y),step=(f32)(C41(K_F32_20_B)*scale),uvstep=(f32)(C41(K_F32_18)*C41(K_F32_0_015625));u32 q=sp+8;
 g_w32(ctx,q,g_u32(ctx,rows));g_w32(ctx,q+SPQ_X1,g_u32(ctx,sp+0xD0));write_f32(ctx,q+SPQ_Y0,(f32)(g_f32(ctx,rows+4)+scale));write_f32(ctx,q+SPQ_Y1,(f32)(g_f32(ctx,sp+0xD4)-scale));write_f32(ctx,q+SPQ_U0,C41(K_F32_0_B));write_f32(ctx,q+SPQ_U1,C41(K_F32_1_B));write_f32(ctx,q+SPQ_V0,C41(K_F32_0_B));write_f32(ctx,q+SPQ_V1,uvstep);
 guest_call(ctx,PSO3_Nj_SetTexList_Thunk2);guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,3,COLOR_WHITE_ARGB);
 for(u32 i=0;i<3;++i){u32 color=(i==g_u32(ctx,self+SELPANEL_CURRENT)&&!g_u32(ctx,self+SELPANEL_DISABLED))?0xFF000000u:g_s32(ctx,self+SELPANEL_THRESHOLD)<=(s32)i?COLOR_WHITE_ARGB:COLOR_GREY_ARGB;guest_call(ctx,PSO3_Nj_SetColorARGB_8038D954,color);set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,q);f32 v=g_f32(ctx,q+SPQ_V1);write_f32(ctx,q+SPQ_V0,v);write_f32(ctx,q+SPQ_V1,(f32)(v+uvstep));write_f32(ctx,q+SPQ_Y0,(f32)(g_f32(ctx,q+SPQ_Y0)+step));write_f32(ctx,q+SPQ_Y1,(f32)(g_f32(ctx,q+SPQ_Y1)+step));}
 guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0x130);
}

static void reset_slots41(CPUState* ctx){if(!g_s8(ctx,G_BATTLE_SPECIAL_MODE)&&!guest_call(ctx,PSO3_Battle_IsFlag4404Set)&&!guest_call(ctx,PSO3_Global_TestBits,4)){guest_call(ctx,PSO3_TCCMenuSeqBase_SetGlobalMenuFlags,1);guest_call(ctx,PSO3_Battle_ZeroAndMoveB);}}
/** 802AA584 PSO3_TCCMenuSeqBase_UpdatePlayerSlotStates (154 instructions). Track lobby joins/leaves and enable or disable each player-selection entry. */
void port_TCCMenuSeqBase_UpdatePlayerSlotStates(CPUState* ctx){
 /* Which of the four players are present: default table, overridden by players not in battle. */
 u32 sp=port_frame_enter(ctx,0x30);for(u32 i=0;i<4;++i)g_w32(ctx,sp+STK_PRESENT+i*4,g_u32(ctx,G_CC_MENU_SEQ_PLAYER_PRESENT_DEFAULTS+i*4));for(u32 i=0;i<4;++i)if(guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,i))g_w32(ctx,sp+STK_PRESENT+i*4,1);
 /* Track joins and leaves: a player who left gets PSLOT_LEFT, a new one PSLOT_ACTIVE; the selection window is rebuilt. */
 for(u32 i=0;i<4;++i){u32 present=g_u32(ctx,sp+STK_PRESENT+i*4);if(!present){if(guest_call(ctx,PSO3_RuleFlags_Test,i,PSLOT_ACTIVE)){guest_call(ctx,PSO3_TCCMenuSeqBase_ClearPlayerSlotFlags,i,PSLOT_ACTIVE);guest_call(ctx,PSO3_TCCMenuSeqBase_SetPlayerSlotFlags,i,PSLOT_LEFT);if(g_u32(ctx,PLAYER_SELECT_WINDOW))guest_call(ctx,PSO3_PlayerSelectWindow_Build,0);reset_slots41(ctx);}}
  else if(!guest_call(ctx,PSO3_RuleFlags_Test,i,PSLOT_ACTIVE)){reset_slots41(ctx);g_w32(ctx,G_NEWZEROED_WORDS_B+i*4,0);guest_call(ctx,PSO3_TCCMenuSeqBase_SetPlayerSlotFlags,i,PSLOT_ACTIVE);if(g_u32(ctx,PLAYER_SELECT_WINDOW))guest_call(ctx,PSO3_PlayerSelectWindow_Build,0);}
 }
 /* Apply pending enable/disable requests to the player-selection entries. */
 for(u32 i=0;i<4;++i){if(!g_u32(ctx,PLAYER_SELECT_WINDOW)||!guest_call(ctx,PSO3_RuleFlags_Test,i,PSLOT_ACTIVE))continue;
  if(guest_call(ctx,PSO3_RuleFlags_Test,i,PSLOT_ENABLE_PENDING)){guest_call(ctx,PSO3_TWindowBase_SetEntriesEnabledById,g_u32(ctx,PLAYER_SELECT_WINDOW),1,i);guest_call(ctx,PSO3_TCCMenuSeqBase_SetPlayerSlotFlags,i,PSLOT_ENABLED);guest_call(ctx,PSO3_TCCMenuSeqBase_ClearPlayerSlotFlags,i,PSLOT_ENABLE_PENDING);}
  else if(guest_call(ctx,PSO3_RuleFlags_Test,i,PSLOT_DISABLE_PENDING)&&guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,i)){guest_call(ctx,PSO3_TWindowBase_SetEntriesEnabledById,g_u32(ctx,PLAYER_SELECT_WINDOW),0,i);guest_call(ctx,PSO3_TCCMenuSeqBase_ClearPlayerSlotFlags,i,PSLOT_DISABLE_PENDING);guest_call(ctx,PSO3_TCCMenuSeqBase_ClearPlayerSlotFlags,i,PSLOT_ENABLE_PENDING);guest_call(ctx,PSO3_TCCMenuSeqBase_ClearPlayerSlotFlags,i,PSLOT_ENABLED);}
 }port_frame_leave(ctx,0x30);
}

/* WordSelect fields (named in readability round 3). */
enum {
    WORDSEL_SENTENCE_A = 0xC4,   /* sentence stack object, cleared via Object_Clear14 for some categories */
};

/** 801C4B38 PSO3_WordSelect_EnterCategoryPage (154 instructions). Build the category's word/preview windows and position the next sentence field. */
void port_WordSelect_EnterCategoryPage(CPUState* ctx){
 /* Player-name categories need their name list built first. */
 u32 self=ctx->gpr[3],category=g_u32(ctx,self+WSEL_CATEGORY);if(category==0x14||category==0xC)guest_call(ctx,PSO3_TWindowDD_BuildPlayerNameList,self);g_w32(ctx,self+0xB8,0);category=g_u32(ctx,self+WSEL_CATEGORY);if(category==1||category==2||category==8||category==0xF||category==0x11)guest_call(ctx,PSO3_Object_Clear14,self+WORDSEL_SENTENCE_A);
 /* Records of the previous and the new category, and the active window. */
 u32 old=guest_call(ctx,PSO3_Table_GetRecord8C,self,g_u32(ctx,self+WSEL_PREV_CATEGORY)),next=guest_call(ctx,PSO3_Table_GetRecord8C,self,g_u32(ctx,self+WSEL_CATEGORY)),win=g_u32(ctx,self+WSEL_WINDOWS+(g_u32(ctx,self+WSEL_WINDOW_SLOT)<<2));
 /* Reposition the active window and add the string field the old category asked for (record flag 4). */
 if(win){write_f32(ctx,win+0x34,C41(K_F32_N260));write_f32(ctx,win+0x3C,C41(K_F32_240));g_w32(ctx,win+0x54,g_u32(ctx,GUEST_R2-0x4DB0));if(g_u32(ctx,old)&4){u32 index=g_u32(ctx,self+WSEL_FIELD_COUNT);g_w32(ctx,self+WSEL_FIELD_COUNT,index+1);guest_call(ctx,PSO3_WordSelect_CreateStringField,self,index);}}
 /* Word window for the new category; its position and the sentence window depend on record flag 1. */
 win=guest_call(ctx,PSO3_WordSelect_CreateWordWindow,self,1,g_u32(ctx,self+WSEL_WORD_INDEX));if(win){set_fpr(ctx,1,C41(K_F32_50_B));guest_call(ctx,PSO3_Object_Set34And54,win);u32 flags=g_u32(ctx,next);write_f32(ctx,win+0x3C,C41((flags&1)?0x4D84:0x4D8C));u32 parent=g_u32(ctx,self+WSEL_SENTENCE_WIN);if(parent){write_f32(ctx,parent+0x34,C41((flags&1)?0x4CF4:0x4D04));g_w32(ctx,g_u32(ctx,self+WSEL_SENTENCE_WIN)+0x54,g_u32(ctx,GUEST_R2-0x4DB0));}if(g_u32(ctx,next)&2)guest_call(ctx,PSO3_TWindowDD_UpdatePreview_Thunk,self,win);}
 /* Preview window (record flag 8 = none); otherwise just copy the vector. */
 u32 flags=g_u32(ctx,next);if(!(flags&8)){g_w32(ctx,self+WSEL_PREVIEW_INDEX,guest_call(ctx,PSO3_TextTable_FormatByLanguage,self,g_u32(ctx,self+WSEL_CATEGORY),g_u32(ctx,self+WSEL_WORD_INDEX),0));u32 preview=guest_call(ctx,PSO3_WordSelect_CreateWordWindow,self,2,g_u32(ctx,self+WSEL_PREVIEW_INDEX));if(preview){set_fpr(ctx,1,C41((flags&1)?0x4CF0:0x4D80));guest_call(ctx,PSO3_Object_Set34And54,preview);}if(flags&1)guest_call(ctx,PSO3_Object_SetSubFloat,self);else guest_call(ctx,PSO3_TWindowDD_WS_String_ResetPosAndSet54_Thunk,self,1);}
 else guest_call(ctx,PSO3_Vec2_CopyViaThunk12,self,1);
 /* Optional text from the table (-1 = none); finally mark the page ready. */
 s32 text=g_s16(ctx,next+4);if(text==-1)guest_call(ctx,PSO3_Vec2_CopyViaThunk12,self,2);else{guest_call(ctx,PSO3_TWindowDD_WS_String_SetTextFromTable,self,(u32)text);guest_call(ctx,PSO3_TWindowDD_WS_String_ResetPosAndSet54_Thunk,self,2);}g_w32(ctx,self+WSEL_PAGE_READY,1);
}

static f64 ld41(CPUState* ctx,u32 a){union{u64 u;f64 d;}x={((u64)g_u32(ctx,a)<<32)|g_u32(ctx,a+4)};return x.d;}
/* TCDeckEdit_SubMenu_SelectChara fields (named in readability round 3). */
enum {
    SELCHARA_FRAME_LAYER = 0xC0,   /* ptr: frame layer */
};

/** 802887AC PSO3_TCDeckEdit_SubMenu_SelectChara_UpdateScrollAnim (155 instructions). Animate the moving character list and rebuild ten visible rows on completion. */
void port_TCDeckEdit_SubMenu_SelectChara_UpdateScrollAnim(CPUState* ctx){
 u32 self=ctx->gpr[3];s32 dir=g_s32(ctx,self+SELCHARA_SCROLL_DIR);if(dir==3||dir==4){f32 sign=(f32)ld41(ctx,dir==3?G_SELCHARA_SCROLL_SIGN_NEG:G_SELCHARA_SCROLL_SIGN_POS);write_f32(ctx,self+SELCHARA_SCROLL_POS,fmaf(C41(0x3BCC),g_f32(ctx,self+SELCHARA_SCROLL_STEP),g_f32(ctx,self+SELCHARA_SCROLL_POS)));f32 y=(f32)(sign*g_f32(ctx,self+SELCHARA_SCROLL_POS));
  set_fpr(ctx,1,C41(0x3BD4));set_fpr(ctx,2,y);guest_call(ctx,PSO3_CardObj_SetXY18_8024F2E0,g_u32(ctx,self+SELCHARA_LAYER_LIST)+AE_ELEM);set_fpr(ctx,1,C41(0x3BD4));set_fpr(ctx,2,y);guest_call(ctx,PSO3_CardObj_SetXY18_8024F2E0,g_u32(ctx,self+SELCHARA_FRAME_LAYER)+AE_ELEM);
  if((f32)(g_f32(ctx,self+SELCHARA_SCROLL_STEP)-g_f32(ctx,self+SELCHARA_SCROLL_POS))>C41(0x3BD8))return;
  u32 up=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_IsScrollDir,self,3);g_w32(ctx,self+SELCHARA_LIST_INDEX,g_u32(ctx,self+SELCHARA_LIST_INDEX)+(up?1:0xFFFFFFFFu));g_w32(ctx,self+SELCHARA_LIST_INDEX,guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_WrapListIndex,self,g_u32(ctx,self+SELCHARA_LIST_INDEX)));write_f32(ctx,self+SELCHARA_SCROLL_POS,C41(0x3BD4));guest_call(ctx,PSO3_CardObj_ApplyDisplayAndAe,g_u32(ctx,self+SELCHARA_LAYER_LIST)+AE_ELEM);guest_call(ctx,PSO3_CardObj_ApplyDisplayAndAe,g_u32(ctx,self+SELCHARA_FRAME_LAYER)+AE_ELEM);guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetScrollDir,self,7);
 }else if(dir!=7)return;
 for(u32 i=0;i<10;++i){u32 visible=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_GetVisibleIndex,self,i),index=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_WrapListIndex,self,visible),flags=g_u32(ctx,sc_state_addr(ctx,self,index)),kind=g_u32(ctx,sc_row_addr(ctx,self,index));
  u32 text=(flags&1)?sc_list_sprite(ctx,kind):9,strip=(flags&1)?sc_list_strip(ctx,kind):0; /* strip: a modpack's new Story Character with its own strip (runtime/story_char.h) */
  if(strip)guest_call(ctx,PSO3_LayoutElem_SetPackedDrawCallback,g_u32(ctx,self+SELCHARA_LAYER_LIST)+AE_ELEM,g_u32(ctx,G_SELCHARA_LIST_ELEM_IDS+i*4),3,strip,0);else guest_call(ctx,PSO3_LayoutElem_SetTextByIndex_8024EFF0,g_u32(ctx,self+SELCHARA_LAYER_LIST)+AE_ELEM,g_u32(ctx,G_SELCHARA_LIST_ELEM_IDS+i*4),text);
  flags=g_u32(ctx,sc_state_addr(ctx,self,index));if(flags&8)guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,g_u32(ctx,self+SELCHARA_FRAME_LAYER)+AE_ELEM,g_u32(ctx,G_SELCHARA_FRAME_ELEM_KINDS+i*4),0xDC);else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,self+SELCHARA_FRAME_LAYER)+AE_ELEM,g_u32(ctx,G_SELCHARA_FRAME_ELEM_KINDS+i*4));
  flags=g_u32(ctx,sc_state_addr(ctx,self,index));if(flags&2)guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,g_u32(ctx,self+SELCHARA_LAYER_LIST)+AE_ELEM,g_u32(ctx,G_SELCHARA_LIST_ELEM_KINDS+i*4),0x20);else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,self+SELCHARA_LAYER_LIST)+AE_ELEM,g_u32(ctx,G_SELCHARA_LIST_ELEM_KINDS+i*4));
 }guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetScrollDir,self,0);
}

static void delete41(CPUState* ctx,u32 slot){u32 obj=g_u32(ctx,slot);if(obj){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,obj);g_w32(ctx,slot,0);}}
static u32 char_record41(CPUState* ctx,u32 index){return guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,sc_list_card(ctx,index));}
/** 80288B68 PSO3_TCDeckEdit_SubMenu_SelectChara_StateRefreshSelection (156 instructions). Refresh selected card type/attribute layers; invalidate bad selections and advance state. */
void port_TCDeckEdit_SubMenu_SelectChara_StateRefreshSelection(CPUState* ctx){
 /* Only runs when a refresh was requested. */
 u32 self=ctx->gpr[3];if(!(g_u32(ctx,self+SELCHARA_FLAGS)&SELCHARA_FLAG_REFRESH))return;
 if(g_u32(ctx,self+SELCHARA_CHARA)!=0xFFFFFFFFu){u32 card=char_record41(ctx,g_u32(ctx,self+SELCHARA_CHARA));if(!card){guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,6);return;}
  if(!(g_u32(ctx,self+SELCHARA_FLAGS)&2)){delete41(ctx,self+CHARA_TYPE_LAYER);u32 type=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_MapTypeToIndex,self,(u32)g_s16(ctx,card+CARDDEF_CLASS));g_w32(ctx,self+CHARA_TYPE_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+CHARA_AE_PACKAGE),g_u32(ctx,G_SELCHARA_TYPE_LAYER_IDS_BIG+(type<<2)),0x10));}
  u32 old=0;if(g_u32(ctx,self+SELCHARA_PREV)!=0xFFFFFFFFu){old=char_record41(ctx,g_u32(ctx,self+SELCHARA_PREV));if(!old){guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,6);return;}}
  u32 attr=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_MapAttrToIndex,self,(u32)g_s8(ctx,card+CR_KIND)),table=0,mode=0;
  if(g_u32(ctx,self+SELCHARA_PREV)==0xFFFFFFFFu){table=G_SELCHARA_ATTR_LAYER_IDS;mode=1;}else if(g_s8(ctx,card+CR_KIND)!=g_s8(ctx,old+CR_KIND)){table=G_SELCHARA_ATTR_LAYER_IDS_CHANGE;mode=0x10;}
  if(table){delete41(ctx,self+SELCHARA_LAYER_ATTR);g_w32(ctx,self+SELCHARA_LAYER_ATTR,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,self+CHARA_AE_PACKAGE),g_u32(ctx,table+(attr<<2)),mode));u32 obj=g_u32(ctx,self+SELCHARA_LAYER_ATTR);if(obj){guest_call(ctx,PSO3_CardObjFlags_Set80,obj+AE_ELEM);obj=g_u32(ctx,self+SELCHARA_LAYER_ATTR);guest_call(ctx,PSO3_LayoutElem_SetKind4,g_u32(ctx,self+SELCHARA_LAYER_INFO)+AE_ELEM,0x1A,obj?obj+AE_ELEM:0,0);}}
 }else{delete41(ctx,self+CHARA_TYPE_LAYER);delete41(ctx,self+SELCHARA_LAYER_ATTR);guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,self+SELCHARA_LAYER_INFO)+AE_ELEM,0x1A);}
 guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,self,4);g_w32(ctx,self+SELCHARA_FLAGS,g_u32(ctx,self+SELCHARA_FLAGS)&~1u);
}

/** 8027C944 PSO3_TCDeckEdit_MainMenu_UpdateHelpLine (157 instructions). Choose context help and update the selected-deck panel and action hints. */
void port_TCDeckEdit_MainMenu_UpdateHelpLine(CPUState* ctx){
 /* Only while the menu is active and not on screen 5. */
 u32 self=ctx->gpr[3];if(!g_u32(ctx,self+DECKEDIT_ROOT_LAYER)||guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,5)||!g_u32(ctx,self+DECKEDIT_HINT_LAYOUT))return;
 guest_call(ctx,PSO3_TCDeckEdit_MainMenu_AnimateLayout,self);guest_call(ctx,PSO3_TCDeckEdit_ReplaceAeLayer,self);u32 card=guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk2,self,g_u32(ctx,self+DECKEDIT_SELECTED)),id;
 /* Pick the help text id and color: card-specific messages first, then by menu screen. */
 if(card&&guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_Deck_TestFlag348,card,1)){g_w32(ctx,self+DECKEDIT_HELP_COLOR,COLOR_RED_ARGB);id=guest_call(ctx,PSO3_Object_Get20C,card)?0x4D:0x4C;}
 else if(g_u32(ctx,self+DECKEDIT_SAVED_MODE)==4&&card&&guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectKind_Deck_TestFlag348,card,2)){g_w32(ctx,self+DECKEDIT_HELP_COLOR,COLOR_RED_ARGB);id=0x4E;}
 else if(guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsScreen,self,2)){u32 state=g_u32(ctx,self+DECKEDIT_PROTECTED);g_w32(ctx,self+DECKEDIT_HELP_COLOR,state==0?COLOR_DARK_GREY_ARGB:COLOR_RED_ARGB);u32 table=state==0?G_DECKEDIT_HELP_TEXT_IDS_NEXT_MODE_UNPROTECTED:state==1?G_DECKEDIT_HELP_TEXT_IDS_NEXT_MODE_STATE1:G_DECKEDIT_HELP_TEXT_IDS_NEXT_MODE_STATE2;id=g_u32(ctx,table+(g_u32(ctx,self+DECKEDIT_NEXT_MODE)<<2));}
 else{g_w32(ctx,self+DECKEDIT_HELP_COLOR,COLOR_DARK_GREY_ARGB);id=g_u32(ctx,G_DECKEDIT_HELP_TEXT_IDS_BY_MODE+(g_u32(ctx,self+DECKEDIT_MODE)<<2));}
 /* Show the text and refresh the info panel for the selected card (hide it with no card). */
 g_w32(ctx,self+DECKEDIT_HELP_TEXT,guest_call(ctx,PSO3_Text27_GetOrDefault,id));u32 panel=g_u32(ctx,self+DECKEDIT_INFO_PANEL);
 if(card){if(panel){guest_call(ctx,PSO3_Object_Clear130Bit0,panel);guest_call(ctx,PSO3_DeckInfoPanel_Refresh,g_u32(ctx,self+DECKEDIT_INFO_PANEL),card,1);}}else if(panel)guest_call(ctx,PSO3_Object_Set130Bit1,panel);
 /* Action hint icons 0x41 and 0x3F are shown only while their action is available. */
 if(guest_call(ctx,PSO3_Object_Check27cAtLeast3,self))guest_call(ctx,PSO3_LayoutElem_SetTextByIndex_8024EFF0,g_u32(ctx,self+DECKEDIT_HINT_LAYOUT)+AE_ELEM,0x41,0x36);else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,self+DECKEDIT_HINT_LAYOUT)+AE_ELEM,0x41);
 if(guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk,self))guest_call(ctx,PSO3_LayoutElem_SetTextByIndex_8024EFF0,g_u32(ctx,self+DECKEDIT_HINT_LAYOUT)+AE_ELEM,0x3F,0x37);else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,self+DECKEDIT_HINT_LAYOUT)+AE_ELEM,0x3F);
}

/** 80169EDC PSO3_TWindowMainMenu_SetHoverEntry (158 instructions). Replace status/help previews when the hovered main-menu item changes. */
void port_TWindowMainMenu_SetHoverEntry(CPUState* ctx){
 u32 self=ctx->gpr[3],item=ctx->gpr[4];if(g_u32(ctx,self+MMENU_HOVER)==item)return;g_w32(ctx,self+MMENU_HOVER,item);
 /* Which kind of preview the hovered item needs; other items change nothing. */
 enum{NONE,STATUS,BOOK,KEYS,MESSAGE};u32 kind=NONE;
 switch(item){case MMITEM_STATUS:kind=STATUS;break;case MMITEM_BOOK:kind=BOOK;break;case MMITEM_KEYS:kind=KEYS;break;case 5:case 6:case 8:case 9:case 10:case 11:case 12:case 18:case 21:case 22:case 23:case 24:case 25:case 26:case 27:case 35:case 36:case 37:kind=MESSAGE;break;default:return;}
 /* Close the book window unless the book is hovered, and the keys window always. */
 u32 obj;if(kind!=BOOK){obj=g_u32(ctx,self+MMENU_BOOK_WIN);if(obj)guest_call(ctx,PSO3_TWindow_ResetOpenState_Thunk2,obj);}delete41(ctx,self+MMENU_KEYS_WIN);
 if(kind==STATUS){delete41(ctx,self+MMENU_MESSAGE_WIN);if(!g_u32(ctx,self+MMENU_STATUS_WIN)){obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x6C);if(obj)obj=guest_call(ctx,PSO3_TWindowSubStatusDisp_Ctor,obj,g_u32(ctx,self+MMENU_PLAYER));g_w32(ctx,self+MMENU_STATUS_WIN,obj);guest_call(ctx,PSO3_Object_ClampField60,g_u32(ctx,self+MMENU_STATUS_WIN));}return;}
 /* Status preview is handled above; the rest: close the status window, then book and key-help previews. */
 delete41(ctx,self+MMENU_STATUS_WIN);
 if(kind==BOOK){delete41(ctx,self+MMENU_MESSAGE_WIN);obj=g_u32(ctx,self+MMENU_BOOK_WIN);if(obj)guest_call(ctx,PSO3_TWindow_OpenWithSE_Thunk3,obj);return;}
 if(kind==KEYS){delete41(ctx,self+MMENU_MESSAGE_WIN);if(!g_u32(ctx,self+MMENU_KEYS_WIN)){obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x68);if(obj)obj=guest_call(ctx,PSO3_TWindowHelpKey_Ctor,obj,0);g_w32(ctx,self+MMENU_KEYS_WIN,obj);guest_call(ctx,PSO3_Object_ClampField60,g_u32(ctx,self+MMENU_KEYS_WIN));}return;}
 /* Message items: create the shared message window once, then show the item text. */
 if(!g_u32(ctx,self+MMENU_MESSAGE_WIN)){guest_call(ctx,PSO3_Global_Store3At10,0x23);u32 pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x1B);g_w32(ctx,self+MMENU_MESSAGE_WIN,guest_call(ctx,PSO3_TWindowMessage_New,pos,G_MAIN_MENU_MESSAGE_WIN_PARAMS,1,g_u32(ctx,self+MMENU_PLAYER)));guest_call(ctx,PSO3_Global_Set3At10);set_fpr(ctx,1,C41(K_F32_700));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,g_u32(ctx,self+MMENU_MESSAGE_WIN));guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,g_u32(ctx,self+MMENU_MESSAGE_WIN));guest_call(ctx,PSO3_Object_ClampField60,g_u32(ctx,self+MMENU_MESSAGE_WIN));guest_call(ctx,PSO3_TWindowMainMenu_ResetOpenIfEnabled,g_u32(ctx,self+MMENU_MESSAGE_WIN),g_u32(ctx,self+MMENU_PLAYER));}
 u32 text=guest_call(ctx,PSO3_Text_GetStringViaThunk3,item);guest_call(ctx,PSO3_TWindow_AddLine,g_u32(ctx,self+MMENU_MESSAGE_WIN),text,0x80);
}

/** 8015D67C PSO3_TWindowInputNumber_DrawArrows (158 instructions). Draw the three number-entry arrow glyphs from the selected atlas row. */
void port_TWindowInputNumber_DrawArrows(CPUState* ctx){
 /* Copy the 4-word texture-coordinate table to the stack (two rows of UV pairs; the variant picks the second). */
 u32 rect=ctx->gpr[4],entry=ctx->gpr[5],variant=ctx->gpr[6],sp=port_frame_enter(ctx,0x70);for(u32 i=0;i<4;++i)g_w32(ctx,sp+STK_UV_TABLE+i*4,g_u32(ctx,G_INPUTNUMBER_ARROW_UV_TABLE+i*4));if(g_s32(ctx,rect+DRAWP_TIME)<0){port_frame_leave(ctx,0x70);return;}
 /* Position: right edge of the entry (x), top of the entry (y). */
 u32 uv=sp+(variant?STK_UV_TABLE_B:STK_UV_TABLE),q=sp+STK_QUAD;f32 depth=(f32)(C41(K_F32_N1_D)/(f32)(C41(K_F32_0_22425)+g_f32(ctx,rect+DRAWP_DEPTH))),y=(f32)(g_f32(ctx,rect+DRAWP_Y)+g_f32(ctx,entry+WENTRY_Y));
 f32 x=(f32)((f32)(-fmaf(C41(K_F32_0_5_B),g_f32(ctx,entry+WENTRY_WIDTH),-(f32)(g_f32(ctx,rect+DRAWP_X)+g_f32(ctx,entry+WENTRY_X)))-C41(K_F32_7))-C41(K_F32_1_C));
 /* Draw the three arrows: the first with its own y offset, the next two stacked below with extra V steps. */
 guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,0,0xFFFFFFFFu);
 for(u32 i=0;i<3;++i){f32 u=g_f32(ctx,uv),v=g_f32(ctx,uv+4),top=i==0?(f32)(y-C41(K_F32_15)):(f32)(C41(i==1?0x5F44:0x5F3C)+y),vstep=i==0?0:C41(i==1?0x5F40:0x5F38),scale=C41(K_F32_0_00390625);
  write_f32(ctx,q,x);write_f32(ctx,q+SPQ_Y0,top);write_f32(ctx,q+SPQ_X1,(f32)(C41(K_F32_14_B)+x));write_f32(ctx,q+SPQ_Y1,(f32)(C41(K_F32_12_C)+top));write_f32(ctx,q+SPQ_U0,(f32)(u*scale));write_f32(ctx,q+SPQ_V0,(f32)((i==0?v:(f32)(vstep+v))*scale));write_f32(ctx,q+SPQ_U1,(f32)((f32)(C41(K_F32_14_B)+u)*scale));write_f32(ctx,q+SPQ_V1,(f32)((i==0?(f32)(C41(K_F32_12_C)+v):(f32)(vstep+(f32)(C41(K_F32_12_C)+v)))*scale));draw41(ctx,rect,q,depth);
 }guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0x70);
}

/** 80160CEC PSO3_TNumberWidget_DrawNumber (152 instructions). Render nonnegative decimal digits right-to-left using the normal or small font. */
void port_TNumberWidget_DrawNumber(CPUState* ctx){
 /* Fade-in: skip drawing until the widget has been visible long enough for its offset-dependent delay. */
 u32 self=ctx->gpr[3],rect=ctx->gpr[4],sp=port_frame_enter(ctx,0x80);f32 yoff=g_f32(ctx,self+NUMW_Y),xoff=g_f32(ctx,self+NUMW_X),age=cv41(ctx,sp+0x28,g_u32(ctx,rect+DRAWP_TIME)^0x80000000u,I2D_MAGIC_803F3030),delay=(f32)((f32)((f32)(yoff/C41(K_F32_21))+(f32)(xoff/g_f32(ctx,rect+0x18)))*C41(K_F32_7_5));
 if((f32)(C41(K_F32_17)*(f32)(age-delay))<=C41(K_F32_0_C)){port_frame_leave(ctx,0x80);return;}
 /* Start at the right end (x, y); small flag (bit 2 of NUMW_FLAGS) selects the small font. */
 f32 depth=(f32)(C41(K_F32_N1_E)/fmaf(C41(K_F32_0_299),g_f32(ctx,self+NUMW_Z),g_f32(ctx,rect+DRAWP_DEPTH))),x=(f32)(g_f32(ctx,rect+DRAWP_X)+xoff),y=(f32)(g_f32(ctx,rect+DRAWP_Y)+yoff);u32 small=(g_u16(ctx,self+NUMW_FLAGS)>>2)&1,q=sp+8;s32 number=g_s32(ctx,self+NUMW_VALUE);
 /* Set up the sprite batch for the chosen font; negative values show as 0. */
 if(!small)guest_call(ctx,PSO3_Nj_Begin2DAndSetSprite_800A2BD4,0);else{guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexListViaThunk2);guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,0,g_u32(ctx,self+NUMW_COLOR));}if(number<0)number=0;
 /* Emit the digits right to left: each glyph is positioned by its width, clipped to the window and drawn. */
 do{u32 digit=(u32)(number%10),glyph,width;if(!small){glyph=guest_call(ctx,PSO3_SJIS_ToGlyphIndex_800A2700,digit+0x30);width=guest_call(ctx,PSO3_Font_SetupGlyphSprite_800A2AF8,glyph&0xFF,q,g_u32(ctx,self+NUMW_COLOR));x=(f32)(x-cv41(ctx,sp+0x28,width&0xFF,G_MAGIC_U4));write_f32(ctx,q,x);write_f32(ctx,q+SPQ_Y0,y);guest_call(ctx,PSO3_Font_SetGlyphQuadWidth_800A2324,width,q);}
  else{glyph=guest_call(ctx,PSO3_Stub_Nop_FH,digit+0x30);width=guest_call(ctx,PSO3_Table_GetScaledInt,glyph);x=(f32)(x-cv41(ctx,sp+0x28,width&0xFF,G_MAGIC_U4));write_f32(ctx,q,x);write_f32(ctx,q+SPQ_Y0,y);guest_call(ctx,PSO3_FontSmall_BuildGlyphQuad,glyph,q);}
  if(guest_call(ctx,PSO3_TGaugeBar_ClipAndScaleRect_80158AD8,rect,q)){set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,q);}number/=10;
 }while(number>0);guest_call(ctx,small?PSO3_Nj_End2D_8038D650:PSO3_Nj_End2D_Thunk_800A2BB4);port_frame_leave(ctx,0x80);
}

static u32 channel41(CPUState* ctx,int reg,f32 v,u32 at){u64 bits;union{u64 u;f64 d;}x;x.d=v;if(ppc_fctiw(ctx,v,true,&bits))x.u=bits;ctx->fpr[reg]=x.d;g_w32(ctx,at,(u32)(x.u>>32));g_w32(ctx,at+4,(u32)x.u);return (u32)x.u;}
/** 80223124 PSO3_LayoutElem_DrawTextRightAligned (166 instructions). Parse font escapes and wrap lines, centering each accepted line within the layout width. The right edge of the line is the element position. */
void port_LayoutElem_DrawTextRightAligned(CPUState* ctx){
 u32 self=ctx->gpr[3],index=ctx->gpr[4],cursor=ctx->gpr[5],sp=port_frame_enter(ctx,0x3F0);f32 width=g_f32(ctx,g_u32(ctx,self+LAYOUT_ELEMS)+index*LAYOUT_ELEM_STRIDE+LAYOUT_ELEM_WIDTH);g_w32(ctx,sp+STK_FONT_FLAGS,g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)==0);write_f32(ctx,sp+STK_VEC_X,(f32)(C41(K_F32_0_5_C)*width));write_f32(ctx,sp+STK_VEC_Y,C41(K_F32_0_D));g_w32(ctx,sp+STK_VEC_Z,g_u32(ctx,self+LAYOUT_TEXT_POS));
 /* Text color: each float channel converted to a byte (fctiw), packed RGBA and modulated by the global tint. */
 f32 k=C41(K_F32_255);u32 r=channel41(ctx,1,(f32)(k*g_f32(ctx,self+LAYOUT_R)),sp+0x378),g=channel41(ctx,0,(f32)(k*g_f32(ctx,self+LAYOUT_G)),sp+0x380),b=channel41(ctx,2,(f32)(k*g_f32(ctx,self+LAYOUT_B)),sp+0x370),a=channel41(ctx,1,(f32)(k*g_f32(ctx,self+LAYOUT_A)),sp+0x368);u32 color=guest_call(ctx,PSO3_Color_Modulate_80228548,(r<<24)|(g<<16)|(b<<8)|a,g_u32(ctx,G_GAME_TEXT_TINT));guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+STK_POS_X,sp+STK_VEC_X);u32 last=cursor;
 /* One output line per pass: take characters (with font escapes) while they fit in the element width. */
 while(g_s8(ctx,cursor)){u32 dst=sp+STK_LINE;f32 accepted=C41(K_F32_0_D);while(g_s8(ctx,cursor)){
   cursor=guest_call(ctx,PSO3_TNECFontEORFunction_ParseEscapeCodes_800A2068,cursor,sp+STK_FONT_FLAGS,0,dst);if(!g_s8(ctx,dst)&&g_u8(ctx,cursor)==10){g_w8(ctx,dst,0);last=++cursor;break;}
   if(!g_s8(ctx,dst)){u32 c=g_u8(ctx,cursor);if(g_u32(ctx,sp+STK_FONT_FLAGS)&&((c&0xE0)==0x80||(c&0xE0)==0xE0)&&g_s8(ctx,cursor+1))g_w8(ctx,dst++,g_u8(ctx,cursor++));g_w8(ctx,dst,g_u8(ctx,cursor++));g_w8(ctx,++dst,0);}
   u32 measured=guest_call(ctx,PSO3_Font_MeasureWidth_800A239C,sp+STK_LINE);f32 n=cv41(ctx,sp+0x380,measured,G_GAME_MAGIC_U32_M);if(n>width){g_w8(ctx,dst-(cursor-last),0);cursor=last;break;}accepted=n;last=cursor;
  }
  /* Draw the line right-aligned (x = right edge - width), then move down one line. */
  set_fpr(ctx,1,-fmaf(C41(K_F32_0_5_C),accepted,-g_f32(ctx,sp+STK_POS_X)));set_fpr(ctx,2,g_f32(ctx,sp+STK_POS_Y));set_fpr(ctx,3,g_f32(ctx,sp+STK_POS_Z));guest_call(ctx,PSO3_Font_DrawString_800A2C18,sp+STK_LINE,color,6);write_f32(ctx,sp+STK_POS_Y,(f32)(g_f32(ctx,sp+STK_POS_Y)+C41(K_F32_20_C)));
 }port_frame_leave(ctx,0x3F0);
}

/** 80279EC0 PSO3_Object_ProcessSub61c (9 instructions). Query the object range using the stored deck selection. */
void port_Object_ProcessSub61c(CPUState* ctx){u32 self=ctx->gpr[3];ctx->gpr[3]=guest_call(ctx,PSO3_Object_CheckRange5toA,self,g_u32(ctx,self+DECKEDIT_SELECTED));}

/** 80025AC0 PSO3_Table_CountFree12Default (9 instructions). Count the free face slots in the current symbol-chat record. */
void port_Table_CountFree12Default(CPUState* ctx){u32 data=guest_call(ctx,PSO3_Global_Get5d70);ctx->gpr[3]=guest_call(ctx,PSO3_Table_CountFree12,data);}

/** 80025AEC PSO3_Table_CountUsed4Default (9 instructions). Count used decoration slots in the current symbol-chat record. */
void port_Table_CountUsed4Default(CPUState* ctx){u32 data=guest_call(ctx,PSO3_Global_Get5d70);ctx->gpr[3]=guest_call(ctx,PSO3_Table_CountUsed4,data);}

/** 801536D0 PSO3_Heap_AllocThunk22 (9 instructions). Allocate UI memory with the current player as owner. */
void port_Heap_AllocThunk22(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Heap_AllocThunk7,ctx->gpr[3],ctx->gpr[4],g_u32(ctx,G_GAME_HUD_SEAT));}

/** 80025B10 PSO3_GameData_GetEntry58ViaThunk2 (9 instructions). Select and cache the current game-data entry58. */
void port_GameData_GetEntry58ViaThunk2(CPUState* ctx){u32 data=guest_call(ctx,PSO3_GameData_GetEntry58,ctx->gpr[3]);g_w32(ctx,SMALL_DATA(-0x5D70),data);ctx->gpr[3]=data;}

/** 801C99A4 PSO3_IdGroupTable_LookupCategory_Thunk3 (9 instructions). Look up category1 using the caller's identifier. */
void port_IdGroupTable_LookupCategory_Thunk3(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_IdGroupTable_LookupCategory_Thunk,1,ctx->gpr[4]);}

/** 80132EE4 PSO3_StrBuf_AppendInt (10 instructions). Append a signed integer and advance the shared string-buffer cursor. */
void port_StrBuf_AppendInt(CPUState* ctx){u32 end=guest_call(ctx,PSO3_StrBuf_WriteInt,ctx->gpr[3],g_u32(ctx,G_STRBUF_CURSOR));g_w32(ctx,G_STRBUF_CURSOR,end);ctx->gpr[3]=end;}

/** 8015F948 PSO3_WEntry_SetOwnedStrCount_Thunk (10 instructions). Set an owned-string count only when the requested count is positive. */
void port_WEntry_SetOwnedStrCount_Thunk(CPUState* ctx){if((s32)ctx->gpr[4]>0)ctx->gpr[3]=guest_call(ctx,PSO3_WEntry_SetOwnedStrCount,ctx->gpr[3],ctx->gpr[4]);}

/** 80179BA0 PSO3_GameData_ModifyFlags10_Thunk5 (10 instructions). Replace the two-bit option at bit8 in game-data flags. */
void port_GameData_ModifyFlags10_Thunk5(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_GameData_ModifyFlags10,ctx->gpr[3],ctx->gpr[4]<<8,(u32)-0x301);}

/** 80179B78 PSO3_GameData_ModifyFlags10_Thunk6 (10 instructions). Replace the three-bit option at bit10 in game-data flags. */
void port_GameData_ModifyFlags10_Thunk6(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_GameData_ModifyFlags10,ctx->gpr[3],ctx->gpr[4]<<10,(u32)-0x1C01);}

/** 80179BC8 PSO3_GameData_ModifyFlags10_Thunk4 (10 instructions). Replace the single option bit3 in game-data flags. */
void port_GameData_ModifyFlags10_Thunk4(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_GameData_ModifyFlags10,ctx->gpr[3],ctx->gpr[4]<<3,(u32)-9);}

/** 802A15FC PSO3_WinRating_Get_Thunk (10 instructions). Return the whole-number win rating. */
void port_WinRating_Get_Thunk(CPUState* ctx){ctx->gpr[3]=(u32)((s32)guest_call(ctx,PSO3_WinRating_Get,ctx->gpr[3])/100);}

/** 802A1624 PSO3_LossRating_GetDisplay (10 instructions). Return the whole-number loss rating. */
void port_LossRating_GetDisplay(CPUState* ctx){ctx->gpr[3]=(u32)((s32)guest_call(ctx,PSO3_LossRating_Get,ctx->gpr[3])/100);}

/** 80154988 PSO3_Object_GetFlag22 (10 instructions). Test whether the active menu's signed field22 is nonpositive; absent menus return0. */
void port_Object_GetFlag22(CPUState* ctx){u32 menu=g_u32(ctx,G_WINCTRL_INSTANCE);ctx->gpr[3]=menu?g_s16(ctx,menu+0x22)<=0:0;}

/* DeckEditEntry fields (named in readability round 3). */
enum {
    DECKENTRY_ACTIVE = 0x48,   /* u8 active flag: 1 set by Activate2, 0 by ClearFlag48 */
};

/** 802852F8 PSO3_Object_ClearFlag48 (10 instructions). Clear the pending flag before activating the object. */
void port_Object_ClearFlag48(CPUState* ctx){u32 self=ctx->gpr[3];g_w8(ctx,self+DECKENTRY_ACTIVE,0);ctx->gpr[3]=guest_call(ctx,PSO3_Object_Set20One,self);}

/** 801C99C8 PSO3_IdGroupTable_LookupCategory_Thunk2 (10 instructions). Look up category0 with a signed16 identifier. */
void port_IdGroupTable_LookupCategory_Thunk2(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_IdGroupTable_LookupCategory_Thunk,0,(u32)(s16)ctx->gpr[4]);}

/** 80224D64 PSO3_LayoutElem_SetTextBoxed (11 instructions). Attach the boxed-text callback and its text descriptor to a layout element. */
void port_LayoutElem_SetTextBoxed(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_LayoutElem_SetDrawCallback_8024EF14,ctx->gpr[3],ctx->gpr[4],PSO3_LayoutElem_DrawTextBoxed,ctx->gpr[5]);}

/** 80224D38 PSO3_LayoutElem_SetTextRightAligned (11 instructions). Attach the aligned-text callback and its text descriptor to a layout element. */
void port_LayoutElem_SetTextRightAligned(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_LayoutElem_SetDrawCallback_8024EF14,ctx->gpr[3],ctx->gpr[4],PSO3_LayoutElem_DrawTextRightAligned,ctx->gpr[5]);}

/** 802A48C4 PSO3_TObjPlayer_GetBySlot_Thunk13 (11 instructions). Return whether the requested player slot has an object. */
void port_TObjPlayer_GetBySlot_Thunk13(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,ctx->gpr[4])!=0;}

/** 80280C34 PSO3_TCDeckEdit_IsMode_Thunk (11 instructions). Return whether deck editing is outside mode0. */
void port_TCDeckEdit_IsMode_Thunk(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_TCDeckEdit_IsMode,ctx->gpr[3],0)==0;}

/** 80175668 PSO3_Object_UpdateIfField28 (11 instructions). Set the nested chat object's flag when field28 is present. */
void port_Object_UpdateIfField28(CPUState* ctx){u32 sub=g_u32(ctx,ctx->gpr[3]+0x28);ctx->gpr[3]=sub;if(sub)ctx->gpr[3]=guest_call(ctx,PSO3_Object_Set64Bit1,sub);}

/* UIObject fields (named in readability round 3). */
enum {
    UIOBJ_CHILD_1C = 0x1C,   /* u16 flags word (bit 0 set = active) */
};

/** 80155700 PSO3_UIObject_SetFlag0x10_Thunk3 (11 instructions). Mark the UI object active and forward its flag10 update. */
void port_UIObject_SetFlag0x10_Thunk3(CPUState* ctx){u32 self=ctx->gpr[3];g_w16(ctx,self+UIOBJ_CHILD_1C,g_u16(ctx,self+UIOBJ_CHILD_1C)|1);ctx->gpr[3]=guest_call(ctx,PSO3_UIObject_SetFlag0x10_Thunk,self);}

/** 801CB094 PSO3_GetProfilePtr (11 instructions). Return the profile record inside the current game data. */
void port_GetProfilePtr(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_GetCurrentGameData,0xFFFF)+0x109C;}

/** 8015177C PSO3_Object_ProcessSub24 (11 instructions). Set the nested object's flag66 when field24 exists. */
void port_Object_ProcessSub24(CPUState* ctx){u32 sub=g_u32(ctx,ctx->gpr[3]+0x24);ctx->gpr[3]=sub;if(sub)ctx->gpr[3]=guest_call(ctx,PSO3_Object_Set66Bit2,sub);}

/** 801750EC PSO3_GameData_SetFlags10VariantG (11 instructions). Replace the option bit18 in game-data flags. */
void port_GameData_SetFlags10VariantG(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_GameData_ModifyFlags10,ctx->gpr[3],ctx->gpr[4]<<18,0xFFFBFFFFu);}

/** 801949A0 PSO3_Popup_CreateYesNo0 (12 instructions). Create a Yes/No popup with default selection0. */
void port_Popup_CreateYesNo0(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Popup_CreateWithYesNo,ctx->gpr[3],0,ctx->gpr[4],ctx->gpr[5]);}

/** 80157F04 PSO3_Object_QuerySub24 (13 instructions). Query bit0 of the active menu, or return0 if no menu exists. */
void port_Object_QuerySub24(CPUState* ctx){u32 sub=g_u32(ctx,ctx->gpr[3]+0x24);ctx->gpr[3]=sub?guest_call(ctx,PSO3_Object_Get58Bit0,sub):0;}

/** 80157EC4 PSO3_Object_QuerySub24B (13 instructions). Query bit1 of the active menu, or return0 if no menu exists. */
void port_Object_QuerySub24B(CPUState* ctx){u32 sub=g_u32(ctx,ctx->gpr[3]+0x24);ctx->gpr[3]=sub?guest_call(ctx,PSO3_Object_Get58Bit1,sub):0;}

/** 8017D4E8 PSO3_Object_SumCounts2 (13 instructions). Return the sum of used face and decoration slots. */
void port_Object_SumCounts2(CPUState* ctx){u32 faces=guest_call(ctx,PSO3_Object_GetFreeSlots,ctx->gpr[3]);ctx->gpr[3]=faces+guest_call(ctx,PSO3_Table_CountUsed4Default,faces);}

/* TWindowCtrl fields (named in readability round 3). */
enum {
    WINCTRL_WIN2_FIRST = 0x88,   /* first of 4 window slots 0x88..0x94 (chat logs / balloons) */
};

/** 80154EF8 PSO3_Table_CountNonNull4 (13 instructions). Count the occupied prefix of the four chat-window slots, stopping at the first empty slot. */
void port_Table_CountNonNull4(CPUState* ctx){u32 self=ctx->gpr[3],n=0;while(n<4&&g_u32(ctx,self+WINCTRL_WIN2_FIRST+n*4))++n;ctx->gpr[3]=n;}
