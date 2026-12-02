/* Batch46: animated layouts, shortcut/keyboard menus, lights and supporting helpers. */
#include "port.h"
#include <math.h>
/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_EMBEDDED = 0x1C,   /* the embedded layout element of a TAeLayer */
};

#define C46(off) g_f32(ctx,GUEST_R2-(off))
/* Constant-pool offsets below R2 (read with C46): */
enum {
 POOL_F0_0_A = 0x3C80,            /* f32 0.0 */
 POOL_F1_0_A = 0x3C7C,            /* f32 1.0 */
 POOL_F1_0_B = 0x6B2C,            /* f32 1.0 */
 POOL_F0_0_B = 0x6B34,            /* f32 0.0 */
 POOL_LIGHT_CULL_DIST_SQ = 0x6B48, /* f32 160000.0: lights farther than this (squared) from the camera are deleted */
 POOL_F0_5 = 0x5A84               /* f32 0.5 */
};
/* TCDeckEdit_SubMenu_SelectChara object fields. */
enum {
 SELCHARA_LIST_INDEX = 0x20, SELCHARA_GLOW_SCALE = 0x98, SELCHARA_LAYOUT = 0x9C, SELCHARA_LAYER_BG = 0xA0,
 SELCHARA_LAYER_CURSOR = 0xA4, SELCHARA_LAYER_GLOW = 0xA8, SELCHARA_LAYER_LIST = 0xAC, SELCHARA_LAYER_B0 = 0xB0,
 SELCHARA_LAYER_INFO = 0xB4, SELCHARA_LAYER_ATTR = 0xBC, SELCHARA_HELP_PANEL = 0xC4, SELCHARA_TEXT_BOXES = 0xE0,
 SELCHARA_FLAGS = 0x138
};
/* TObjLight object fields. */
enum { LIGHT_AREA = 0x28, LIGHT_POS = 0x38, LIGHT_RADIUS = 0x98, LIGHT_INTENSITY = 0xA8, LIGHT_DIR = 0xCC,
 LIGHT_COLOR_IN = 0x68, LIGHT_COLOR_IN_Z = 0x70, LIGHT_ROT_Z = 0x8C, LIGHT_ROT_Z_WOBBLE = 0x94, LIGHT_FIELD_9C = 0x9C,
 LIGHT_FLAGS = 0xA0, LIGHT_ANGLE_STEP = 0xA4, LIGHT_COLOR_TARGET = 0xB0, LIGHT_COLOR_TARGET_Z = 0xB8, LIGHT_COLOR_BASE = 0xC0,
 LIGHT_VEC = 0xD8, LIGHT_DIR_Z = 0xD4, LIGHT_DIR_OUT = 0xE4, LIGHT_COLOR_OUT = 0xF4 };
/* Object fields read from field objects and the camera object. */
enum { OBJ_AREA = 0x28, OBJ_POSITION = 0x38, CAMOBJ_POS = 0x178 };
/* TWindowKeyBoardSoft object fields. */
enum { KBSOFT_FLAGS = 0x64, KBSOFT_PAGE = 0x68, KBSOFT_COL = 0x69, KBSOFT_ROW = 0x6A, KBSOFT_OWNER = 0x70 };
/* TCDeckEdit_MainMenu object fields. */
enum {
 DECKMENU_SCROLLBAR = 0x88, DECKMENU_LAYOUT = 0x6C, DECKMENU_CURSOR_CARD = 0x70, DECKMENU_CARD_COUNT = 0x130,
 DECKMENU_VISIBLE_ROWS = 0x278, DECKMENU_ROW_INDEX = 0x27C, DECKMENU_SCROLL_TARGET = 0x280, DECKMENU_SCROLL_POS = 0x284,
 DECKMENU_STATE = 0x618, DECKMENU_PAGE = 0x61C, DECKMENU_FLAGS = 0x63C
};
/* TWindowShortCut object fields. */
enum { SHORTCUT_PLAYER = 0x20, SHORTCUT_PREVIEW_WIN = 0x68, SHORTCUT_SYMBOL_WIN = 0x6C };
/* Constant-pool offsets (read with C46) used by the shortcut window and shop scale code. */
enum {
 POOL_F8_0 = 0x5A90,    /* f32 8.0: entry width padding */
 POOL_F0_1 = 0x5A94,    /* f32 0.1: extra width padding */
 POOL_F20_0 = 0x5A88,   /* f32 20.0: entry height padding */
 POOL_F3_0 = 0x5A8C,    /* f32 3.0: extra height padding */
 POOL_F200_0 = 0x5A98,  /* f32 200.0: text wrap width of the phrase preview */
 POOL_F30800_0 = 0x5A80, /* f32 30800.0: window priority of the preview window */
 POOL_F211_0 = 0x5AA0,  /* f32 211.0: default preview window x */
 POOL_F380_0 = 0x5A9C,  /* f32 380.0: default preview window y */
 POOL_F203_0 = 0x5A7C,  /* f32 203.0: symbol preview window width */
 POOL_F78_0 = 0x5A78,   /* f32 78.0: symbol preview window height */
 POOL_F0_75 = 0x6570,   /* f32 0.75: shop window scale with more than two players */
 POOL_F1_0_C = 0x656C   /* f32 1.0: normal shop window scale */
};
/* TOptionRumble object fields. */
enum { OPTRUMBLE_SAVED_SELECTION = 0x1D, OPTRUMBLE_PLAYER = 0x20, OPTRUMBLE_PARENT_MENU = 0x24 };
/* TShopSequence object fields. */
enum { SHOPSEQ_NPC = 0x24, SHOPSEQ_MESSAGE_WINDOW = 0x28 };
/* Pad state entries (stride and field read by the shop sequence). */
enum { PADENT_STRIDE = 0x50, PADENT_DIRECTION_BITS = 0x28 };
/* TCardPsoText2 object fields. */
enum { PSOTEXT_ID = 0, PSOTEXT_STATUS = 4, PSOTEXT_LINES = 0x10, PSOTEXT_TEXT = 0x34 };
/* Status object fields (player/battle-stats owner). */
enum { STATUS_PLAYER_ID = 4, STATUS_ONLINE_RATING = 0x24 };
/* TWindowPart/window entry fields used to size shortcut previews. */
enum { WENTRY_WIDTH = 0x14, WENTRY_HEIGHT = 0x18 };
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 at,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,at,x.u);}
static double read_f64(CPUState* ctx,u32 at){union{u64 u;double d;}x={((u64)g_u32(ctx,at)<<32)|g_u32(ctx,at+4)};return x.d;}
static void play_sound(CPUState* ctx,u32 id){guest_call(ctx,PSO3_SE_Play_80130608,id,0,0,0);}
static u32 layer46(CPUState* ctx,u32 s,u32 off){u32 p=g_u32(ctx,s+off);return p?p+AELAYER_EMBEDDED:0;}

/* TAeLayer fields (named in readability round 3). */
enum {
    AE_ELEM = 0x1C,   /* layout element embedded in an Ae layer */
};

/* CardRecord fields (named in readability round 3). */
enum {
    CARDREC_KIND = 0x44,   /* s8 card kind */
};

/** 80287E68 PSO3_TCDeckEdit_SubMenu_SelectChara_BuildLayoutIntro (270 instructions). Construct character-selection layers, help-card attachments and visible list text. */
void port_TCDeckEdit_SubMenu_SelectChara_BuildLayoutIntro(CPUState* ctx){
 u32 s=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
 /* Create the five base layers; the last two depend on the font. */
 g_w32(ctx,s+SELCHARA_LAYER_BG,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+SELCHARA_LAYOUT),0x83,16));
 g_w32(ctx,s+SELCHARA_LAYER_LIST,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+SELCHARA_LAYOUT),0x9C,16));
 g_w32(ctx,s+SELCHARA_LAYER_CURSOR,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+SELCHARA_LAYOUT),0x9A,16));
 /* Alternate layer ids when the game font is single-byte capable. */
 int alt=g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)!=0;
 g_w32(ctx,s+SELCHARA_LAYER_B0,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+SELCHARA_LAYOUT),alt?0xAE:0xA5,16));
 g_w32(ctx,s+SELCHARA_LAYER_INFO,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+SELCHARA_LAYOUT),alt?0xC0:0xB7,16));
 if(!g_u32(ctx,s+SELCHARA_LAYER_BG)||!g_u32(ctx,s+SELCHARA_LAYER_LIST)||!g_u32(ctx,s+SELCHARA_LAYER_CURSOR)||!g_u32(ctx,s+SELCHARA_LAYER_B0)||!g_u32(ctx,s+SELCHARA_LAYER_INFO)){guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_SetState,s,6);goto done_intro;}
 /* Reset the scale of each base layer (f32 from small data). */
 const u32 offsets[]={0xA0,0xAC,0xA4,0xB0,0xB4};
 for(u32 i=0;i<5;++i){set_fpr(ctx,1,g_f32(ctx,G_SELCHARA_INTRO_F30_VALUE));guest_call(ctx,PSO3_Ae_SetF30_8024F298,g_u32(ctx,s+offsets[i])+AE_ELEM);}
 g_w32(ctx,s+SELCHARA_LAYER_GLOW,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+SELCHARA_LAYOUT),0x33,16));
 guest_call(ctx,PSO3_CardObjFlags_Set80,g_u32(ctx,s+SELCHARA_LAYER_GLOW)+AE_ELEM);guest_call(ctx,PSO3_LayoutElem_SetAeSprite,g_u32(ctx,s+SELCHARA_LAYER_CURSOR)+AE_ELEM,0x9A,layer46(ctx,s,0xA8),0);
 if(!(g_u32(ctx,s+SELCHARA_FLAGS)&8)){
  write_f32(ctx,s+SELCHARA_GLOW_SCALE,C46(0x3BD4));for(u32 i=0;i<4;++i)g_w32(ctx,sp+8+i*4,g_u32(ctx,G_SELCHARA_INTRO_VEC_INIT+i*4));
  guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,g_u32(ctx,s+SELCHARA_LAYER_GLOW)+AE_ELEM,sp+8);
 }
 guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,g_u32(ctx,s+SELCHARA_LAYER_INFO)+AE_ELEM,14,0xCB);guest_call(ctx,PSO3_LayoutElem_SetKind2_8024EFA4,g_u32(ctx,s+SELCHARA_LAYER_INFO)+AE_ELEM,12,0xC9);
 if(g_u32(ctx,s+SELCHARA_HELP_PANEL)){
  u32 p=guest_call(ctx,PSO3_Object_GetField24IfFlag,g_u32(ctx,s+SELCHARA_HELP_PANEL));guest_call(ctx,PSO3_LayoutElem_SetAeSprite,g_u32(ctx,s+SELCHARA_LAYER_INFO)+AE_ELEM,8,p?p+AE_ELEM:0,0);
  if(g_s32(ctx,s+SELCHARA_LIST_INDEX)!=-1){
   guest_call(ctx,PSO3_TCardHelpPanel_ShowCard,g_u32(ctx,s+SELCHARA_HELP_PANEL),sc_list_card(ctx,g_u32(ctx,s+SELCHARA_LIST_INDEX)));
   p=guest_call(ctx,PSO3_Object_GetField24IfFlag,g_u32(ctx,s+SELCHARA_HELP_PANEL));guest_call(ctx,PSO3_LayoutElem_SetAeSprite,g_u32(ctx,s+SELCHARA_LAYER_INFO)+AE_ELEM,8,p?p+AE_ELEM:0,0);
  }else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,s+SELCHARA_LAYER_INFO)+AE_ELEM,8);
 }
 if(g_s32(ctx,s+SELCHARA_LIST_INDEX)!=-1){
  u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,sc_list_card(ctx,g_u32(ctx,s+SELCHARA_LIST_INDEX)));if(!record)goto done_intro;
  u32 attr=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_MapAttrToIndex,s,(u32)g_s8(ctx,record+CARDREC_KIND));
  g_w32(ctx,s+SELCHARA_LAYER_ATTR,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,s+SELCHARA_LAYOUT),g_u32(ctx,G_SELCHARA_ATTR_LAYER_IDS+attr*4),1));
  if(g_u32(ctx,s+SELCHARA_LAYER_ATTR)){guest_call(ctx,PSO3_CardObjFlags_Set80,g_u32(ctx,s+SELCHARA_LAYER_ATTR)+AE_ELEM);guest_call(ctx,PSO3_LayoutElem_SetKind4,g_u32(ctx,s+SELCHARA_LAYER_INFO)+AE_ELEM,10,layer46(ctx,s,0xBC),0);}
 }else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,s+SELCHARA_LAYER_INFO)+AE_ELEM,10);
 /* Fill the four info text boxes. */
 for(u32 i=0;i<4;++i)guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,layer46(ctx,s,0xB4),g_u32(ctx,G_SELCHARA_INTRO_LABEL_IDS+i*4),s+SELCHARA_TEXT_BOXES+i*16);
 /* Fill the ten visible list rows with text or a Story Character strip. */
 for(u32 i=0;i<10;++i){
  u32 visible=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_GetVisibleIndex,s,i),index=guest_call(ctx,PSO3_TCDeckEdit_SubMenu_SelectChara_WrapListIndex,s,visible),flags=g_u32(ctx,sc_state_addr(ctx,s,index)),n=g_u32(ctx,sc_row_addr(ctx,s,index));
  if(flags){u32 text=(flags&1)?sc_list_sprite(ctx,n):9,strip=(flags&1)?sc_list_strip(ctx,n):0; /* strip: a new Story Character's own (runtime/story_char.h) */
   if(strip)guest_call(ctx,PSO3_LayoutElem_SetPackedDrawCallback,g_u32(ctx,s+SELCHARA_LAYER_LIST)+AE_ELEM,g_u32(ctx,G_SELCHARA_STRIP_ELEM_IDS+i*4),3,strip,0);else guest_call(ctx,PSO3_LayoutElem_SetTextByIndex_8024EFF0,g_u32(ctx,s+SELCHARA_LAYER_LIST)+AE_ELEM,g_u32(ctx,G_SELCHARA_STRIP_ELEM_IDS+i*4),text);}
 }
 done_intro:port_frame_leave(ctx,0x30);
}
static double fma46(CPUState* ctx,double a,double c,double b,int single,int sub,int neg){double v=0;if(!ppc_fma(ctx,a,c,b,single,sub,neg,&v))port_branch("batch46 fused operation refused");return v;}
static u32 as_int46(CPUState* ctx,u32 at,double v){u64 bits;if(!ppc_fctiw(ctx,v,true,&bits))port_branch("batch46 integer conversion refused");g_w32(ctx,at,(u32)(bits>>32));g_w32(ctx,at+4,(u32)bits);return (u32)bits;}
static double convert46(CPUState* ctx,u32 at,u32 low,u32 bias,int single){g_w32(ctx,at,0x43300000);g_w32(ctx,at+4,low);double v=read_f64(ctx,at)-read_f64(ctx,bias);return single?(double)(float)v:v;}
static void light_blend46(CPUState* ctx,u32 s,float weight){
 for(u32 i=0;i<3;++i){float base=g_f32(ctx,s+LIGHT_COLOR_BASE+i*4),delta=(float)(g_f32(ctx,s+LIGHT_COLOR_TARGET+i*4)-base);write_f32(ctx,s+LIGHT_COLOR_OUT+i*4,fma46(ctx,weight,delta,base,1,0,0));}
 for(u32 i=0;i<3;++i){float base=g_f32(ctx,s+LIGHT_VEC+i*4),delta=(float)(g_f32(ctx,s+LIGHT_DIR+i*4)-base);write_f32(ctx,s+LIGHT_DIR_OUT+i*4,fma46(ctx,weight,delta,base,1,0,0));}
}
static int light_weight46(CPUState* ctx,u32 s,u32 object,float* weight){
 guest_call(ctx,PSO3_Vec3_DistXZSq_8009F360,object+OBJ_POSITION,s+LIGHT_POS);float radius=g_f32(ctx,s+LIGHT_RADIUS),sq=(float)(radius*radius),distance=(float)ctx->fpr[1];
 if(!(sq>=distance))return 0;
 float ratio=(float)(distance/sq),one=C46(POOL_F1_0_B),falloff=(float)(one-ratio),v=(float)(falloff*g_f32(ctx,s+LIGHT_INTENSITY));if(!(v<=one))v=one;*weight=v;return 1;
}

/* TObjLight fields (named in readability round 3). */
enum {
    LIGHT_RADIUS_PACKED = 0x84,   /* s32: hi16 radius scale, lo16 angle step */
    LIGHT_INTENSITY_ROT_Y = 0x88,   /* s32: hi16 intensity scale, full value is the Y rotation */
};

/** 800BD2CC PSO3_TObjLight_Update (311 instructions). Cull distant lights, animate their direction and blend light color/direction onto nearby field objects and players. */
void port_TObjLight_Update(CPUState* ctx){
 u32 s=ctx->gpr[3],sp=port_frame_enter(ctx,0x40);
 /* Cull the light when it is too far from the camera. */
 guest_call(ctx,PSO3_Vec3_DistSq,s+LIGHT_POS,g_u32(ctx,G_GAME_CAMERA_OBJ)+CAMOBJ_POS);
 if(!(ctx->fpr[1]<=C46(POOL_LIGHT_CULL_DIST_SQ))){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,s);goto done_light;}
 for(u32 i=0;i<3;++i)g_w32(ctx,sp+8+i*4,g_u32(ctx,G_OBJLIGHT_ZERO_VEC3+i*4));guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,s+LIGHT_VEC,G_GAME_LIGHT_VEC2);
 g_w32(ctx,s+LIGHT_FLAGS,0);
 for(u32 i=0;i<2;++i){float v=g_f32(ctx,s+LIGHT_COLOR_IN+i*4),threshold=C46(0x6B44);if(v>=threshold){write_f32(ctx,s+LIGHT_COLOR_TARGET+i*4,(float)(v-threshold));g_w32(ctx,s+LIGHT_FLAGS,g_u32(ctx,s+LIGHT_FLAGS)|(1u<<i));}else write_f32(ctx,s+LIGHT_COLOR_TARGET+i*4,v);}
 g_w32(ctx,s+LIGHT_COLOR_TARGET_Z,g_u32(ctx,s+LIGHT_COLOR_IN_Z));
 double high=convert46(ctx,sp+0x18,((u32)(g_s32(ctx,s+LIGHT_RADIUS_PACKED)>>16))^0x80000000u,G_OBJLIGHT_BIAS_S32_F64,1);
 write_f32(ctx,s+LIGHT_RADIUS,(float)(C46(0x6B40)*high));g_w32(ctx,s+LIGHT_ANGLE_STEP,g_u32(ctx,s+LIGHT_RADIUS_PACKED)&65535);
 high=convert46(ctx,sp+0x20,((u32)(g_s32(ctx,s+LIGHT_INTENSITY_ROT_Y)>>16))^0x80000000u,G_OBJLIGHT_BIAS_S32_F64,0);
 write_f32(ctx,s+LIGHT_INTENSITY,(float)fma46(ctx,read_f64(ctx,G_OBJLIGHT_F64_0_1),high,read_f64(ctx,G_OBJLIGHT_F64_1_0),0,0,0));
 if(g_u32(ctx,s+LIGHT_FLAGS)&1){g_w32(ctx,s+LIGHT_ROT_Z,g_u32(ctx,s+LIGHT_ROT_Z)+g_u32(ctx,s+LIGHT_ANGLE_STEP));g_w32(ctx,s+LIGHT_ROT_Z_WOBBLE,0);}
 else if(g_u32(ctx,s+LIGHT_FLAGS)&2){
  g_w32(ctx,s+LIGHT_FIELD_9C,g_u32(ctx,s+LIGHT_FIELD_9C)+g_u32(ctx,s+LIGHT_ANGLE_STEP));guest_call(ctx,PSO3_Nj_Sin_80384780,g_u32(ctx,s+LIGHT_FIELD_9C));
  g_w32(ctx,s+LIGHT_ROT_Z_WOBBLE,as_int46(ctx,sp+0x20,(float)(C46(0x6B3C)*ctx->fpr[1])));
 }
 /* Rotate the base direction by the animated angles into LIGHT_DIR. */
 guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,G_NJ_ENVMAP_MATRIX);
 high=convert46(ctx,sp+0x20,g_u32(ctx,s+LIGHT_ROT_Z_WOBBLE)^0x80000000u,G_OBJLIGHT_BIAS_S32_F64,1);
 u32 angle=as_int46(ctx,sp+0x18,(float)(C46(0x6B38)*high));guest_call(ctx,PSO3_Nj_RotateZ_80387920,0,g_u32(ctx,s+LIGHT_ROT_Z)+angle);
 guest_call(ctx,PSO3_Nj_RotateY_80387898,0,g_u32(ctx,s+LIGHT_INTENSITY_ROT_Y));guest_call(ctx,PSO3_Nj_CalcPoint_80386F90,0,sp+8,s+LIGHT_DIR);guest_call(ctx,PSO3_Nj_PopMatrixN_80387EE0,1);
 guest_call(ctx,PSO3_Nj_Vec3_Length_8038725C,s+LIGHT_DIR);
 if(ctx->fpr[1]!=C46(POOL_F0_0_B)){
  guest_call(ctx,PSO3_Nj_Vec3_Normalize,s+LIGHT_DIR);int flip=guest_call(ctx,PSO3_Area_GetCurrent)==0;
  if(!flip){u32 scene=guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);if(scene==0)flip=1;else if(guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)==15)flip=1;else if(guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)==18)flip=1;}
  if(flip)write_f32(ctx,s+LIGHT_DIR_Z,(float)(C46(0x6B30)*g_f32(ctx,s+LIGHT_DIR_Z)));
 }
 if(g_f32(ctx,s+LIGHT_RADIUS)==C46(POOL_F0_0_B))goto done_light;
 /* Blend this light onto field objects of the same area, then onto the four players. */
 s32 index=guest_call(ctx,PSO3_FieldObjRegistry_CountLow);
 for(;;){
  u32 extra=guest_call(ctx,PSO3_Global_Get56d8),low=guest_call(ctx,PSO3_FieldObjRegistry_CountLow);if(index>=(s32)(low+extra))break;
  u32 object=guest_call(ctx,PSO3_FieldObjRegistry_At,index);float weight;
  if(object&&g_s16(ctx,s+LIGHT_AREA)==g_s16(ctx,object+OBJ_AREA)&&light_weight46(ctx,s,object,&weight)){
   light_blend46(ctx,s,weight);u32 slot=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,object)&65535;guest_call(ctx,PSO3_ParticleCtrl_CopyPosAndRgba,slot,s);
  }++index;
 }
 for(u32 i=0;i<4;++i){u32 object=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,i);float weight;if(object&&light_weight46(ctx,s,object,&weight)){
  light_blend46(ctx,s,weight);if(guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)!=15){u32 slot=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,object)&65535;guest_call(ctx,PSO3_ParticleCtrl_CopyPosAndRgba,slot,s);}
 }}
 done_light:port_frame_leave(ctx,0x40);
}

/** 80167948 PSO3_TWindowKeyBoardSoft_InputConfirmKey (331 instructions). Initialize key-action member descriptors and dispatch confirmed control keys or filtered text input. */
void port_TWindowKeyBoardSoft_InputConfirmKey(CPUState* ctx){
 u32 s=ctx->gpr[3],slot=ctx->gpr[4],base=G_KEYBOARD_SOFT_WINDOW_DESC,sp=port_frame_enter(ctx,0xB0),table=g_u32(ctx,G_LANG_TEXT_ARCHIVE);g_w32(ctx,sp+8,table);
 if(!g_u8(ctx,G_KBD_SOFT_DESC_INIT_DONE)){
  /* The original initializes the middle descriptor block before its head/tail. */
  g_w32(ctx,sp+0x5C,g_u32(ctx,base+0x74));g_w32(ctx,base+0x174,g_u32(ctx,base+0x6C));g_w32(ctx,base+0x17C,g_u32(ctx,sp+0x5C));
  for(u32 off=0x78;off<=0xC0;off+=4){u32 at=sp+12+off-0x78;g_w32(ctx,at,g_u32(ctx,base+off));g_w32(ctx,base+0x11C+off-0x14,g_u32(ctx,at));}
  for(u32 off=0x14;off<=0x68;off+=4)g_w32(ctx,base+0x11C+off-0x14,g_u32(ctx,base+off));
  g_w32(ctx,base+0x178,g_u32(ctx,base+0x70));g_w32(ctx,sp+0x58,g_u32(ctx,base+0xC4));g_w32(ctx,base+0x1CC,g_u32(ctx,sp+0x58));
  for(u32 off=0xC8;off<=0x118;off+=4)g_w32(ctx,base+0x11C+off-0x14,g_u32(ctx,base+off));g_w8(ctx,G_KBD_SOFT_DESC_INIT_DONE,1);
 }
 /* Only act when the confirm button (mask 4) is pressed and an owner is attached. */
 if(!guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE+slot*0x50,4)||!g_u32(ctx,s+KBSOFT_OWNER))goto done_key;
 if(!(g_u32(ctx,s+KBSOFT_FLAGS)&1))guest_call(ctx,PSO3_TWindowKeyBoardSoft_UpdateInputMode,s);
 guest_call(ctx,PSO3_Effect_SpawnAtWidgetKind,s,(u32)g_s8(ctx,s+KBSOFT_COL),(u32)g_s8(ctx,s+KBSOFT_ROW));u32 flags=g_u32(ctx,s+KBSOFT_FLAGS);
 if(flags&16){guest_call(ctx,PSO3_TWindowChat_CommitImeText_Thunk,g_u32(ctx,s+KBSOFT_OWNER));if(!guest_call(ctx,PSO3_Object_Get64HalfBit1,g_u32(ctx,s+KBSOFT_OWNER)))g_w32(ctx,s+KBSOFT_FLAGS,g_u32(ctx,s+KBSOFT_FLAGS)&~16u);goto done_key;}
 u32 map=g_u32(ctx,table+4),page=g_u32(ctx,map+(u32)g_s8(ctx,s+KBSOFT_PAGE)*4),key=g_u16(ctx,page+(u32)(g_s8(ctx,s+KBSOFT_COL)*2+g_s8(ctx,s+KBSOFT_ROW)*32));
 if(key>=3&&key<=14){
  if(guest_call(ctx,PSO3_Object_Mask66_8,g_u32(ctx,s+KBSOFT_OWNER)))play_sound(ctx,0x51437);
  else{u32 entry=guest_call(ctx,PSO3_GameData_GetEntry54,key+5);if(g_u32(ctx,entry)!=3)play_sound(ctx,0x51424);}
 }else play_sound(ctx,key==2&&(flags&8)?0x51437:0x51424);
 /* Keys below 32 are control keys dispatched through the member-function table; the rest are characters. */
 if(key<32){if(key<22){ctx->gpr[12]=base+0x11C+key*12;guest_call(ctx,SDK___ptmf_scall,g_u32(ctx,s+KBSOFT_OWNER));}goto done_key;}
 if(guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsUppercaseOnly,s)&&(key<'A'||key>'Z'))goto done_key;
 if(guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsCharsetFiltered,s)&&!guest_call(ctx,PSO3_Text_IsAsciiAlnum,key))goto done_key;
 if(guest_call(ctx,PSO3_TWindowKeyBoardSoft_IsDigitsOnly,s)&&(key<'0'||key>'9'))goto done_key;
 guest_call(ctx,PSO3_Object_SetByte68,g_u32(ctx,s+KBSOFT_OWNER),2);guest_call(ctx,PSO3_TWindowChat_HandleImeCommit,g_u32(ctx,s+KBSOFT_OWNER),key);
 done_key:port_frame_leave(ctx,0xB0);
}

/** 8027C52C PSO3_TCDeckEdit_MainMenu_AnimateLayout (262 instructions). Animate deck-row scrolling and rebuild visible layout attachments at transition boundaries. */
void port_TCDeckEdit_MainMenu_AnimateLayout(CPUState* ctx){
 u32 s=ctx->gpr[3];s32 state=g_s32(ctx,s+DECKMENU_STATE);
 /* States 5/6: jump a page up/down; 3/4: animate the scroll; 7: rebuild the layout. */
 if(state==5){
  if(g_s32(ctx,s+DECKMENU_ROW_INDEX)/3==0){guest_call(ctx,PSO3_TCDeckEdit_SetState618,s,0);return;}
  g_w32(ctx,s+DECKMENU_ROW_INDEX,0);guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,s,g_u32(ctx,s+DECKMENU_PAGE)-3);guest_call(ctx,PSO3_TCDeckEdit_SetState618,s,7);g_w32(ctx,s+DECKMENU_FLAGS,g_u32(ctx,s+DECKMENU_FLAGS)|0x20);return;
 }
 if(state==6){
  s32 n=guest_call(ctx,PSO3_Gx_Flush2,g_u32(ctx,s+DECKMENU_CARD_COUNT)-4),last=(n/3)*3;
  if(last/3==g_s32(ctx,s+DECKMENU_ROW_INDEX)/3){guest_call(ctx,PSO3_TCDeckEdit_SetState618,s,0);return;}
  g_w32(ctx,s+DECKMENU_ROW_INDEX,last);guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,s,g_u32(ctx,s+DECKMENU_PAGE)+3);guest_call(ctx,PSO3_TCDeckEdit_SetState618,s,7);g_w32(ctx,s+DECKMENU_FLAGS,g_u32(ctx,s+DECKMENU_FLAGS)|0x20);return;
 }
 if(state==3||state==4){
  set_fpr(ctx,1,g_f32(ctx,s+DECKMENU_SCROLL_POS));
  if(guest_call(ctx,PSO3_Float_InOpenRange)&&g_u32(ctx,s+DECKMENU_SCROLLBAR)){
   int forward=guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsMode,s,3)!=0;s32 row=(s32)(g_u32(ctx,s+DECKMENU_ROW_INDEX)+(forward?3:-3))/3;
   set_fpr(ctx,1,g_f32(ctx,G_DECKMENU_SCROLL_LERP));guest_call(ctx,PSO3_AnimBar_SetTarget,g_u32(ctx,s+DECKMENU_SCROLLBAR),row);
  }
  float sign=(float)read_f64(ctx,g_s32(ctx,s+DECKMENU_STATE)==3?G_DECKMENU_F64_NEG_ONE:G_DECKMENU_F64_ONE);
  write_f32(ctx,s+DECKMENU_SCROLL_POS,fma46(ctx,g_f32(ctx,s+DECKMENU_SCROLL_TARGET),g_f32(ctx,G_DECKMENU_SCROLL_LERP),g_f32(ctx,s+DECKMENU_SCROLL_POS),1,0,0));
  set_fpr(ctx,1,C46(POOL_F0_0_A));set_fpr(ctx,2,(float)(sign*g_f32(ctx,s+DECKMENU_SCROLL_POS)));guest_call(ctx,PSO3_CardObj_SetXY18_8024F2E0,g_u32(ctx,s+DECKMENU_LAYOUT)+AE_ELEM);
  if((float)(g_f32(ctx,s+DECKMENU_SCROLL_TARGET)-g_f32(ctx,s+DECKMENU_SCROLL_POS))>C46(POOL_F1_0_A))return;
  g_w32(ctx,s+DECKMENU_ROW_INDEX,g_u32(ctx,s+DECKMENU_ROW_INDEX)+(g_s32(ctx,s+DECKMENU_STATE)==3?3:-3));
  s32 n=guest_call(ctx,PSO3_Object_RoundUp130To3,s),row=g_s32(ctx,s+DECKMENU_ROW_INDEX);
  if(row<0)g_w32(ctx,s+DECKMENU_ROW_INDEX,(u32)row+n);else if(row>=n)g_w32(ctx,s+DECKMENU_ROW_INDEX,(u32)row-n);
  write_f32(ctx,s+DECKMENU_SCROLL_POS,C46(POOL_F0_0_A));guest_call(ctx,PSO3_CardObj_ApplyDisplayAndAe,g_u32(ctx,s+DECKMENU_LAYOUT)+AE_ELEM);guest_call(ctx,PSO3_TCDeckEdit_SetState618,s,7);g_w32(ctx,s+DECKMENU_FLAGS,g_u32(ctx,s+DECKMENU_FLAGS)|0x20);
 }else if(state!=7)return;
 /* Completing an animated scroll immediately runs the layout rebuild. */
 if(!guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk2,s,3)&&!guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk2,s,4)&&!guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk2,s,5)&&g_s32(ctx,s+DECKMENU_ROW_INDEX)>=6){
  g_w32(ctx,s+DECKMENU_ROW_INDEX,g_u32(ctx,s+DECKMENU_ROW_INDEX)-3);s32 next=g_u32(ctx,s+DECKMENU_PAGE)+3;guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,s,next>5?5:(u32)next);
 }
 /* Rebuild the 18 visible card attachments. */
 int present=1;
 for(u32 i=0;i<18;++i){
  s32 index=g_u32(ctx,s+DECKMENU_ROW_INDEX)+i-6;u32 key=g_u32(ctx,G_CDE_MODE_ELEM_TABLE+i*4);
  if(!guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirty,s)&&index==0){u32 p=g_u32(ctx,s+DECKMENU_CURSOR_CARD);guest_call(ctx,PSO3_LayoutElem_SetKind4,g_u32(ctx,s+DECKMENU_LAYOUT)+AE_ELEM,key,p?p+AE_ELEM:0,0);}
  else{
   u32 card=guest_call(ctx,PSO3_TCDeckEdit_GetCardObj,s,index);
   if(card){u32 p=guest_call(ctx,PSO3_Object_GetB8,card);guest_call(ctx,PSO3_LayoutElem_SetKind4,g_u32(ctx,s+DECKMENU_LAYOUT)+AE_ELEM,key,p?p+AE_ELEM:0,0);present=1;}
   else{guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,s+DECKMENU_LAYOUT)+AE_ELEM,key);if(present&&index==(s32)(g_u32(ctx,s+DECKMENU_CARD_COUNT)+1))g_w32(ctx,s+DECKMENU_VISIBLE_ROWS,i);present=0;}
  }
 }
 if(present)g_w32(ctx,s+DECKMENU_VISIBLE_ROWS,18);guest_call(ctx,PSO3_TCDeckEdit_SetState618,s,0);guest_call(ctx,PSO3_TCDeckEdit_Set61CAndState,s);
 if(g_u32(ctx,s+DECKMENU_SCROLLBAR)){
  s32 row=g_s32(ctx,s+DECKMENU_ROW_INDEX)/3,n=g_s32(ctx,s+DECKMENU_CARD_COUNT),pages=n<=0?0:(n-1)/3+1;
  set_fpr(ctx,1,g_f32(ctx,G_DECKMENU_SCROLL_LERP));guest_call(ctx,PSO3_SmoothParam_UpdateTowardsA,g_u32(ctx,s+DECKMENU_SCROLLBAR),row,pages);
 }
}

/** 80179C64 PSO3_TOptionRumble_CreateOptionSubMenu (278 instructions). Build the requested options submenu with current selections and per-entry enable flags. */
void port_TOptionRumble_CreateOptionSubMenu(CPUState* ctx){
 u32 s=ctx->gpr[3],kind=ctx->gpr[4],pos=guest_call(ctx,PSO3_UiLayout_GetWidgetPos,0x16 /* options submenu widget */),menu=guest_call(ctx,PSO3_Heap_AllocThunk7,pos,G_OPTION_SUBMENU_WINDOW_PARAMS,g_u32(ctx,s+OPTRUMBLE_PLAYER));
 /* Each kind has a title text, a first entry text and an entry count. */
 if(kind<=6){
  const u32 titles[]={0x9D,0x9E,0x9F,0xA0,0xA1,0xA2,0xA4};
  const u32 first[]={0xA5,0xAB,0xAD,0xAF,0xB1,0xC9,0xB5};
  const u32 count[]={6,2,2,2,4,2,4};
  u32 text=guest_call(ctx,PSO3_Text_GetGroup2,titles[kind]);guest_call(ctx,PSO3_TWindow_CreateHelper84,menu,text);
  for(u32 i=0;i<count[kind];++i){text=guest_call(ctx,PSO3_Text_GetGroup2,first[kind]+i);guest_call(ctx,kind==2?PSO3_TWindow_GetEntryThunk_Thunk:PSO3_Window_Create16d8b0_Default,menu,text,i);}
  /* Kind 0 sets per-entry enable flags; other kinds preselect the current value. */
  if(kind==0){
   guest_call(ctx,PSO3_Object_Clear8c,menu);
   const u32 tests[]={PSO3_GameData_TestFlags10_ThunkF,PSO3_GameData_TestFlags10_ThunkG,PSO3_GameData_TestFlags10_ThunkH,PSO3_GameData_TestFlags10_ThunkI,PSO3_GameData_TestFlags10_ThunkJ_800C8938,PSO3_GameData_TestFlags10_ThunkK};
   for(u32 i=0;i<6;++i){u32 flag=guest_call(ctx,tests[i],g_u32(ctx,s+OPTRUMBLE_PLAYER));guest_call(ctx,PSO3_TWindowBase_SetEntriesEnabledById,menu,flag,i);}
  }else{
   const u32 tests[]={0,PSO3_TRaderMapCore_IsRotateModeOn,PSO3_GameData_TestFlags10_Thunk,PSO3_TWindowMainMenu_IsCursorResetFlag,PSO3_GetCurrentGameData_Thunk,PSO3_GameData_TestFlags10_ThunkE,PSO3_GetCurrentGameData_Thunk2};
   u32 selection=guest_call(ctx,tests[kind],g_u32(ctx,s+OPTRUMBLE_PLAYER));if(kind==5)g_w8(ctx,s+OPTRUMBLE_SAVED_SELECTION,selection);guest_call(ctx,PSO3_TWindow_SetSelection,menu,(u32)(s32)(s16)selection);
  }
 }
 guest_call(ctx,PSO3_Object_Set74Bit4B,menu);guest_call(ctx,PSO3_TWindowMainMenu_GetScrollOffset,g_u32(ctx,s+OPTRUMBLE_PARENT_MENU),1);guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,menu);guest_call(ctx,PSO3_TWindow_SetFlag30Bit19,menu);ctx->gpr[3]=menu;
}

/** 8012390C PSO3_SetData_GetEnemySets (8 instructions). Forward enemy-set lookup through its original accessor. */
void port_SetData_GetEnemySets(CPUState* ctx){guest_call(ctx,PSO3_SetData_GetEnemySetsRaw);}
/** 80125618 PSO3_Scene_GetSubModeDerived_Thunk (8 instructions). Forward the derived scene-submode query. */
void port_Scene_GetSubModeDerived_Thunk(CPUState* ctx){guest_call(ctx,PSO3_Scene_GetSubModeDerived);}
/** 8024ED28 PSO3_Object_ProcessSub84 (9 instructions). Query the object's attached layer record. */
void port_Object_ProcessSub84(CPUState* ctx){guest_call(ctx,PSO3_Object_Get24C,g_u32(ctx,ctx->gpr[3]+0x84));}
/** 802CB3A0 PSO3_GlobalFlag_TestBoolViaThunk2 (9 instructions). Query global flag 7000 as a boolean. */
void port_GlobalFlag_TestBoolViaThunk2(CPUState* ctx){guest_call(ctx,PSO3_GlobalFlag_TestBool,0x1B58);}
/** 8010C14C PSO3_GlobalFlag_Test (11 instructions). Read the requested global card-bit flag. */
void port_GlobalFlag_Test(CPUState* ctx){guest_call(ctx,PSO3_CardBit_Read,G_CARD_COLL_BUFFER,ctx->gpr[3]);}
/** 8010CA34 PSO3_Object_ProcessSub20 (11 instructions). Clear attached-object flags when an attachment exists. */
void port_Object_ProcessSub20(CPUState* ctx){u32 p=g_u32(ctx,ctx->gpr[3]+0x20);ctx->gpr[3]=p;if(p)guest_call(ctx,PSO3_Object_Clear64Bits,p);}
/** 8029A92C PSO3_Scene_IsOnlineOrOffline (11 instructions). Test whether the current scene differs from fifteen. */
void port_Scene_IsOnlineOrOffline(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)!=15;}
/** 802C9334 PSO3_TCardPsoText2_Reset (12 instructions). Reset the text ID, status and nine cached line pointers. */
void port_TCardPsoText2_Reset(CPUState* ctx){u32 s=ctx->gpr[3];g_w32(ctx,s+PSOTEXT_ID,-1);g_w32(ctx,s+PSOTEXT_STATUS,0);for(u32 i=0;i<9;++i)g_w32(ctx,s+PSOTEXT_LINES+i*4,0);}
/** 8012EC04 PSO3_TShopSequence_IsMessageDone (13 instructions). Treat an absent message window as completed. */
void port_TShopSequence_IsMessageDone(CPUState* ctx){u32 p=g_u32(ctx,ctx->gpr[3]+SHOPSEQ_MESSAGE_WINDOW);ctx->gpr[3]=p?guest_call(ctx,PSO3_TWindowText_AllEntriesFinished_Thunk3,p):1;}
/** 802EBA84 PSO3_TCCAeObjDeck_ClearCards (13 instructions). Clear deck-card storage and its count. */
void port_TCCAeObjDeck_ClearCards(CPUState* ctx){u32 s=ctx->gpr[3];g_w32(ctx,s+0xAC,0);guest_call(ctx,SDK_memset,s+0x44,0,0x64);}
/** 8024F9EC PSO3_Str_Copy_Thunk6 (13 instructions). Reset layer text metadata and copy the new string. */
void port_Str_Copy_Thunk6(CPUState* ctx){u32 s=ctx->gpr[3],text=ctx->gpr[4];g_w32(ctx,s+0x2C,0);g_w32(ctx,s+0x34,0);guest_call(ctx,SDK_strcpy,s+0x38,text);}
/** 80110F88 PSO3_UIObject_SetFlag0x10_Thunk (13 instructions). Clear the global object's field before marking it for processing. */
void port_UIObject_SetFlag0x10_Thunk(CPUState* ctx){u32 p=g_u32(ctx,G_SD_RADAR_TASK);ctx->gpr[3]=p;if(p){guest_call(ctx,PSO3_Object_Clear184,p);guest_call(ctx,PSO3_UIObject_SetFlag0x10_80018538,g_u32(ctx,G_SD_RADAR_TASK));}}
/** 801033E8 PSO3_Nop_Thunk (13 instructions). Invoke the embedded-record hook and return the owning object. */
void port_Nop_Thunk(CPUState* ctx){u32 s=ctx->gpr[3];guest_call(ctx,PSO3_Nop_80026208,s+4);ctx->gpr[3]=s;}
/** 8023088C PSO3_Xor_Lcg5Mask (14 instructions). XOR bytes using the original byte-sized linear generator. */
void port_Xor_Lcg5Mask(CPUState* ctx){u32 p=ctx->gpr[3],seed=(ctx->gpr[5]+0x80)&255;s32 n=ctx->gpr[4];for(s32 i=0;i<n;++i){seed=(seed*5+1)&255;g_w8(ctx,p,g_u8(ctx,p)^seed);++p;}ctx->gpr[3]=p;}
/** 8011FD7C PSO3_Area_Lookup (14 instructions). Return the area's first lookup value or minus one. */
void port_Area_Lookup(CPUState* ctx){u32 id=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);u32 result=guest_call(ctx,PSO3_TableA7d38_GetTriple,id,sp+8)==1?g_u32(ctx,sp+8):0xFFFFFFFFu;port_frame_leave(ctx,0x20);ctx->gpr[3]=result;}
/** 8011491C PSO3_OfflineLosses_Get (14 instructions). Read offline losses from the selected profile when present. */
void port_OfflineLosses_Get(CPUState* ctx){u32 p=guest_call(ctx,PSO3_GetCurrentGameData,ctx->gpr[3]&65535);ctx->gpr[3]=p?g_u16(ctx,p+0x1376):0;}
/* GameData fields (named in readability round 3). */
enum {
    GAMEDATA_OFFLINE_WINS = 0x1374,   /* u16 offline wins in the selected profile */
};

/** 80114954 PSO3_OfflineWins_Get (14 instructions). Read offline wins from the selected profile when present. */
void port_OfflineWins_Get(CPUState* ctx){u32 p=guest_call(ctx,PSO3_GetCurrentGameData,ctx->gpr[3]&65535);ctx->gpr[3]=p?g_u16(ctx,p+GAMEDATA_OFFLINE_WINS):0;}
/** 80250258 PSO3_AeAnim_SetMode_Thunk (14 instructions). Select animation mode zero. */
void port_AeAnim_SetMode_Thunk(CPUState* ctx){guest_call(ctx,PSO3_AeAnim_SetMode_8024F1E4,ctx->gpr[3],0);}
/** 802588C4 PSO3_GetGlobalByte6CC8 (14 instructions). Initialize a packet and publish the current global player byte. */
void port_GetGlobalByte6CC8(CPUState* ctx){u32 s=ctx->gpr[3];guest_call(ctx,PSO3_Object_Set5FromGlobal,s);g_w8(ctx,s,g_u32(ctx,SMALL_DATA(-0x6CC8)));ctx->gpr[3]=s;}
/** 8012DC18 PSO3_TShopGenerator_IsCurrentShopFlagged (15 instructions). Test the selected split-screen shop flag for value one. */
void port_TShopGenerator_IsCurrentShopFlagged(CPUState* ctx){u32 slot=guest_call(ctx,PSO3_SplitScreen_GateValue_8012EA50)&65535;ctx->gpr[3]=g_u32(ctx,G_MEDCENTER_CLEARED_WORDS+slot*4)==1;}
/** 802C92F8 PSO3_TCardPsoText2_SplitLines (15 instructions). Cache nine pointers following consecutive string terminators. */
void port_TCardPsoText2_SplitLines(CPUState* ctx){u32 s=ctx->gpr[3],p=s+PSOTEXT_TEXT;for(u32 i=0;i<9;++i){while(g_u8(ctx,p))++p;g_w32(ctx,s+PSOTEXT_LINES+i*4,++p);}}
/** 8012F098 PSO3_TShopSequence_GetNpcAreaId (15 instructions). Resolve the NPC's split-screen area or return zero. */
void port_TShopSequence_GetNpcAreaId(CPUState* ctx){u32 p=g_u32(ctx,ctx->gpr[3]+SHOPSEQ_NPC);if(p){u32 slot=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,p);ctx->gpr[3]=guest_call(ctx,PSO3_SplitScreen_GateValue_8012EA50,slot)&65535;}else ctx->gpr[3]=0;}
static u32 shop_pad46(CPUState* ctx,u32 s,u32 mask){u32 slot=guest_call(ctx,PSO3_Get3CC,g_u32(ctx,s+SHOPSEQ_NPC));return g_u32(ctx,G_BATTLE_CARD_TABLE+slot*PADENT_STRIDE+PADENT_DIRECTION_BITS)&mask;}
/** 8012F0D4 PSO3_TShopSequence_Pad_Test80 (15 instructions). Read the shop player's direction bit 0x80. */
void port_TShopSequence_Pad_Test80(CPUState* ctx){ctx->gpr[3]=shop_pad46(ctx,ctx->gpr[3],0x80);}
/** 8012F110 PSO3_TShopSequence_Pad_Test40 (15 instructions). Read the shop player's direction bit 0x40. */
void port_TShopSequence_Pad_Test40(CPUState* ctx){ctx->gpr[3]=shop_pad46(ctx,ctx->gpr[3],0x40);}
/** 8012F14C PSO3_TShopSequence_Pad_Test20 (15 instructions). Read the shop player's direction bit 0x20. */
void port_TShopSequence_Pad_Test20(CPUState* ctx){ctx->gpr[3]=shop_pad46(ctx,ctx->gpr[3],0x20);}
/** 8012F188 PSO3_TShopSequence_Pad_Test10 (15 instructions). Read the shop player's direction bit 0x10. */
void port_TShopSequence_Pad_Test10(CPUState* ctx){ctx->gpr[3]=shop_pad46(ctx,ctx->gpr[3],0x10);}
/** 802F96B0 PSO3_Object_InitWithPair (15 instructions). Copy the fixed header and attach both payload words. */
void port_Object_InitWithPair(CPUState* ctx){u32 s=ctx->gpr[3],src=ctx->gpr[4],a=ctx->gpr[5],b=ctx->gpr[6];guest_call(ctx,PSO3_Struct10_CopyWords,s,src,a,b);g_w32(ctx,s+0x10,a);g_w32(ctx,s+0x14,b);}
/* TCCAeObjDeck fields (named in readability round 3). */
enum {
    DECKOBJ_LAYER = 0xB8,   /* Ae layer object that shows the texts */
};

/** 802EB26C PSO3_TCCAeObjDeck_DestroyLayer (16 instructions). Mark the deck's attached layer for deletion and clear its reference. */
void port_TCCAeObjDeck_DestroyLayer(CPUState* ctx){u32 s=ctx->gpr[3],p=g_u32(ctx,s+DECKOBJ_LAYER);ctx->gpr[3]=p;if(p){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,p);g_w32(ctx,s+DECKOBJ_LAYER,0);}}
/** 80296DC8 PSO3_GlobalFlag_TestBool (16 instructions). Convert a positive global-flag result into true. */
void port_GlobalFlag_TestBool(CPUState* ctx){ctx->gpr[3]=(s32)guest_call(ctx,PSO3_GlobalFlag_Test,ctx->gpr[3])>0;}
/** 8012F058 PSO3_Mode_GetScaleForPlayerCount (16 instructions). Select the shop-window scale for the active player count. */
void port_Mode_GetScaleForPlayerCount(CPUState* ctx){u32 mode=guest_call(ctx,PSO3_Mode_StubbedModeFlag);int many=mode==1&&(s32)guest_call(ctx,PSO3_GetGlobal7A98)>2;set_fpr(ctx,1,C46(many?POOL_F0_75:POOL_F1_0_C));}
/** 802E5698 PSO3_Object_PollLoop (17 instructions). Poll the original readiness predicate until ready or the global object disappears. */
void port_Object_PollLoop(CPUState* ctx){for(;;){if(guest_call(ctx,PSO3_Global_Check3c9cZero))break;if(!g_u32(ctx,SMALL_DATA(-0x3C9C)))break;if(guest_call(ctx,PSO3_Global_Check3c9cZero))break;}}
/* TCCAeObjCard fields (named in readability round 3). */
enum {
    CAEOBJCARD_STATE = 0x48,   /* u8 state, 1 = counted card */
    CAEOBJCARD_COUNT = 0x40,   /* s16 card count */
};

/** 802F08FC PSO3_TCCAeObjCard_Increment (17 instructions). Increment an editable card count and mark it changed. */
void port_TCCAeObjCard_Increment(CPUState* ctx){u32 s=ctx->gpr[3];if(g_u8(ctx,s+CAEOBJCARD_STATE)!=1){ctx->gpr[3]=0;return;}g_w16(ctx,s+CAEOBJCARD_COUNT,g_s16(ctx,s+CAEOBJCARD_COUNT)+1);guest_call(ctx,PSO3_Object_Set20One,s);ctx->gpr[3]=1;}
/** 80116CC4 PSO3_Save_StopRumbleAndBegin (17 instructions). Stop rumble and prepare saving only when both profile objects exist. */
void port_Save_StopRumbleAndBegin(CPUState* ctx){guest_call(ctx,PSO3_Pad_StopAllRumble);ctx->gpr[3]=0;if(g_u32(ctx,G_CARD_CHAR_IMAGE)&&g_u32(ctx,G_CARD_FILE_BUF)){guest_call(ctx,PSO3_SaveFile_CryptCRCAndHeaderAndGuild,0);ctx->gpr[3]=1;}}
/** 802E6D6C PSO3_StrTable3c30_GetChecked (18 instructions). Resolve a string through the active table or use the empty fallback. */
void port_StrTable3c30_GetChecked(CPUState* ctx){u32 key=ctx->gpr[3],arg=ctx->gpr[4],table=g_u32(ctx,G_CARD_TEXT_MAN);ctx->gpr[3]=table?guest_call(ctx,PSO3_StrTable3c30_FindOrCreate,table,key,arg):G_STR_NOT_INITIALIZED;}
/** 802EAD90 PSO3_Table26_GetValue (18 instructions). Search the fixed twenty-six-entry signed-ID table. */
void port_Table26_GetValue(CPUState* ctx){s32 id=(s16)ctx->gpr[3];for(u32 i=0;i<26;++i){u32 at=G_SC_DECK_TABLE+i*8;if(g_s16(ctx,at)==id){ctx->gpr[3]=g_u32(ctx,at+4);return;}}ctx->gpr[3]=-1;}
/** 8024EF5C PSO3_LayoutElem_SetKind4 (18 instructions). Attach a layer payload to a found layout element. */
void port_LayoutElem_SetKind4(CPUState* ctx){u32 s=ctx->gpr[3],key=ctx->gpr[4],payload=ctx->gpr[5],flags=ctx->gpr[6],p=guest_call(ctx,PSO3_LayoutElem_Find_8024F0E0,s,key,payload,flags);if(p){g_w16(ctx,p+2,4);g_w32(ctx,p+4,flags);g_w32(ctx,p+8,payload);}}
/* TCCAeObjDeck fields (named in readability round 3). */
enum {
    DECKOBJ_COUNT = 0xAC,   /* s32 number of cards in the deck */
    DECKOBJ_IDS = 0x44,   /* s16 list of card ids */
};

/** 802EAE08 PSO3_Card_CountHistogram (19 instructions). Accumulate card IDs until the declared count or the first invalid entry. */
void port_Card_CountHistogram(CPUState* ctx){u32 s=ctx->gpr[3],out=ctx->gpr[4];for(s32 i=0;i<g_s32(ctx,s+DECKOBJ_COUNT);++i){s32 id=g_s16(ctx,s+DECKOBJ_IDS+i*2);if(id<0||id>0x2F0)break;u32 at=out+id*4;g_w32(ctx,at,g_u32(ctx,at)+1);}}
/** 802F9550 PSO3_Struct54_CopyRows (20 instructions). Copy the record's header, paired rows and trailing words in order. */
void port_Struct54_CopyRows(CPUState* ctx){u32 dst=ctx->gpr[3],src=ctx->gpr[4];g_w32(ctx,dst,g_u32(ctx,src));g_w32(ctx,dst+4,g_u32(ctx,src+4));for(u32 o=8;o<0x48;o+=8){u32 a=g_u32(ctx,src+o),b=g_u32(ctx,src+o+4);g_w32(ctx,dst+o,a);g_w32(ctx,dst+o+4,b);}u32 a=g_u32(ctx,src+0x48),b=g_u32(ctx,src+0x4C);g_w32(ctx,dst+0x48,a);g_w32(ctx,dst+0x4C,b);g_w32(ctx,dst+0x50,g_u32(ctx,src+0x50));}
/** 802C93F8 PSO3_Object_CtorThunk4 (21 instructions). Construct a text object with the signed ID and global owner. */
void port_Object_CtorThunk4(CPUState* ctx){u32 s=ctx->gpr[3],id=ctx->gpr[4];guest_call(ctx,PSO3_TObject_Ctor_80134A60,s,g_u32(ctx,G_SD_TASK_PARENT_5050));g_w32(ctx,s+0x18,0x80480F98);g_w32(ctx,s,g_u32(ctx,G_TCARDPSOTEXT2_CLASS_PTR));g_w32(ctx,s+0x1C,(u32)(s32)(s16)id);ctx->gpr[3]=s;}
/** 802EA8A0 PSO3_Status_GetRatingDisplay (22 instructions). Select cached online rating or derive the offline loss rating. */
void port_Status_GetRatingDisplay(CPUState* ctx){u32 s=ctx->gpr[3];if(guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==15){ctx->gpr[3]=g_u32(ctx,s+STATUS_ONLINE_RATING);return;}u32 p=guest_call(ctx,PSO3_GetBattleStats,g_u32(ctx,s+STATUS_PLAYER_ID));ctx->gpr[3]=p?guest_call(ctx,PSO3_LossRating_GetDisplay,p):0;}
/* TCCAeObjCardBase fields (named in readability round 3). */
enum {
    CARDBASE_VTABLE = 0x18,   /* u32 vtable pointer */
};

/** 802F0438 PSO3_TCCAeObjCardBase_Dtor (22 instructions). Destroy the card base and optionally release its allocation. */
void port_TCCAeObjCardBase_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],del=ctx->gpr[4];if(s){g_w32(ctx,s+CARDBASE_VTABLE,VTABLE_TCCAeObjCardBase);guest_call(ctx,PSO3_TObject_Dtor,s,0);if((s16)del>0)guest_call(ctx,PSO3_Heap_Free,s);}ctx->gpr[3]=s;}
/* TCCAeObjCard fields (named in readability round 3). */
enum {
    CAEOBJCARD_VTABLE = 0x18,   /* u32 vtable pointer */
};

/** 802F143C PSO3_TCCAeObjCard_Dtor (22 instructions). Destroy the derived card through its base and optionally free it. */
void port_TCCAeObjCard_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],del=ctx->gpr[4];if(s){g_w32(ctx,s+CAEOBJCARD_VTABLE,VTABLE_TCCAeObjCard);guest_call(ctx,PSO3_TCCAeObjCardBase_Dtor,s,0);if((s16)del>0)guest_call(ctx,PSO3_Heap_Free,s);}ctx->gpr[3]=s;}
/** 802C93A0 PSO3_TAnonVt18480f98_Dtor (22 instructions). Destroy the text object's base and conditionally free storage. */
void port_TAnonVt18480f98_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],del=ctx->gpr[4];if(s){g_w32(ctx,s+0x18,0x80480F98);guest_call(ctx,PSO3_TObject_Dtor,s,0);if((s16)del>0)guest_call(ctx,PSO3_Heap_Free,s);}ctx->gpr[3]=s;}
/* TWaitThenFlag fields (named in readability round 3). */
enum {
    TWAITTHENFLAG_VTABLE = 0x18,   /* u32 vtable pointer */
};

/** 80295028 PSO3_TWaitThenFlag_Dtor (22 instructions). Destroy the wait object's base and conditionally free storage. */
void port_TWaitThenFlag_Dtor(CPUState* ctx){u32 s=ctx->gpr[3],del=ctx->gpr[4];if(s){g_w32(ctx,s+TWAITTHENFLAG_VTABLE,G_TWAITTHENFLAG_VTABLE);guest_call(ctx,PSO3_TObject_Dtor,s,0);if((s16)del>0)guest_call(ctx,PSO3_Heap_Free,s);}ctx->gpr[3]=s;}

/* Size the preview window to the entry text (+padding), then centre its position with fma (x = 0.5*w + x, rounded by 0x8038473C). */
static void shortcut_size46(CPUState* ctx,u32 entry,u32 sp){
 float w=(float)(C46(POOL_F8_0)+g_f32(ctx,entry+WENTRY_WIDTH));w=(float)(C46(POOL_F0_1)+w);
 float h=(float)(C46(POOL_F20_0)+g_f32(ctx,entry+WENTRY_HEIGHT));h=(float)(C46(POOL_F3_0)+h);
 write_f32(ctx,sp+12,w);write_f32(ctx,sp+16,h);
 set_fpr(ctx,1,fma46(ctx,C46(POOL_F0_5),w,g_f32(ctx,sp+20),1,1,1));guest_call(ctx,0x8038473C);write_f32(ctx,sp+20,ctx->fpr[1]);
 set_fpr(ctx,1,fma46(ctx,C46(POOL_F0_5),g_f32(ctx,sp+16),g_f32(ctx,sp+24),1,1,1));guest_call(ctx,0x8038473C);write_f32(ctx,sp+24,ctx->fpr[1]);
}
/* Set the entry's icon rectangle from a 2-float record (scale x, y). */
static void shortcut_rect46(CPUState* ctx,u32 entry,u32 record){set_fpr(ctx,1,g_f32(ctx,record));set_fpr(ctx,2,g_f32(ctx,record+4));guest_call(ctx,PSO3_TWindowPart_SetScaledRect,entry);}
/* Set the entry's text to text group 2 string `id`. */
static void shortcut_text46(CPUState* ctx,u32 entry,u32 id){u32 text=guest_call(ctx,PSO3_Text_GetGroup2,id);guest_call(ctx,PSO3_WEntry_SetText,entry,text,0);}

/** 80173B60 PSO3_TWindowShortCut_SetupEntries (292 instructions). Populate shortcut labels/icons and size the text, phrase or symbol preview window for its payload type. Payload kind: 1 free text, 2 word-select phrase, 3 chat symbol, 4 plain text id. */
void port_TWindowShortCut_SetupEntries(CPUState* ctx){
 u32 s=ctx->gpr[3],id=ctx->gpr[4],payload=ctx->gpr[5],sp=port_frame_enter(ctx,0x50);
 /* Fetch the eight window entries, then fill labels and icons. */
 const u32 indices[]={0,2,3,4,6,7,8,10};u32 entry[8];for(u32 i=0;i<8;++i)entry[i]=guest_call(ctx,PSO3_TWindowBase_GetEntry,s,indices[i]);
 u32 kind=g_u32(ctx,payload);shortcut_text46(ctx,entry[0],0xE8);
 guest_call(ctx,PSO3_GameData_TestFlags10ViaThunk,id,sp+9,sp+8,(u32)g_s16(ctx,s+SHORTCUT_PLAYER));
 /* Icon entry 1 is hidden when the first icon id is 0x35 (none). */
 if(g_u8(ctx,sp+9)!=0x35){u32 record=guest_call(ctx,PSO3_Table_GetRecord8D_80160668,g_u8(ctx,sp+9));guest_call(ctx,PSO3_WinFlags2_Clear2,entry[1]);shortcut_rect46(ctx,entry[1],record);}
 else guest_call(ctx,PSO3_WinFlags2_Set2,entry[1]);
 /* Second icon, then the labels for the shortcut and payload kind. */
 u32 record=guest_call(ctx,PSO3_Table_GetRecord8D_80160668,g_u8(ctx,sp+8));shortcut_rect46(ctx,entry[2],record);
 shortcut_text46(ctx,entry[3],0xE9);shortcut_text46(ctx,entry[5],kind+0xE3);
 record=guest_call(ctx,PSO3_Table_GetRecord8D_80160668,g_u8(ctx,GUEST_R2-0x5AA4+kind-1));shortcut_rect46(ctx,entry[4],record);
 /* Default preview window position. */
 write_f32(ctx,sp+20,C46(POOL_F211_0));write_f32(ctx,sp+24,C46(POOL_F380_0));shortcut_text46(ctx,entry[6],0x64);
 /* Size and create the preview window by payload type. */
 if(kind==1){
  u32 text=guest_call(ctx,PSO3_Stub_Nop_FV,payload+4);guest_call(ctx,PSO3_WEntry_SetText,entry[7],text,0);
  set_fpr(ctx,1,C46(POOL_F200_0));guest_call(ctx,PSO3_TWindowText_MeasureWrap,entry[7]);guest_call(ctx,PSO3_WinFlags2_Set2,entry[7]);shortcut_size46(ctx,entry[7],sp);
  g_w32(ctx,s+SHORTCUT_PREVIEW_WIN,guest_call(ctx,PSO3_TWindowMessageQuest_New,sp+20,sp+12));guest_call(ctx,PSO3_TWindow_AddLineToEntry,g_u32(ctx,s+SHORTCUT_PREVIEW_WIN),text,0x402);
  set_fpr(ctx,1,C46(POOL_F30800_0));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,g_u32(ctx,s+SHORTCUT_PREVIEW_WIN));
 }else if(kind==2){
  u32 buf=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_WordSelect_BuildPhraseDispatch,payload+4,buf,g_u32(ctx,G_GAME_HUD_SEAT)&65535);
  buf=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_WEntry_SetText,entry[7],buf,0);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,entry[7]);guest_call(ctx,PSO3_WinFlags2_Set2,entry[7]);shortcut_size46(ctx,entry[7],sp);
  g_w32(ctx,s+SHORTCUT_PREVIEW_WIN,guest_call(ctx,PSO3_TWindowMessageQuest_New,sp+20,sp+12));buf=guest_call(ctx,PSO3_StrBuf_GetBase);guest_call(ctx,PSO3_TWindow_AddLineToEntry,g_u32(ctx,s+SHORTCUT_PREVIEW_WIN),buf,2);
  set_fpr(ctx,1,C46(POOL_F30800_0));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,g_u32(ctx,s+SHORTCUT_PREVIEW_WIN));
 }else if(kind==3){
  u32 symbol=guest_call(ctx,PSO3_GameData_GetEntry58ViaThunk3,payload+4),text=guest_call(ctx,PSO3_Text_GetGroup2_Thunk,symbol);guest_call(ctx,PSO3_WEntry_SetText,entry[7],text,0);
  float w=C46(POOL_F203_0),h=C46(POOL_F78_0);double x=fma46(ctx,C46(POOL_F0_5),w,g_f32(ctx,sp+20),1,1,1),y=fma46(ctx,C46(POOL_F0_5),h,g_f32(ctx,sp+24),1,1,1);
  write_f32(ctx,sp+12,w);write_f32(ctx,sp+16,h);write_f32(ctx,sp+20,x);write_f32(ctx,sp+24,y);
  u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x6C);if(p)p=guest_call(ctx,PSO3_TWindowChatSymbol_Ctor,p,sp+20,sp+12);g_w32(ctx,s+SHORTCUT_SYMBOL_WIN,p);
  guest_call(ctx,PSO3_TWindowPart_ClearLineTaskAndSetRect_Thunk,g_u32(ctx,s+SHORTCUT_SYMBOL_WIN),symbol);set_fpr(ctx,1,C46(POOL_F30800_0));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,g_u32(ctx,s+SHORTCUT_SYMBOL_WIN));
 }else if(kind==4){
  u32 text=guest_call(ctx,PSO3_Text_GetGroup2ViaThunk,g_u32(ctx,payload+4));guest_call(ctx,PSO3_WEntry_SetText,entry[7],text,0);guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault,entry[7]);guest_call(ctx,PSO3_WinFlags2_Clear2,entry[7]);shortcut_size46(ctx,entry[7],sp);
 }
 port_frame_leave(ctx,0x50);
}
