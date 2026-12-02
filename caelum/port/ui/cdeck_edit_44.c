/* Batch44: scroll/number/word-select windows, card glyphs and targeting. */
#include "port.h"
#include <math.h>
#define C44(off) g_f32(ctx,GUEST_R2-(off))
#define C44_F32_7_5 0x5F34   /* f32 7.5: counter threshold before the child object is processed */
#define C44_F32_20_0 0x4DE0  /* f32 20.0: scroll-offset step per row */
#define C44_F32_0_0 0x4C58   /* f32 0.0: scroll offset reset */
/* Window object fields shared by the input-number and scroll-list windows. */
enum{
 WINDOW_SENDER_ID=0x20,   /* s16 id resolved to the pad slot */
 WINDOW_FLAGS=0x30,
 WINDOW_COUNT=0x60,       /* number-window animation counter (sign-flipped for int->float) */
 WINDOW_INPUT_FLAGS=0x64, /* u16 */
 WINDOW_CHILD=0x74
};
enum{
 SCROLL_PAD=0x64,         /* pad record scanned for row repeats */
 SCROLL_SELECTED=0x6C,    /* selected row index */
 SCROLL_TOP_ROW=0x70,     /* first visible row */
 SCROLL_ROW_COUNT=0x78,
 SCROLL_OFFSET=0x8C       /* f32 animated scroll offset */
};
#define C44_GLYPH_ZERO 0x4210              /* f32 0.0 */
#define C44_GLYPH_HALF 0x420C              /* f32 0.5 */
#define C44_GLYPH_ONE 0x4208               /* f32 1.0 */
#define C44_GLYPH_255 0x4204               /* f32 255.0: colour channel scale */
#define C44_GLYPH_ADVANCE_F9 0x41F0        /* f32 4.0: fallback glyph advance for card 0xF9 */
#define C44_GLYPH_ADVANCE_DEFAULT 0x41E8   /* f32 11.0: fallback glyph advance for other cards */
#define C44_STRIPE_HALF 0x4C5C             /* f32 0.5 */
#define C44_STRIPE_UV_SCALE 0x4DE8         /* f32 0.00390625 (1/256): texel to UV */
#define C44_STRIPE_U0_A 0x4DC0             /* f32 200.0: first stripe texel row */
#define C44_STRIPE_U0_B 0x4DBC             /* f32 220.0: alternate stripe texel row */
#define C44_F32_0_1 0x4C54                 /* f32 0.1: depth divisor */
#define C44_RAIL_ZERO 0x4CB0               /* f32 0.0 */
#define C44_RAIL_HALF 0x4CAC               /* f32 0.5 */
#define C44_RAIL_CAP_DIV 0x4CA8            /* f32 3.0: cap width = rail length / 3 when short */
#define C44_RAIL_CAP_MAX 0x4CA4            /* f32 16.0: cap width of a long rail */
#define C44_RAIL_SHORT_LIMIT 0x4DD8        /* f32 16.0: rails shorter than this use the divided cap */
#define C44_RAIL_X_SPAN 0x4DDC             /* f32 18.0: rail width */
#define C44_RAIL_X_HALF_SPAN 0x4DC8        /* f32 14.0 */
#define C44_RAIL_DEPTH_DIV 0x4CA0          /* f32 0.1: depth divisor */
#define C44_RAIL_INSET 0x4D34              /* f32 2.0: end-cap inset */
#define C44_RAIL_SPAN_B 0x4C9C             /* f32 14.0: inner end-cap span */
#define C44_RAIL_MIN_THUMB 0x4C98          /* f32 2.0: minimum scrollbar thumb size */
#define C44_F32_6_0_A 0x4DAC               /* f32 6.0: word window y */
#define C44_F32_50_0 0x4D5C                /* f32 50.0 */
#define C44_F32_290_0_A 0x4D58             /* f32 290.0 */
#define C44_F32_M20_0 0x4DA0               /* f32 -20.0 */
#define C44_F32_168_0 0x4D54               /* f32 168.0 */
#define C44_F32_370_0 0x4D50               /* f32 370.0 */
#define C44_F32_290_0_B 0x4D4C             /* f32 290.0 */
#define C44_F32_680_0 0x4D9C               /* f32 680.0 */
#define C44_F32_166_0 0x4D48               /* f32 166.0 */
#define C44_F32_70_0 0x4D30                /* f32 70.0 */
#define C44_F32_430_0 0x4D2C               /* f32 430.0 */
#define C44_F32_480_0 0x4D98               /* f32 480.0 */
#define C44_F32_120_0 0x4D28               /* f32 120.0 */
#define C44_F32_30_0_A 0x4D10              /* f32 30.0 */
#define C44_F32_204_0 0x4D0C               /* f32 204.0 */
#define C44_F32_30_0_B 0x4D08              /* f32 30.0 */
#define C44_F32_2_0 0x4C48                 /* f32 2.0 */
#define C44_F32_1_0_A 0x5D10               /* f32 1.0: hit threshold */
#define C44_F32_18_0_A 0x5D5C              /* f32 18.0 */
#define C44_F32_18_0_B 0x5E70              /* f32 18.0 */
#define C44_F32_0_0_A 0x5C10               /* f32 0.0 */
#define C44_F32_20_0_B 0x5C0C              /* f32 20.0 */
#define C44_F32_6_0_B 0x5C08               /* f32 6.0 */
#define C44_F32_1_0_B 0x6280               /* f32 1.0 */
#define C44_F32_7_5_B 0x6278               /* f32 7.5 */
#define C44_F32_5_0 0x6248                 /* f32 5.0 */
#define C44_F32_100_0 0x6244               /* f32 100.0 */
#define C44_F32_0_0_B 0x5D80               /* f32 0.0 */
#define C44_F32_0_0_C 0x5C90               /* f32 0.0 */
#define C44_F32_8_0 0x5C84                 /* f32 8.0 */
#define C44_F32_6_0_C 0x5F70               /* f32 6.0 */
/* Object header shared by all TObject-derived objects. */
enum{ TOBJ_VTABLE=0x18 };
enum{ WINDOW_PARTS=0x24 /* TWindowBase: window parts block */, SCROLLLIST_ROW_COUNT=0x80, SCROLLLIST_ID_TABLE=0x84, DDWORD_TARGET=0x1C, WORDSEL_INDEX=0x20, WDD_CHILDREN=0x28, WDD_FLAGS=0x94, WORDSEL_HL_LAST=0x9C, WORDSEL_HL_MODE=0x98, WORDSEL_SELECTED=0xFC, WDD_MODE=0xA8, DD_TARGET=0xA4, WORDSEL_TEMPLATE_B=0x8C /* template index of the dimmed word window (-1 until set) */ };
/* Collision part list (a, b): array pointer at +0, count, origin, yaw. */
enum{
 COLL_LIST_COUNT=4,
 COLL_LIST_ORIGIN=8,      /* vec3 */
 COLL_LIST_YAW=0x14,
 COLL_PART_STRIDE=0x2C,
 COLL_PART_RADIUS=0xC,    /* f32 */
 COLL_PART_SHAPE=0x14,    /* s32: 1 = box, else sphere */
 COLL_PART_FLAGS=0x18,
 COLL_PART_WORLDPOS=0x1C  /* vec3 written by the transform */
};
/* Stack slots of port_Collision_PartListsIntersect (the A/B pair suffix says which list). */
enum{
 CPL_CENTER_A=0xCC, CPL_OFFSET_A=0xB4, CPL_CENTER_B=0xC0, CPL_OFFSET_B=0xA8,
 CPL_ORIGIN_A_BB=0x5C, CPL_CORNERS_A_BB=0x1F8, CPL_ORIGIN_B_BB=0x50, CPL_CORNERS_B_BB=0x198,
 CPL_ORIGIN_A_BS=0x44, CPL_CORNERS_A_BS=0x138, CPL_ORIGIN_B_BS=0x38, CPL_SPHERE_B_BS=0x98,
 CPL_ORIGIN_A_SB=0x2C, CPL_SPHERE_A_SB=0x88, CPL_ORIGIN_B_SB=0x20, CPL_CORNERS_B_SB=0xD8,
 CPL_ORIGIN_A_SS=0x14, CPL_SPHERE_A_SS=0x78, CPL_ORIGIN_B_SS=8, CPL_SPHERE_B_SS=0x68
};
/* Lock-on cursor, its target object and the nearest-target record. */
enum{
 LOCK_BEST_DIST=0x18,     /* f32 smallest accepted distance (squared) */
 LOCK_POS=0x1C,           /* vec3 cursor position */
 LOCK_RADIUS=0x28,        /* f32 */
 LOCK_ORBIT_COS=0x2C,     /* f32 cosine threshold of the orbit test (Obj_ComputeOrbitOffset f1) */
 LOCK_FACING_COS=0x30,    /* f32 cosine threshold of the facing test (Obj_ComputeFacingAngle f1) */
 LOCK_CONE_RADIUS=0x3C,   /* f32 radius of both cone tests (f2) */
 FIELDOBJ_POS_X=0x38,     /* player: field object position (x, y, z) */
 LOCK_LIST=0x40,          /* bounded list of accepted targets */
 TARGET_FLAGS=0x30,
 TARGET_PARTS=0xA4,       /* -> array of collision parts */
 TARGET_PART_COUNT=0xA8,
 PLAYER_FACING=0x60,
 NEAREST_PART=0,          /* u32 part index */
 NEAREST_ID=6,            /* u16 object id */
 NEAREST_DIST=0xC         /* f32 */
};
/* Word Select window (TWindowDD). */
enum{
 WORDSEL_LIST_A=0x24,     /* 8 word-window slots */
 WORDSEL_LIST_B=0x44,     /* 8 word-window slots */
 WORDSEL_STR_FIELDS=0x64, /* 6 string-field slots */
 WORDSEL_TITLE=0x6C,
 WORDSEL_PREVIEW=0x70,
 WORDSEL_SCROLLBAR=0x7C,
 WORDSEL_ENTRY_BASE=0x80,
 WORDSEL_TEMPLATE=0x88,   /* sentence template index */
 WORDSEL_NO_ENEMY_SET=0xA0,
 WORDSEL_SENTENCE=0xC0,
 WORDSEL_SENTENCE_A=0xC4,
 WORDSEL_SENTENCE_B=0xE0
};
/* Stack slots of port_TWindowDD_Ctor: a position pair and a size pair handed to NewStringField. */
enum{ WSC_SIZE_W=8, WSC_SIZE_H=0xC, WSC_POS_X=0x10, WSC_POS_Y=0x14, WSC_FIXED_TMP=0x18 };
/* Card text glyph drawing. */
enum{
 CDRAW_RECTS=4, CDRAW_RECT_STRIDE=0x3C, CDRAW_RECT_W=8, CDRAW_RECT_H=0xC,
 CDRAW_Z=0xC, CDRAW_FLAGS=0x10, CDRAW_ALPHA=0x14, CDRAW_RED=0x18, CDRAW_GREEN=0x1C, CDRAW_BLUE=0x20,
 CDRAW_GLYPH_H=0x18, CDRAW_GLYPH_W=0x1C,   /* stack: size of the glyph just measured */
 CDRAW_PEN_X=0x20, CDRAW_PEN_Y=0x24, CDRAW_PEN_Z=0x28,
 CDRAW_STATE=0x2C, CDRAW_GLYPHS=0x40,      /* stack: Vec4i draw state, decoded glyph ids */
 CDRAW_FIXED_A=0x250, CDRAW_FIXED_R=0x258, CDRAW_FIXED_G=0x248, CDRAW_FIXED_B=0x240
};
/* Scroll-list window fields used while drawing, and draw-params fields. */
enum{
 SBAR_LEFT=0x44, SBAR_WIDTH=0x4C, SBAR_TRACK=0x64 /* f32 factor applied to the track length */, SBAR_LIMIT=0x68, SBAR_VISIBLE=0x6C /* f32 visible fraction */, SBAR_POS=0x70 /* f32 thumb position fraction */,
 SCROLL_TOP=0x48, SCROLL_HEIGHT=0x50, SCROLL_DEPTH=0x58, SCROLL_STYLE=0x68, SCROLL_VISIBLE_ROWS=0x7C,
 DRAWP_SCALE_X=0x28, DRAWP_SCALE_Y=0x2C, DRAWP_SKIP=0x30
};
/* Vertex rows of the stripe/rail quads: 0x18 bytes per vertex, two vertices per 0x30 pair. */
enum{ RS_PAIR=0x30, RS_VERT=0x18, RS_Y=4, RS_Y1=0x1C, RS_U=0xC, RS_V=0x10, RS_V1=0x28 };
/* Misc windows and decks of the one-line ports. */
enum{
 DECKEDIT_BATTLE_RESULT=0x3C, DECKEDIT_SELECTED=0x61C, DECKEDIT_SUBSTATE=0x630, DECKEDIT_FLAGS=0x2558,
 ADJDECK_WINDOW=0x66C, ADJDECK_STATE=0x674,
 UIW_VTABLE=8, SNDFX_HANDLE=0x20, SNDFX_WANT=0x64, SNDFX_SENT=0x68, KBDW_FLAGS=0x64, SCROLLBAR_HEIGHT=0x3C, MENULAYOUT_SCROLLBAR=0x88,
 PAIRTEXT_TEXT_A=0x20, PAIRTEXT_TEXT_B=0x24
};
static void set_fpr(CPUState* ctx,int r,double v){ctx->fpr[r]=v;ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 at,double v){union{f32 f;u32 u;}x={(f32)v};g_w32(ctx,at,x.u);}
static f32 cv44(CPUState* ctx,u32 at,u32 low,u32 bias){
 union{u64 u;f64 d;}x={((u64)0x43300000u<<32)|low},b={((u64)g_u32(ctx,bias)<<32)|g_u32(ctx,bias+4)};
 g_w32(ctx,at,0x43300000u);g_w32(ctx,at+4,low);return (f32)(x.d-b.d);
}
static u32 trunc44(CPUState* ctx,u32 at,f32 v){u64 bits;union{f64 d;u64 u;}x={v};if(ppc_fctiw(ctx,v,true,&bits))x.u=bits;g_w32(ctx,at,(u32)(x.u>>32));g_w32(ctx,at+4,(u32)x.u);return (u32)x.u;}
static void copy44(CPUState* ctx,u32 dst,u32 src,u32 bytes){for(u32 i=0;i<bytes;i+=4)g_w32(ctx,dst+i,g_u32(ctx,src+i));}
/** 800B1CCC PSO3_Collision_PartListsIntersect (218 instructions). Transform compatible collision parts and return the first intersecting part of the second list.
 * For every pair of parts whose flags are compatible, both parts are rotated by their list yaw and moved to world space (their world position is
 * stored back in the part), then tested box/box, box/sphere, sphere/box or sphere/sphere. Returns the part of list b that was hit, or 0. */
void port_Collision_PartListsIntersect(CPUState* ctx){
 u32 a=ctx->gpr[3],b=ctx->gpr[4],sp=port_frame_enter(ctx,0x290),result=0;
 /* Part counts of the two lists (the first part-array pointers are re-read each time). */
 s32 na=g_s32(ctx,a+COLL_LIST_COUNT),nb=g_s32(ctx,b+COLL_LIST_COUNT);
 for(s32 i=0;i<na;++i){
 /* Transform part i of list a: origin + part offset rotated by the list yaw, stored as its world position. */
  u32 pa=g_u32(ctx,a)+(u32)i*COLL_PART_STRIDE,flags=g_u32(ctx,pa+COLL_PART_FLAGS);
  guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+CPL_CENTER_A,a+COLL_LIST_ORIGIN);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+CPL_OFFSET_A,pa);
  u32 ra=g_u32(ctx,a+COLL_LIST_YAW);guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,G_NJ_ENVMAP_MATRIX);guest_call(ctx,PSO3_Nj_RotateY_80387898,0,ra);
  guest_call(ctx,PSO3_Nj_CalcVectorCur_80388018,sp+CPL_OFFSET_A,sp+CPL_OFFSET_A);guest_call(ctx,PSO3_Nj_PopMatrix_80388200);
  guest_call(ctx,PSO3_Nj_Vec3_Add_80386F6C,sp+CPL_CENTER_A,sp+CPL_OFFSET_A);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,pa+COLL_PART_WORLDPOS,sp+CPL_CENTER_A);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+CPL_CENTER_A,a+COLL_LIST_ORIGIN);
  for(s32 j=0;j<nb;++j){
 /* Only parts with compatible flags can collide; transform part j of list b the same way. */
   u32 pb=g_u32(ctx,b)+(u32)j*COLL_PART_STRIDE;if(!guest_call(ctx,PSO3_Flags_AreCompatible,flags,g_u32(ctx,pb+COLL_PART_FLAGS)))continue;
   guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+CPL_CENTER_B,b+COLL_LIST_ORIGIN);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+CPL_OFFSET_B,pb);
   u32 rb=g_u32(ctx,b+COLL_LIST_YAW);guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,G_NJ_ENVMAP_MATRIX);guest_call(ctx,PSO3_Nj_RotateY_80387898,0,rb);
   guest_call(ctx,PSO3_Nj_CalcVectorCur_80388018,sp+CPL_OFFSET_B,sp+CPL_OFFSET_B);guest_call(ctx,PSO3_Nj_PopMatrix_80388200);
   guest_call(ctx,PSO3_Nj_Vec3_Add_80386F6C,sp+CPL_CENTER_B,sp+CPL_OFFSET_B);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,pb+COLL_PART_WORLDPOS,sp+CPL_CENTER_B);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+CPL_CENTER_B,b+COLL_LIST_ORIGIN);
 /* Shape dispatch: shape 1 = box (8 corners are built), otherwise a sphere; four routines cover the four pairings. */
   u32 hit;
   /* a is a box. */
   if(g_s32(ctx,pa+COLL_PART_SHAPE)==1){
    if(g_s32(ctx,pb+COLL_PART_SHAPE)==1){
     copy44(ctx,sp+CPL_ORIGIN_A_BB,sp+CPL_CENTER_A,12);guest_call(ctx,PSO3_CollisionPart_BuildBoxCorners,sp+CPL_ORIGIN_A_BB,ra,pa,sp+CPL_CORNERS_A_BB);
     copy44(ctx,sp+CPL_ORIGIN_B_BB,sp+CPL_CENTER_B,12);guest_call(ctx,PSO3_CollisionPart_BuildBoxCorners,sp+CPL_ORIGIN_B_BB,rb,pb,sp+CPL_CORNERS_B_BB);
     hit=guest_call(ctx,0x8038F6E8,sp+CPL_CORNERS_A_BB,sp+CPL_CORNERS_B_BB);
    }else{
     copy44(ctx,sp+CPL_ORIGIN_A_BS,sp+CPL_CENTER_A,12);guest_call(ctx,PSO3_CollisionPart_BuildBoxCorners,sp+CPL_ORIGIN_A_BS,ra,pa,sp+CPL_CORNERS_A_BS);
     copy44(ctx,sp+CPL_ORIGIN_B_BS,sp+CPL_CENTER_B,12);guest_call(ctx,PSO3_Vec3_Copy_ThunkD,sp+CPL_ORIGIN_B_BS,pb,sp+CPL_SPHERE_B_BS);
     hit=guest_call(ctx,0x8038F940,sp+CPL_CORNERS_A_BS,sp+CPL_SPHERE_B_BS);
    }
   /* a is a sphere, b is a box. */
   }else if(g_s32(ctx,pb+COLL_PART_SHAPE)==1){
    copy44(ctx,sp+CPL_ORIGIN_A_SB,sp+CPL_CENTER_A,12);guest_call(ctx,PSO3_Vec3_Copy_ThunkD,sp+CPL_ORIGIN_A_SB,pa,sp+CPL_SPHERE_A_SB);
    copy44(ctx,sp+CPL_ORIGIN_B_SB,sp+CPL_CENTER_B,12);guest_call(ctx,PSO3_CollisionPart_BuildBoxCorners,sp+CPL_ORIGIN_B_SB,rb,pb,sp+CPL_CORNERS_B_SB);
    hit=guest_call(ctx,0x8038F940,sp+CPL_CORNERS_B_SB,sp+CPL_SPHERE_A_SB);
   /* Both are spheres. */
   }else{
    copy44(ctx,sp+CPL_ORIGIN_A_SS,sp+CPL_CENTER_A,12);guest_call(ctx,PSO3_Vec3_Copy_ThunkD,sp+CPL_ORIGIN_A_SS,pa,sp+CPL_SPHERE_A_SS);
    copy44(ctx,sp+CPL_ORIGIN_B_SS,sp+CPL_CENTER_B,12);guest_call(ctx,PSO3_Vec3_Copy_ThunkD,sp+CPL_ORIGIN_B_SS,pb,sp+CPL_SPHERE_B_SS);
    hit=guest_call(ctx,0x80390078,sp+CPL_SPHERE_A_SS,sp+CPL_SPHERE_B_SS);
   }
   /* First hit wins: return the part of list b. */
   if(hit){result=pb;goto done;}
  }
 }
done:ctx->gpr[3]=result;port_frame_leave(ctx,0x290);
}
/** 8015D98C PSO3_TWindowInputNumber_Update (221 instructions). Process ordered digit and cursor repeats, confirm/cancel input, and number-window animation. */
void port_TWindowInputNumber_Update(CPUState* ctx){
 /* Resolve this window's pad slot. */
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),slot=guest_call(ctx,PSO3_Chat_ResolveSenderId,(u32)g_s16(ctx,self+WINDOW_SENDER_ID));
 /* Park the animation counter at 0x01000000 unless flag 2 is set. */
 if(!(g_u32(ctx,self+WINDOW_FLAGS)&2))g_w32(ctx,self+WINDOW_COUNT,0x01000000);
 if(!guest_call(ctx,PSO3_Object_Get64HalfBit0,self)&&!(g_u16(ctx,self+WINDOW_INPUT_FLAGS)&0x40)&&
    ((g_u16(ctx,self+WINDOW_INPUT_FLAGS)&0x100)||!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk))&&guest_call(ctx,PSO3_TWindow_IsIdleAndNotFlag4,self)){
  u32 pad=G_PAD_STATE+slot*0x50,repeat=(g_u16(ctx,self+WINDOW_INPUT_FLAGS)&0x10)?PSO3_Pad_IsPressedRepeat:PSO3_Pad_IsPressedRepeatWithStick;
  const u32 masks[]={0x04000010,0x08000020,0x10000040,0x20000080};
  const u32 local[]={0x10,0x20,0x40,0x80},actions[]={PSO3_TWindowInputNumber_IncrementDigit,PSO3_TWindowInputNumber_DecrementDigit,PSO3_TWindowInputNumber_CursorRight,PSO3_TWindowInputNumber_CursorLeft};
  for(u32 i=0;i<4;++i)if(guest_call(ctx,repeat,pad,masks[i],6,1)||guest_call(ctx,PSO3_TWindowInputNumber_Pad_PressedRepeat,self,local[i]))guest_call(ctx,actions[i],self);
  if(guest_call(ctx,PSO3_Pad_IsPressed,pad,4)||guest_call(ctx,PSO3_TWindowInputNumber_Pad_Pressed,self,4))guest_call(ctx,PSO3_TWindowInputNumber_OnConfirm,self);
  if(guest_call(ctx,PSO3_Pad_IsPressed,pad,2)||guest_call(ctx,PSO3_TWindowInputNumber_Pad_Pressed,self,2))guest_call(ctx,PSO3_TWindowInputNumber_OnCancel,self);
 }
 /* Once the counter reaches the threshold, let the child object process. */
 u32 child=g_u32(ctx,self+WINDOW_CHILD);if(child){
  f32 count=cv44(ctx,sp+8,g_u32(ctx,self+WINDOW_COUNT)^0x80000000u,G_I2D_MAGIC_S_INPUTNUMBER);set_fpr(ctx,1,count);
  if(count>=C44(C44_F32_7_5))guest_call(ctx,PSO3_Object_ProcessQ,child);
 }
 /* Base window update, rect animation and part drawing. */
 guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_Window_AnimateRectStep,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);port_frame_leave(ctx,0x20);
}
/** 8009B454 PSO3_LockOnCursor_FindTarget (222 instructions). Filter target parts by scene, flags, distance and facing, maintaining the bounded target list.
 * self = lock-on cursor, target = candidate object, player = the locking player, nearest = record of the closest part seen so far (index, id, distance).
 * Returns 1 when at least one part of the target was accepted into the cursor list. */
void port_LockOnCursor_FindTarget(CPUState* ctx){
 u32 self=ctx->gpr[3],target=ctx->gpr[4],player=ctx->gpr[5],nearest=ctx->gpr[6],chosen=0,result=0;
 /* Reject: no player, or target is the player itself (same object id). */
 if(!player)goto done;
 u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,target)&0xFFFF;if((guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,player)&0xFFFF)==id)goto done;
 /* Outside challenge/battle rules, reject targets that belong to another scene. */
 if(!guest_call(ctx,PSO3_TObjPlayer_IsChallengeOrBattleRules)){
  s32 scene=(s16)guest_call(ctx,PSO3_Obj_GetIdForScene,target);
  if((s16)guest_call(ctx,PSO3_Obj_GetIdForScene,player)!=scene&&(g_u32(ctx,target+TARGET_FLAGS)&0x60000000)==0x20000000&&scene!=-1)goto done;
 }
 /* Reject when the player flags forbid targeting, or the target is missing or dead. */
 if(guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,player,0xA00)||!target||!guest_call(ctx,PSO3_TObject_IsAliveChain_8013453C,target))goto done;
 /* The cursor demands some target flags and forbids others. */
 u32 mask=guest_call(ctx,PSO3_Object_Get10C,self);if(!guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,target,mask))goto done;
 mask=guest_call(ctx,PSO3_Object_Get14E,self);if(guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,target,mask))goto done;
 /* Test each part of the target. */
 u32 facing=g_u32(ctx,player+PLAYER_FACING);
 for(s32 i=0;i<g_s32(ctx,target+TARGET_PART_COUNT);++i){
 /* Clear the temporary part flag, then let the target recompute it for this player. */
  u32 part=g_u32(ctx,target+TARGET_PARTS)+(u32)i*COLL_PART_STRIDE;if(!part)continue;
  g_w32(ctx,part+COLL_PART_FLAGS,g_u32(ctx,part+COLL_PART_FLAGS)&~0x10000000u);
  u32 player_id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,player);guest_call(ctx,PSO3_Flags_AndNot_Thunk16,target,(u32)i,player_id);
 /* Part must be enabled and match the cursor part masks. */
  if(!(g_u32(ctx,part+COLL_PART_FLAGS)&1))continue;
  mask=guest_call(ctx,PSO3_Object_Get8C,self);if(!(g_u32(ctx,part+COLL_PART_FLAGS)&mask))continue;
  mask=guest_call(ctx,PSO3_Object_GetCD,self);if(g_u32(ctx,part+COLL_PART_FLAGS)&mask)continue;
 /* Squared XZ distance; update the nearest-part record when closer. */
  guest_call(ctx,PSO3_Vec3_DistXZSq_8009F360,self+LOCK_POS,part+COLL_PART_WORLDPOS);double distance=ctx->fpr[1];
  if(!(g_u32(ctx,part+COLL_PART_FLAGS)&0x22000)&&!(g_f32(ctx,nearest+NEAREST_DIST)<=distance)){
   write_f32(ctx,nearest+NEAREST_DIST,distance);u32 target_id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,target);g_w16(ctx,nearest+NEAREST_ID,target_id);g_w32(ctx,nearest+NEAREST_PART,(u32)i);
  }
 /* Reject parts out of range (cursor radius + part radius). */
  f32 radius=(f32)(g_f32(ctx,self+LOCK_RADIUS)+g_f32(ctx,part+COLL_PART_RADIUS));if(distance>(f32)(radius*radius))continue;
  if(guest_call(ctx,PSO3_TObjPlayer_IsChallengeOrBattleRules)&&(g_u32(ctx,part+COLL_PART_FLAGS)&0xA000)&&guest_call(ctx,PSO3_csnVector_Thunk,self,part+COLL_PART_WORLDPOS,g_u32(ctx,player+TARGET_PARTS)+COLL_PART_WORLDPOS))continue;
 /* Reject parts outside the orbit and facing-angle limits. */
  set_fpr(ctx,1,g_f32(ctx,self+LOCK_ORBIT_COS));set_fpr(ctx,2,g_f32(ctx,self+LOCK_CONE_RADIUS));
  if(!guest_call(ctx,PSO3_Obj_ComputeOrbitOffset,self+LOCK_POS,part+COLL_PART_WORLDPOS,player+FIELDOBJ_POS_X,facing))continue;
  set_fpr(ctx,1,g_f32(ctx,self+LOCK_FACING_COS));set_fpr(ctx,2,g_f32(ctx,self+LOCK_CONE_RADIUS));if(!guest_call(ctx,PSO3_Obj_ComputeFacingAngle,self+LOCK_POS,part+COLL_PART_WORLDPOS,facing))continue;
 /* Track the smallest accepted distance. */
  if(!(g_f32(ctx,self+LOCK_BEST_DIST)>=distance))write_f32(ctx,self+LOCK_BEST_DIST,distance);
 /* Pick a list slot: append while the list is short, otherwise replace the entry holding the current best distance. */
  if((s32)guest_call(ctx,PSO3_Object_Get0WordI,self+LOCK_LIST)>=10){
   for(s32 k=0;k<=(s32)guest_call(ctx,PSO3_Object_Get0WordI,self+LOCK_LIST);++k){
    u32 entry=guest_call(ctx,PSO3_Object_GetAt8B,self+LOCK_LIST,(u32)k);guest_call(ctx,PSO3_Object_GetFloat4,entry);
    if(g_f32(ctx,self+LOCK_BEST_DIST)==ctx->fpr[1]){write_f32(ctx,self+LOCK_BEST_DIST,distance);chosen=(u32)k;break;}
   }
  }else{chosen=guest_call(ctx,PSO3_Object_Get0WordI,self+LOCK_LIST);guest_call(ctx,PSO3_Object_Inc0B,self+LOCK_LIST);}
 /* Fill the chosen entry: distance, part index and target id. */
  u32 entry=guest_call(ctx,PSO3_Object_GetAt8B,self+LOCK_LIST,chosen);set_fpr(ctx,1,distance);guest_call(ctx,PSO3_Object_SetFloat4B,entry);
  entry=guest_call(ctx,PSO3_Object_GetAt8B,self+LOCK_LIST,chosen);guest_call(ctx,PSO3_Object_SetHalf2E,entry,(u32)(s32)(s16)i);
  u32 target_id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,target);entry=guest_call(ctx,PSO3_Object_GetAt8B,self+LOCK_LIST,chosen);guest_call(ctx,PSO3_Object_SetHalf0H,entry,target_id);result=1;
 }
done:ctx->gpr[3]=result;
}
/** 801C307C PSO3_TScrollListWindow_Update (230 instructions). Process row and page navigation, wrapping and animated scroll offsets before normal window updates. */
void port_TScrollListWindow_Update(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
 if(!guest_call(ctx,PSO3_TScrollListWindow_IsInputEnabled2,self))goto done;
 if(guest_call(ctx,PSO3_Pad_AnyPressedRepeat,self+SCROLL_PAD,0x08000020)){
  if(g_s32(ctx,self+SCROLL_SELECTED)<(s32)(g_u32(ctx,self+SCROLL_ROW_COUNT)-1)){
   u32 mode=guest_call(ctx,PSO3_TScrollListWindow_ShouldScrollInsteadOfMove,self,1);
   if(mode==0)g_w32(ctx,self+SCROLL_TOP_ROW,g_u32(ctx,self+SCROLL_TOP_ROW)+1);else if(mode==1)write_f32(ctx,self+SCROLL_OFFSET,(f32)(g_f32(ctx,self+SCROLL_OFFSET)+C44(C44_F32_20_0)));
   guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,1);
  }else{guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,0-g_u32(ctx,self+SCROLL_SELECTED));g_w32(ctx,self+SCROLL_TOP_ROW,0);write_f32(ctx,self+SCROLL_OFFSET,C44(C44_F32_0_0));}
 }else if(guest_call(ctx,PSO3_Pad_AnyPressedRepeat,self+SCROLL_PAD,0x04000010)){
  if(g_s32(ctx,self+SCROLL_SELECTED)>0){
   u32 mode=guest_call(ctx,PSO3_TScrollListWindow_ShouldScrollInsteadOfMove,self,0xFFFFFFFFu);
   if(mode==0)g_w32(ctx,self+SCROLL_TOP_ROW,g_u32(ctx,self+SCROLL_TOP_ROW)-1);else if(mode==1)write_f32(ctx,self+SCROLL_OFFSET,(f32)(g_f32(ctx,self+SCROLL_OFFSET)-C44(C44_F32_20_0)));
   guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,0xFFFFFFFFu);
  }else{
   g_w32(ctx,self+SCROLL_TOP_ROW,g_u32(ctx,self+SCROLLLIST_ROW_COUNT)-1);guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,g_u32(ctx,self+SCROLL_ROW_COUNT)-g_u32(ctx,self+SCROLL_SELECTED)-1);
   f32 rows=cv44(ctx,sp+8,(g_u32(ctx,self+SCROLL_TOP_ROW)-g_u32(ctx,self+SCROLL_SELECTED))^0x80000000u,G_I2F_MAGIC_SCROLL_LIST);
   write_f32(ctx,self+SCROLL_OFFSET,(f32)(C44(C44_F32_20_0)*rows));
  }
 }else{
  u32 down=guest_call(ctx,PSO3_Pad_AnyPressedRepeat,self+SCROLL_PAD,0x10000);
  if(down&&g_s32(ctx,self+SCROLL_SELECTED)<(s32)(g_u32(ctx,self+SCROLL_ROW_COUNT)-1)){
   if(guest_call(ctx,PSO3_TScrollListWindow_IsListLongerThanView,self)){
    u32 page=g_u32(ctx,self+SCROLL_VISIBLE_ROWS)-1,start=g_u32(ctx,self+SCROLL_SELECTED)+g_u32(ctx,self+SCROLL_VISIBLE_ROWS)-(g_u32(ctx,self+SCROLL_TOP_ROW)+1),step=page;
    if((s32)(start+page)>=g_s32(ctx,self+SCROLL_ROW_COUNT))step=g_u32(ctx,self+SCROLL_ROW_COUNT)-start-1;
    if((s32)step<=0){g_w32(ctx,self+SCROLL_TOP_ROW,page);guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,g_u32(ctx,self+SCROLL_ROW_COUNT)-1-g_u32(ctx,self+SCROLL_SELECTED));}
    else{guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,step);f32 rows=cv44(ctx,sp+8,step^0x80000000u,G_I2F_MAGIC_SCROLL_LIST);write_f32(ctx,self+SCROLL_OFFSET,(f32)fma(rows,C44(C44_F32_20_0),g_f32(ctx,self+SCROLL_OFFSET)));}
   }else{g_w32(ctx,self+SCROLL_TOP_ROW,g_u32(ctx,self+SCROLL_ROW_COUNT)-1);guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,g_u32(ctx,self+SCROLL_ROW_COUNT)-1-g_u32(ctx,self+SCROLL_SELECTED));}
  }else if(guest_call(ctx,PSO3_Pad_AnyPressedRepeat,self+SCROLL_PAD,0x20000)&&g_s32(ctx,self+SCROLL_SELECTED)>0){
   if(guest_call(ctx,PSO3_TScrollListWindow_IsListLongerThanView,self)){
    u32 step=g_u32(ctx,self+SCROLL_VISIBLE_ROWS)-1,top=g_u32(ctx,self+SCROLL_SELECTED)-g_u32(ctx,self+SCROLL_TOP_ROW);if((s32)(top-step)<0)step=top;
    if((s32)step<=0){g_w32(ctx,self+SCROLL_TOP_ROW,0);guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,0-g_u32(ctx,self+SCROLL_SELECTED));}
    else{guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,0-step);f32 rows=cv44(ctx,sp+8,step^0x80000000u,G_I2F_MAGIC_SCROLL_LIST);write_f32(ctx,self+SCROLL_OFFSET,(f32)fma(-rows,C44(C44_F32_20_0),g_f32(ctx,self+SCROLL_OFFSET)));}
   }else{g_w32(ctx,self+SCROLL_TOP_ROW,0);guest_call(ctx,PSO3_TScrollListWindow_MoveSelection,self,0-g_u32(ctx,self+SCROLL_SELECTED));}
  }
 }
done:guest_call(ctx,PSO3_TWindow_Thunk150ebc,self);guest_call(ctx,PSO3_Window_AnimateRectStep,self);guest_call(ctx,PSO3_WinParts_DrawAll,self,self+WINDOW_PARTS);port_frame_leave(ctx,0x20);
}
/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_DST_X = 0x34,   /* f32 target rect x (window rect animates toward it) */
    WINDOW_CUR_X = 0x44,   /* f32 current rect x, set equal to the target */
    WINDOW_DST_Y = 0x38,   /* f32 target rect y */
    WINDOW_CUR_Z = 0x48,   /* f32 current rect y/z, set equal to the target */
    WINDOW_DST_H = 0x3C,   /* f32 target rect height */
    WINDOW_CUR_H = 0x4C,   /* f32 current rect height, set equal to the target */
};

/** 801C5204 PSO3_TWindowDD_Ctor (226 instructions). Construct Word Select categories, sentence buffers, preview fields and owned child windows in order.
 * self = new window, parent = owner object, sentence = caller sentence buffer stored at WORDSEL_SENTENCE. */
void port_TWindowDD_Ctor(CPUState* ctx){
 u32 self=ctx->gpr[3],parent=ctx->gpr[4],sentence=ctx->gpr[5],sp=port_frame_enter(ctx,0x30);
 /* Base object, vtable and the word-list data. */
 guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,parent);g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TWindowDD);g_w32(ctx,self,g_u32(ctx,G_CLASSDESC_TWINDOWDD));g_w16(ctx,self+DDWORD_TARGET,g_u16(ctx,G_TEXTTBL_LAST_ID));
 guest_call(ctx,PSO3_TWindowDD_BuildWordListForTarget,self);g_w8(ctx,g_u32(ctx,G_TEXTTBL_BUF_A),0);g_w32(ctx,self+WORDSEL_NO_ENEMY_SET,0);
 /* Flag the window when the local player stands in a scene without an enemy set. */
 u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,G_GAME_HUD_SEAT));
 if(player){u32 scene=guest_call(ctx,PSO3_Scene_GetCurrentSceneObj);s32 id=(s16)guest_call(ctx,PSO3_Obj_GetIdForScene,player);
  u32 set;if(guest_call(ctx,PSO3_Scene_IsSubInList803f02e4))set=guest_call(ctx,PSO3_SetData_GetEnemySetAtAlt,scene);else set=guest_call(ctx,PSO3_SetData_GetEnemySetAt,scene,(u32)id);
  if(!set)g_w32(ctx,self+WORDSEL_NO_ENEMY_SET,1);
 }
 /* Sentence buffers, scrollbar, and cleared word-window slots. */
 guest_call(ctx,PSO3_TWindowDD_BuildPlayerNameList);g_w32(ctx,self+WORDSEL_SENTENCE,sentence);guest_call(ctx,PSO3_TWindowDD_Sentence_Clear,self+WORDSEL_SENTENCE_A);guest_call(ctx,PSO3_TWindowDD_Sentence_Clear,self+WORDSEL_SENTENCE_B);
 /* Create the dimmed second word window. */
 g_w32(ctx,self+WORDSEL_SCROLLBAR,guest_call(ctx,PSO3_TWindowDD_WS_ScrollBar_Create));for(u32 i=0;i<8;++i){g_w32(ctx,self+WORDSEL_LIST_A+i*4,0);g_w32(ctx,self+WORDSEL_LIST_B+i*4,0);}
 g_w32(ctx,self+WORDSEL_INDEX,0);g_w32(ctx,self+WORDSEL_TEMPLATE,guest_call(ctx,PSO3_TWindowDD_GetSentenceTemplateIndex,self));g_w32(ctx,self+WORDSEL_TEMPLATE_B,0xFFFFFFFFu);g_w32(ctx,self+0x90,0xFFFFFFFFu);
 /* Create the active word window for the current template. */
 u32 y=trunc44(ctx,sp+WSC_FIXED_TMP,C44(C44_F32_6_0_A));u32 p=guest_call(ctx,PSO3_TWindowDD_NewWordWindow,g_u32(ctx,self+WORDSEL_TEMPLATE),y);
 if(p){guest_call(ctx,PSO3_TWindowDD_SetWindowActiveColors,self,p);g_w32(ctx,self+WORDSEL_LIST_A,p);}
 g_w32(ctx,self+WORDSEL_LIST_B,0);y=trunc44(ctx,sp+WSC_FIXED_TMP,C44(C44_F32_6_0_A));p=guest_call(ctx,PSO3_TWindowDD_NewWordWindow,g_u32(ctx,self+WORDSEL_TEMPLATE_B),y);
 if(p){guest_call(ctx,PSO3_TWindowDD_SetWindowDimColors,self,p);g_w32(ctx,self+WDD_CHILDREN,p);}
 /* Lazily set the two static caption strings. */
 if(!g_s8(ctx,G_WORDSEL_SELECT_STR_INIT)){g_w8(ctx,G_WORDSEL_SELECT_STR_INIT,1);g_w32(ctx,G_WORDSEL_SELECT_STR_PTR,G_STR_SELECT);}
 if(!g_s8(ctx,G_WORDSEL_NEXT_STR_INIT)){g_w8(ctx,G_WORDSEL_NEXT_STR_INIT,1);g_w32(ctx,G_WORDSEL_NEXT_STR_PTR,G_STR_NEXT);}
 /* Create the caption string fields, the title and the sentence preview text field. */
 for(u32 i=0;i<6;++i)g_w32(ctx,self+WORDSEL_STR_FIELDS+i*4,0);
 write_f32(ctx,sp+WSC_POS_X,C44(C44_F32_50_0));write_f32(ctx,sp+WSC_POS_Y,C44(C44_F32_290_0_A));write_f32(ctx,sp+WSC_SIZE_W,C44(C44_F32_M20_0));write_f32(ctx,sp+WSC_SIZE_H,C44(C44_F32_290_0_A));set_fpr(ctx,1,C44(C44_F32_168_0));
 g_w32(ctx,self+WORDSEL_STR_FIELDS,guest_call(ctx,PSO3_TWindowDD_NewStringField,sp+WSC_POS_X,sp+WSC_SIZE_W,g_u32(ctx,G_WORDSEL_SELECT_STR_PTR),4));
 write_f32(ctx,sp+WSC_POS_X,C44(C44_F32_370_0));write_f32(ctx,sp+WSC_POS_Y,C44(C44_F32_290_0_B));write_f32(ctx,sp+WSC_SIZE_W,C44(C44_F32_680_0));write_f32(ctx,sp+WSC_SIZE_H,C44(C44_F32_290_0_B));set_fpr(ctx,1,C44(C44_F32_166_0));
 g_w32(ctx,self+WORDSEL_STR_FIELDS+4,guest_call(ctx,PSO3_TWindowDD_NewStringField,sp+WSC_POS_X,sp+WSC_SIZE_W,g_u32(ctx,G_WORDSEL_NEXT_STR_PTR),4));
 write_f32(ctx,sp+WSC_POS_X,C44(C44_F32_70_0));write_f32(ctx,sp+WSC_POS_Y,C44(C44_F32_430_0));write_f32(ctx,sp+WSC_SIZE_W,C44(C44_F32_70_0));write_f32(ctx,sp+WSC_SIZE_H,C44(C44_F32_480_0));
 u32 text=guest_call(ctx,PSO3_TextTable_GetString,0x687);set_fpr(ctx,1,C44(C44_F32_120_0));p=guest_call(ctx,PSO3_TWindowDD_NewStringField,sp+WSC_POS_X,sp+WSC_SIZE_W,text,5);g_w32(ctx,self+WORDSEL_TITLE,p);if(p)guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault_Thunk,p);
 guest_call(ctx,PSO3_WordSelect_BuildPhraseDispatch,self+WORDSEL_SENTENCE_A,g_u32(ctx,G_TEXTTBL_BUF_A),g_u32(ctx,G_GAME_HUD_SEAT)&0xFFFF);
 write_f32(ctx,sp+WSC_POS_X,C44(C44_F32_30_0_A));write_f32(ctx,sp+WSC_POS_Y,C44(C44_F32_204_0));write_f32(ctx,sp+WSC_SIZE_W,C44(C44_F32_M20_0));write_f32(ctx,sp+WSC_SIZE_H,C44(C44_F32_204_0));set_fpr(ctx,1,C44(C44_F32_30_0_B));
 p=guest_call(ctx,PSO3_TWindowDD_NewStringField,sp+WSC_POS_X,sp+WSC_SIZE_W,g_u32(ctx,G_TEXTTBL_BUF_A),0);g_w32(ctx,self+WORDSEL_PREVIEW,p);
 if(p){guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault_Thunk,p);guest_call(ctx,PSO3_Vec2_Copy_Thunk12,p,0);write_f32(ctx,p+WINDOW_DST_X,C44(C44_F32_M20_0));write_f32(ctx,p+WINDOW_CUR_X,C44(C44_F32_M20_0));write_f32(ctx,p+WINDOW_DST_Y,C44(C44_F32_204_0));write_f32(ctx,p+WINDOW_CUR_Z,C44(C44_F32_204_0));write_f32(ctx,p+WINDOW_DST_H,C44(C44_F32_2_0));write_f32(ctx,p+WINDOW_CUR_H,C44(C44_F32_2_0));}
 /* Entry base object and remaining fields reset. */
 g_w32(ctx,self+WORDSEL_ENTRY_BASE,guest_call(ctx,PSO3_TWindowEntryBase_Create));g_w32(ctx,self+SCROLLLIST_ID_TABLE,0);
 for(u32 i=WDD_MODE;i<=0xBC;i+=4)g_w32(ctx,self+i,0);
 g_w16(ctx,self+WORDSEL_SELECTED,0x37);g_w32(ctx,self+0x100,0);g_w32(ctx,self+WDD_FLAGS,0);g_w32(ctx,self+WORDSEL_HL_MODE,0);g_w32(ctx,self+WORDSEL_HL_LAST,0xFFFFFFFFu);g_w32(ctx,self+DD_TARGET,0);g_w32(ctx,self+0x104,0);
 ctx->gpr[3]=self;port_frame_leave(ctx,0x30);
}
/** 802242BC PSO3_CardDraw_DrawCardWithGlyph (230 instructions). Decode card text glyphs, fit them to the card rectangle and draw the centered colored glyph sequence.
 * self = card text renderer, card = card layout index, text = Shift-JIS/ASCII string (at most 120 glyphs). */
void port_CardDraw_DrawCardWithGlyph(CPUState* ctx){
 u32 self=ctx->gpr[3],card=ctx->gpr[4],text=ctx->gpr[5],sp=port_frame_enter(ctx,0x2C0),lead=0,count=0;
 f32 width=C44(C44_GLYPH_ZERO),height=width;
 /* Pass 1: decode the text (Shift-JIS lead bytes combine with the next byte), map to glyph ids and total the width and tallest height. */
 while(g_u8(ctx,text)&&count<120){
  u32 ch=g_u8(ctx,text++);
  if(!lead&&((ch>=0x81&&ch<=0x9F)||(ch>=0xE0&&ch<=0xEF))){lead=ch;continue;}
  if(lead){ch+=(lead<<8)&0xFF00;lead=0;}
  f32 fallback=card==0xF9?C44(C44_GLYPH_ADVANCE_F9):C44(C44_GLYPH_ADVANCE_DEFAULT);write_f32(ctx,sp+CDRAW_GLYPH_W,fallback);write_f32(ctx,sp+CDRAW_GLYPH_H,fallback);
  u32 glyph=guest_call(ctx,card==0xF9?PSO3_CardFont_SjisToGlyph:PSO3_CardFont_CharToGlyph,ch);g_w32(ctx,sp+CDRAW_GLYPHS+count++*4,glyph);
  if((s32)glyph>=0)guest_call(ctx,PSO3_CardGlyph_GetSize_802246C4,14,glyph,sp+CDRAW_GLYPH_W,sp+CDRAW_GLYPH_H);
  width=(f32)(width+g_f32(ctx,sp+CDRAW_GLYPH_W));if(g_f32(ctx,sp+CDRAW_GLYPH_H)>height)height=g_f32(ctx,sp+CDRAW_GLYPH_H);
 }
 /* Centre the line in the card rectangle and shrink it when wider/taller than the rectangle. */
 guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);u32 rect=g_u32(ctx,self+CDRAW_RECTS)+card*CDRAW_RECT_STRIDE;
 f32 rw=g_f32(ctx,rect+CDRAW_RECT_W),rh=g_f32(ctx,rect+CDRAW_RECT_H);
 set_fpr(ctx,1,(f32)(C44(C44_GLYPH_HALF)*rw));set_fpr(ctx,2,C44(C44_GLYPH_ZERO));set_fpr(ctx,3,C44(C44_GLYPH_ZERO));guest_call(ctx,PSO3_Nj_TranslateM_80387CA8,0);
 f32 sx=(f32)(rw/width),sy=(f32)(rh/height),one=C44(C44_GLYPH_ONE);
 if(sx<one||sy<one){if(sx>one)sx=one;if(sy>one)sy=one;set_fpr(ctx,1,sx);set_fpr(ctx,2,sy);set_fpr(ctx,3,one);guest_call(ctx,PSO3_Nj_Scale_803871E0,0);}
 /* Start pen at the left end of the centred line. */
 write_f32(ctx,sp+CDRAW_PEN_Y,C44(C44_GLYPH_ZERO));write_f32(ctx,sp+CDRAW_PEN_Z,g_f32(ctx,self+CDRAW_Z));write_f32(ctx,sp+CDRAW_PEN_X,(f32)(C44(C44_GLYPH_HALF)*-width));
 /* Pack the renderer colour into ARGB. */
 u32 a=trunc44(ctx,sp+CDRAW_FIXED_A,(f32)(C44(C44_GLYPH_255)*g_f32(ctx,self+CDRAW_ALPHA)));
 u32 r=trunc44(ctx,sp+CDRAW_FIXED_R,(f32)(C44(C44_GLYPH_255)*g_f32(ctx,self+CDRAW_RED)));
 u32 g=trunc44(ctx,sp+CDRAW_FIXED_G,(f32)(C44(C44_GLYPH_255)*g_f32(ctx,self+CDRAW_GREEN)));
 u32 b=trunc44(ctx,sp+CDRAW_FIXED_B,(f32)(C44(C44_GLYPH_255)*g_f32(ctx,self+CDRAW_BLUE))),color=(a<<24)|(r<<16)|(g<<8)|b;
 guest_call(ctx,PSO3_Vec4i_Zero_802212EC,sp+CDRAW_STATE);
 /* Pass 2: draw each glyph and advance the pen; unmapped glyphs only advance by the fallback width. */
 for(u32 i=0;i<count;++i){
  write_f32(ctx,sp+CDRAW_GLYPH_W,C44(C44_GLYPH_ZERO));u32 glyph=g_u32(ctx,sp+CDRAW_GLYPHS+i*4),flags=glyph;
  if(g_u16(ctx,self+CDRAW_FLAGS)&4)flags|=0x08000000;
  if((s32)glyph>=0){
   g_w32(ctx,sp+8,sp+CDRAW_STATE);g_w32(ctx,sp+0xC,1);g_w32(ctx,sp+0x10,0);
   set_fpr(ctx,1,C44(C44_GLYPH_ONE));set_fpr(ctx,2,C44(C44_GLYPH_ONE));guest_call(ctx,PSO3_TCardModTex_DrawCardSprite_80226418,sp+CDRAW_PEN_X,color,14,flags,1,1,sp+CDRAW_GLYPH_W,sp+CDRAW_GLYPH_H);
  }else{f32 fallback=card==0xF9?C44(C44_GLYPH_ADVANCE_F9):C44(C44_GLYPH_ADVANCE_DEFAULT);write_f32(ctx,sp+CDRAW_GLYPH_W,fallback);write_f32(ctx,sp+CDRAW_GLYPH_H,fallback);}
  write_f32(ctx,sp+CDRAW_PEN_X,(f32)(g_f32(ctx,sp+CDRAW_PEN_X)+g_f32(ctx,sp+CDRAW_GLYPH_W)));
 }
 /* Restore matrix and end the card draw state. */
 guest_call(ctx,PSO3_Nj_PopMatrix_80388200);guest_call(ctx,PSO3_CardDraw_EndState_802219F8,sp+CDRAW_STATE);port_frame_leave(ctx,0x2C0);
}
static void bands44(CPUState* ctx,u32 vertices,f32 top,f32 bottom){for(u32 i=0;i<4;++i){write_f32(ctx,vertices+i*RS_PAIR+RS_Y,top);write_f32(ctx,vertices+i*RS_PAIR+RS_Y1,bottom);}}
static void uv44(CPUState* ctx,u32 vertices,f32 top,f32 bottom){for(u32 i=0;i<4;++i){write_f32(ctx,vertices+i*RS_PAIR+RS_V,top);write_f32(ctx,vertices+i*RS_PAIR+RS_V1,bottom);}}
static void draw44(CPUState* ctx,u32 vertices,u32 texture){guest_call(ctx,PSO3_Nj_DrawWithSetup,vertices,8,texture,1);}
/** 801C2BC8 PSO3_TScrollListWindow_DrawRowStripes (229 instructions). Draw clipped partial and full row stripes and the enabled selection band with original scrolling UVs.
 * self = list window, draw = its draw params (scale, skip flag). Rows are 20 units tall; the animated scroll offset shifts them. */
void port_TScrollListWindow_DrawRowStripes(CPUState* ctx){
 u32 self=ctx->gpr[3],draw=ctx->gpr[4],sp=port_frame_enter(ctx,0x170),v=sp+8;
 /* Window icon texture of the first texture-list entry. */
 u32 p=g_u32(ctx,g_u32(ctx,G_GAME_WINICON_TEXLIST));p=g_u32(ctx,p+0x20);p=g_u32(ctx,p+0xC);u32 texture=g_u32(ctx,p);
 if(g_s32(ctx,draw+DRAWP_SKIP)<0)goto done;
 /* Vertical centre of the list area; quads are built with the draw-params scale around it. */
 f32 center=(f32)fma(C44(C44_STRIPE_HALF),g_f32(ctx,self+SCROLL_HEIGHT),g_f32(ctx,self+SCROLL_TOP));
 set_fpr(ctx,1,g_f32(ctx,self+SCROLL_DEPTH));set_fpr(ctx,2,C44(C44_F32_0_0));guest_call(ctx,PSO3_Math_DivFmaf);
 /* Reset the vertex table and build base UV bands. */
 guest_call(ctx,PSO3_Table_Init8x6,v,0xFFFFFFFFu);guest_call(ctx,PSO3_Ui_FillEightPairs,v,g_u32(ctx,self+SCROLL_STYLE));guest_call(ctx,PSO3_Ui_BuildUvBands,draw,v);
 /* Row height 20, first row top/bottom, and the stripe UV range (selected by the style field). */
 f32 half=-(f32)(C44(C44_STRIPE_HALF)*g_f32(ctx,self+SCROLL_HEIGHT)),row=C44(C44_F32_20_0),scale=g_f32(ctx,draw+DRAWP_SCALE_Y);
 f32 top=(f32)fma(half,scale,center),bottom=(f32)fma((f32)(half+row),scale,center);
 s32 rows=g_s32(ctx,self+SCROLL_VISIBLE_ROWS);f32 u0=g_s32(ctx,self+SCROLL_STYLE)==0?C44(C44_STRIPE_U0_A):C44(C44_STRIPE_U0_B),u1=(f32)(u0+row);
 u0=(f32)(u0*C44(C44_STRIPE_UV_SCALE));u1=(f32)(u1*C44(C44_STRIPE_UV_SCALE));
 /* Fractional part of the scroll offset in rows (remainder != 0 means a clipped row at each end). */
 set_fpr(ctx,1,(f32)(-g_f32(ctx,self+SCROLL_OFFSET)/row));guest_call(ctx,0x803845C8);
 f32 remainder=(f32)(row*ctx->fpr[1]);
 /* Clipped first row: draw its visible part only. */
 if(remainder!=C44(C44_F32_0_0)){
  rows=g_s32(ctx,self+SCROLL_VISIBLE_ROWS)-1;f32 partial;
  if(remainder<C44(C44_F32_0_0))partial=(f32)(remainder+row);else{partial=remainder;remainder=(f32)(remainder-row);}
  f32 edge=(f32)fma(partial,scale,top),uv=(f32)fma(-partial,C44(C44_STRIPE_UV_SCALE),u1);
  for(u32 i=0;i<4;++i){u32 at=v+i*RS_PAIR;write_f32(ctx,at+RS_Y,top);write_f32(ctx,at+RS_V,uv);write_f32(ctx,at+RS_Y1,edge);write_f32(ctx,at+RS_V1,u1);}
  draw44(ctx,v,texture);top=edge;
 }
 /* Full rows between the two clipped ends. */
 if(rows>0){f32 advance=(f32)(row*scale);uv44(ctx,v,u0,u1);
  for(s32 i=0;i<rows;++i){bottom=(f32)(top+advance);bands44(ctx,v,top,bottom);draw44(ctx,v,texture);top=bottom;}
 }
 /* Clipped last row. */
 if(remainder!=C44(C44_F32_0_0)){
  f32 edge=(f32)fma((f32)(C44(C44_STRIPE_HALF)*g_f32(ctx,self+SCROLL_HEIGHT)),scale,center),uv=(f32)fma(-remainder,C44(C44_STRIPE_UV_SCALE),u0);
  bands44(ctx,v,bottom,edge);uv44(ctx,v,u0,uv);draw44(ctx,v,texture);
 }
 /* Selection band over the selected row, only when input is enabled. */
 if(g_s32(ctx,self+SCROLL_ROW_COUNT)>0&&guest_call(ctx,PSO3_TScrollListWindow_IsInputEnabled,self)){
  set_fpr(ctx,1,g_f32(ctx,self+SCROLL_DEPTH));set_fpr(ctx,2,C44(C44_F32_0_1));guest_call(ctx,PSO3_Math_DivFmaf);guest_call(ctx,PSO3_Table_Init8x6,v,0xFFFFFFFFu);
  guest_call(ctx,PSO3_Ui_FillEightPairs,v,1);guest_call(ctx,PSO3_Ui_BuildUvBands,draw,v);
  f32 index=cv44(ctx,sp+0xC8,g_u32(ctx,self+SCROLL_TOP_ROW)^0x80000000u,G_I2F_MAGIC_SCROLL_LIST);
  half=-(f32)(C44(C44_STRIPE_HALF)*g_f32(ctx,self+SCROLL_HEIGHT));f32 start=(f32)fma(index,row,half),end=(f32)(start+row),ys=g_f32(ctx,draw+DRAWP_SCALE_Y);
  bands44(ctx,v,(f32)fma(start,ys,center),(f32)fma(end,ys,center));draw44(ctx,v,texture);
 }
done:port_frame_leave(ctx,0x170);
}
/** 801C1FCC PSO3_TWindowThunkB_Render (221 instructions). Draw the animated eight-vertex window rail, end caps and proportional scrollbar thumb.
 * The rail (background strip with three horizontal segments) is drawn first, then four end-cap sprites and the scrollbar thumb as 2D sprite quads. */
void port_TWindowThunkB_Render(CPUState* ctx){
 u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x140),v=sp+0x28,rect=sp+8;
 /* Build the draw params (scale) and corner quads, fetch the window icon texture. */
 u32 draw=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,self);guest_call(ctx,PSO3_Ui_BuildCornerQuads,self,draw);
 u32 texture=guest_call(ctx,PSO3_Object_GetNested0,g_u32(ctx,G_GAME_WINICON_TEXLIST));
 set_fpr(ctx,1,g_f32(ctx,self+SCROLL_DEPTH));set_fpr(ctx,2,C44(C44_RAIL_ZERO));guest_call(ctx,PSO3_Math_DivFmaf);guest_call(ctx,PSO3_Table_Init8x6,v,0xFFFFFFFFu);
 /* Rail vertices take their U/V from the constant table at 0x804D5AC0. */
 f32 scale=g_f32(ctx,draw+DRAWP_SCALE_Y);
 for(u32 i=0;i<8;++i){write_f32(ctx,v+i*RS_VERT+RS_U,g_f32(ctx,G_WINDOW_THUNK_B_UV_TABLE+i*8));write_f32(ctx,v+i*RS_VERT+RS_V,g_f32(ctx,0x804D5AC4u+i*8));}
 /* Vertical extent: centre +- half height * scale; short rails use a third as end cap, long ones a fixed cap. */
 f32 half=(f32)(C44(C44_RAIL_HALF)*g_f32(ctx,self+SCROLL_HEIGHT)),extent=(f32)(half*scale),center=(f32)(g_f32(ctx,self+SCROLL_TOP)+half);
 f32 left=(f32)(center-extent),right=(f32)(center+extent),cap=extent<C44(C44_RAIL_SHORT_LIMIT)?(f32)((f32)(right-left)/C44(C44_RAIL_CAP_DIV)):C44(C44_RAIL_CAP_MAX);
 const f32 ys[]={left,left,(f32)(left+cap),(f32)(left+cap),(f32)(right-cap),(f32)(right-cap),right,right};
 for(u32 i=0;i<8;++i)write_f32(ctx,v+i*RS_VERT+RS_Y,ys[i]);
 /* Horizontal extent of the rail quads. */
 half=(f32)(C44(C44_RAIL_HALF)*g_f32(ctx,self+SBAR_WIDTH));f32 xs=g_f32(ctx,draw+DRAWP_SCALE_X),xcenter=(f32)(g_f32(ctx,self+SBAR_LEFT)+half);
 f32 x0=(f32)(xcenter-(f32)(half*xs)),x1=(f32)(x0+(f32)(C44(C44_RAIL_X_SPAN)*xs));
 for(u32 i=0;i<4;++i){write_f32(ctx,v+i*0x30,x0);write_f32(ctx,v+i*RS_PAIR+RS_VERT,x1);}
 f32 xhalf=(f32)((f32)(C44(C44_RAIL_HALF)*C44(C44_RAIL_X_HALF_SPAN))*xs);write_f32(ctx,rect,(f32)(xcenter-xhalf));write_f32(ctx,rect+8,(f32)(xcenter+xhalf));draw44(ctx,v,texture);
 /* 2D sprite pass: left and right end caps (outer, then inner sprites). */
 set_fpr(ctx,1,g_f32(ctx,self+SCROLL_DEPTH));set_fpr(ctx,2,C44(C44_RAIL_DEPTH_DIV));guest_call(ctx,PSO3_Math_DivFmaf);double depth=ctx->fpr[1];
 guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,0,0xFFFFFFFFu);
 f32 inset=C44(C44_RAIL_INSET),span=(f32)(inset+C44(C44_RAIL_X_HALF_SPAN));
 // Sprite rectangles are {x0,y0,x1,y1,u0,v0,u1,v1}.
 write_f32(ctx,sp+0x18,g_f32(ctx,SMALL_DATA(-0x4AA4)));write_f32(ctx,sp+0x1C,g_f32(ctx,SMALL_DATA(-0x4AAC)));write_f32(ctx,sp+0x20,g_f32(ctx,SMALL_DATA(-0x4AA0)));write_f32(ctx,sp+0x24,g_f32(ctx,SMALL_DATA(-0x4AA8)));
 write_f32(ctx,sp+0xC,(f32)fma(inset,scale,left));write_f32(ctx,sp+0x14,(f32)fma(scale,span,left));set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,rect);
 write_f32(ctx,sp+0x18,g_f32(ctx,SMALL_DATA(-0x4A9C)));write_f32(ctx,sp+0x20,g_f32(ctx,SMALL_DATA(-0x4A98)));
 write_f32(ctx,sp+0xC,(f32)fma(-scale,span,right));write_f32(ctx,sp+0x14,(f32)fma(-inset,scale,right));set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,rect);
 inset=g_f32(ctx,G_SCROLLBAR_RAIL_B_INSET);span=(f32)(C44(C44_RAIL_SPAN_B)+inset);
 write_f32(ctx,sp+0x18,g_f32(ctx,SMALL_DATA(-0x4A94)));write_f32(ctx,sp+0x20,g_f32(ctx,SMALL_DATA(-0x4A90)));write_f32(ctx,sp+0x1C,g_f32(ctx,SMALL_DATA(-0x4A8C)));write_f32(ctx,sp+0x24,g_f32(ctx,SMALL_DATA(-0x4A88)));
 write_f32(ctx,sp+0xC,(f32)fma(inset,scale,left));write_f32(ctx,sp+0x14,(f32)fma(scale,span,left));set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,rect);
 write_f32(ctx,sp+0x1C,g_f32(ctx,SMALL_DATA(-0x4A84)));write_f32(ctx,sp+0x24,g_f32(ctx,SMALL_DATA(-0x4A80)));
 write_f32(ctx,sp+0xC,(f32)fma(-scale,span,right));write_f32(ctx,sp+0x14,(f32)fma(-inset,scale,right));set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,rect);
 write_f32(ctx,sp+0x1C,g_f32(ctx,SMALL_DATA(-0x4A7C)));write_f32(ctx,sp+0x24,g_f32(ctx,SMALL_DATA(-0x4A78)));
 /* Scrollbar thumb: sized by the visible fraction (self+0x68/0x6C), at least 2 units, positioned by self+0x70. */
 f32 margin=(f32)(g_f32(ctx,G_SCROLLBAR_THUMB_MARGIN)*scale),start=(f32)(left+margin),end=(f32)(right-margin);
 if(!(g_f32(ctx,self+SBAR_LIMIT)<=g_f32(ctx,self+SBAR_VISIBLE))){
  f32 unit=(f32)(g_f32(ctx,self+SBAR_TRACK)*(f32)(end-start)),size=(f32)(unit*g_f32(ctx,self+SBAR_VISIBLE));
  if(size<C44(C44_RAIL_MIN_THUMB))size=C44(C44_RAIL_MIN_THUMB);start=(f32)fma(unit,g_f32(ctx,self+SBAR_POS),start);end=(f32)(start+size);
 }
 /* Draw the thumb and close the 2D pass. */
 write_f32(ctx,sp+0xC,start);write_f32(ctx,sp+0x14,end);set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,rect);guest_call(ctx,PSO3_Nj_End2D_8038D650);port_frame_leave(ctx,0x140);
}
/** 8027A5D4 PSO3_TAeIconDeckInfo_Dtor (22 instructions). Restore the deck-info vtable, destroy the base object and conditionally free self. */
void port_TAeIconDeckInfo_Dtor(CPUState* ctx){u32 self=ctx->gpr[3];s16 flag=(s16)ctx->gpr[4];if(self){g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TAeIconDeckInfo);guest_call(ctx,PSO3_TObject_Dtor,self,0);if(flag>0)guest_call(ctx,PSO3_Heap_Free,self);}ctx->gpr[3]=self;}
/** 8027A1F4 PSO3_TCDeckEdit_Set61CAndState (22 instructions). Walk backward through deck selections until a valid dirty entry is found. */
void port_TCDeckEdit_Set61CAndState(CPUState* ctx){u32 self=ctx->gpr[3];while(!guest_call(ctx,PSO3_TCDeckEdit_MainMenu_IsDirtyViaThunk,self)){guest_call(ctx,PSO3_TCDeckEdit_Set61CNonNeg,self,g_u32(ctx,self+DECKEDIT_SELECTED)-1);guest_call(ctx,PSO3_TCDeckEdit_SetState618,self,0);}}
/** 80283C20 PSO3_TCDeckEdit_RecordResultsAndPush (22 instructions). Record pending battle results and rebuild opponent records before pushing the results mode. */
void port_TCDeckEdit_RecordResultsAndPush(CPUState* ctx){u32 self=ctx->gpr[3],p=g_u32(ctx,self+DECKEDIT_BATTLE_RESULT);if(p&&(g_u32(ctx,self+DECKEDIT_FLAGS)&2)){guest_call(ctx,PSO3_BattleResult_Record,p);guest_call(ctx,PSO3_OpponentRecords_Rebuild,g_u32(ctx,self+DECKEDIT_BATTLE_RESULT));}guest_call(ctx,PSO3_TCDeckEdit_PushMode,self,11);}
/** 80271CE0 PSO3_TCShopDeckSequence_CreateDeckEditor (22 instructions). Allocate and construct the shop deck editor with the requested parent and mode. */
void port_TCShopDeckSequence_CreateDeckEditor(CPUState* ctx){u32 parent=ctx->gpr[3],mode=ctx->gpr[4],p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x698);if(p)guest_call(ctx,PSO3_TCDeckEdit_MainMenu_Ctor,p,parent,mode,0,0);}
/** 801684F8 PSO3_SoftKb_IsPointInRect (23 instructions). Compute the soft-keyboard rectangle test from relative position and extent. */
void port_SoftKb_IsPointInRect(CPUState* ctx){u32 origin=ctx->gpr[4],rect=ctx->gpr[5];f32 y=g_f32(ctx,rect+4),x=g_f32(ctx,rect);set_fpr(ctx,1,(f32)(x-g_f32(ctx,origin)));set_fpr(ctx,2,(f32)(y-g_f32(ctx,origin+4)));set_fpr(ctx,3,(f32)(g_f32(ctx,rect+8)-x));set_fpr(ctx,4,(f32)(g_f32(ctx,rect+0xC)-y));guest_call(ctx,PSO3_Progress_ComputeRatio);ctx->gpr[3]=ctx->fpr[1]>=C44(C44_F32_1_0_A);}
/** 801627E4 PSO3_Vt8045b330_Ctor (23 instructions). Initialize the pair-text widget and its owned-string pointers. */
void port_Vt8045b330_Ctor(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Vt8045b260_Ctor,self);g_w32(ctx,self+UIW_VTABLE,G_VTABLE_TPAIRTEXT);write_f32(ctx,self+0x18,C44(C44_F32_18_0_A));g_w32(ctx,self+0x28,0xFFFFFFFFu);g_w32(ctx,self+PAIRTEXT_TEXT_A,0);g_w32(ctx,self+PAIRTEXT_TEXT_B,0);g_w32(ctx,self+0x1C,0);ctx->gpr[3]=self;}
/** 80170938 PSO3_Heap_FreeTo_Thunk4 (23 instructions). Find an unused heap-tracking slot, releasing the oldest entry if all thirty slots are occupied. */
void port_Heap_FreeTo_Thunk4(CPUState* ctx){for(u32 i=0;i<30;++i)if(!g_u32(ctx,G_WIN_SUB_HEAP_TABLE+i*4)){ctx->gpr[3]=i;return;}guest_call(ctx,PSO3_Heap_FreeTo_Thunk,0);ctx->gpr[3]=29;}
/** 8014E3EC PSO3_MemCard_WriteFile (23 instructions). Capture the current date and forward the original file-write arguments and flags. */
void port_MemCard_WriteFile(CPUState* ctx){u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],d=ctx->gpr[6],sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_DateTime_Get,sp+8);guest_call(ctx,PSO3_MemCard_WriteFileImpl,a,b,c,d,sp+8,0x800000FFu);port_frame_leave(ctx,0x20);}
/** 8014C5A0 PSO3_Sound_FXCtrl14 (24 instructions). Publish changed effect-controller values only while the sound object is active. */
void port_Sound_FXCtrl14(CPUState* ctx){u32 self=ctx->gpr[3];if(!g_u32(ctx,self+0xC)&&g_u32(ctx,self+SNDFX_SENT)!=g_u32(ctx,self+SNDFX_WANT)){guest_call(ctx,SDK_sndFXCtrl14,g_u32(ctx,self+SNDFX_HANDLE),0x80,g_u32(ctx,self+SNDFX_WANT)&0xFFFF);g_w32(ctx,self+SNDFX_SENT,g_u32(ctx,self+SNDFX_WANT));}}
/** 8013300C PSO3_StrBuf_Append (24 instructions). Append at most 255 bytes to the global string buffer, terminate it and advance the buffer cursor. */
void port_StrBuf_Append(CPUState* ctx){u32 src=ctx->gpr[3],len=guest_call(ctx,PSO3_strnlen,src,255);guest_call(ctx,SDK_strncpy,g_u32(ctx,G_STRBUF_CURSOR),src,len);u32 dst=g_u32(ctx,G_STRBUF_CURSOR);g_w8(ctx,dst+len,0);g_w32(ctx,G_STRBUF_CURSOR,g_u32(ctx,G_STRBUF_CURSOR)+len);ctx->gpr[3]=dst;}
/* WEntry fields (named in readability round 3). */
enum {
    WENTRY_TEXT2 = 0x28,   /* second owned string (count text) */
};

/** 8015F8E8 PSO3_WEntry_SetOwnedStrCount (24 instructions). Format the count into the shared buffer and replace the widget-owned count string. */
void port_WEntry_SetOwnedStrCount(CPUState* ctx){u32 self=ctx->gpr[3],count=ctx->gpr[4];guest_call(ctx,PSO3_StrBuf_Reset);guest_call(ctx,PSO3_StrBuf_Append,GUEST_R2-0x5E80);guest_call(ctx,PSO3_StrBuf_AppendInt,count);u32 text=guest_call(ctx,PSO3_StrBuf_GetBase);g_w32(ctx,self+WENTRY_TEXT2,guest_call(ctx,PSO3_WEntry_SetOwnedStr,self,text,g_u32(ctx,self+WENTRY_TEXT2),16,1));}
/** 802A4CC8 PSO3_ByteSwap16At2And32Alt2 (24 instructions). Convert packet header fields and its four 32-bit payload words in original call order. */
void port_ByteSwap16At2And32Alt2(CPUState* ctx){u32 p=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16AtPlus2,p);guest_call(ctx,PSO3_ByteSwap16InPlace,p+4);guest_call(ctx,PSO3_ByteSwap16InPlace,p+6);for(u32 i=0;i<4;++i)guest_call(ctx,PSO3_ByteSwap32InPlace,p+8+i*4);}
/** 80153670 PSO3_Heap_AllocThunk7 (24 instructions). Configure the checkbox parameters, allocate its window and construct it when allocation succeeds. */
void port_Heap_AllocThunk7(CPUState* ctx){u32 parent=ctx->gpr[3],params=ctx->gpr[4],data=ctx->gpr[5];guest_call(ctx,PSO3_Params8045bbdc_Set,params,6);u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x94);if(p)guest_call(ctx,PSO3_TWindowCheckBox_Create,p,parent,data);}
/* TCDeckEdit fields (named in readability round 3). */
enum {
    DECKEDIT_CARD_BASE_SLOT = 0x27C,   /* s32 base slot index the wrapped card lookup adds the visible index to */
};

/** 8027A14C PSO3_Table_LookupWrapped18 (25 instructions). Validate a visible deck index and resolve a single wrapped table index. */
void port_Table_LookupWrapped18(CPUState* ctx){u32 self=ctx->gpr[3],index=ctx->gpr[4];if(index>5){ctx->gpr[3]=0xFFFFFFFFu;return;}s32 id=(s32)guest_call(ctx,PSO3_Table_WrapIndexAlt,self,g_u32(ctx,self+DECKEDIT_CARD_BASE_SLOT)+index);ctx->gpr[3]=id>=0&&id<=25?(u32)id:0xFFFFFFFFu;}
/** 801C19F0 PSO3_Pad_AnyPressedRepeat (25 instructions). Combine both repeat-query sources without short-circuiting the second source. */
void port_Pad_AnyPressedRepeat(CPUState* ctx){u32 mask=ctx->gpr[4],a=guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_RECORD_COPY,mask,6,1),b=guest_call(ctx,PSO3_Pad_IsPressedRepeat,G_PAD_STATE,mask,6,1);ctx->gpr[3]=a|b;}
/** 80279E18 PSO3_TCDeckEdit_GetCardObjViaThunk2 (25 instructions). Resolve a valid current deck entry, optionally store its pointer and return whether it exists. */
void port_TCDeckEdit_GetCardObjViaThunk2(CPUState* ctx){u32 self=ctx->gpr[3],out=ctx->gpr[4];if(!guest_call(ctx,PSO3_Object_CheckRange61c,self)){ctx->gpr[3]=0;return;}u32 p=guest_call(ctx,PSO3_TCDeckEdit_GetCardObj_Thunk2,self,g_u32(ctx,self+DECKEDIT_SELECTED));if(out)g_w32(ctx,out,p);ctx->gpr[3]=p!=0;}
/** 8030BF9C PSO3_TAdjustDeck_Update (25 instructions). Dispatch validation, adjustment notices and save states for the deck-adjustment task. */
void port_TAdjustDeck_Update(CPUState* ctx){u32 self=ctx->gpr[3],state=g_u32(ctx,self+ADJDECK_STATE);static const u32 calls[]={PSO3_TAdjustDeck_State_ValidateDecks,PSO3_TAdjustDeck_State_NoticeInvalid,PSO3_TAdjustDeck_State_NoticeAdjusted,PSO3_TAdjustDeck_State_Save};if(state<4)guest_call(ctx,calls[state],self);}
/** 801C9C08 PSO3_Str_FitsIn128_Thunk (26 instructions). Append the newline prompt marker only when the bounded sentence buffer has room. */
void port_Str_FitsIn128_Thunk(CPUState* ctx){u32 dst=ctx->gpr[3],size=ctx->gpr[4],n=g_u32(ctx,size);if(guest_call(ctx,PSO3_Str_FitsIn128,3,size)){g_w8(ctx,dst+n++,10);g_w8(ctx,dst+n++,'>');g_w8(ctx,dst+n++,' ');}g_w32(ctx,size,n);}
/** 801CA290 PSO3_ByteSwap16And32_Alt6 (26 instructions). Convert the ten 16-bit record fields followed by its two trailing words. */
void port_ByteSwap16And32_Alt6(CPUState* ctx){u32 p=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16InPlace,p);guest_call(ctx,PSO3_ByteSwap16InPlace,p+2);for(u32 i=0;i<8;++i)guest_call(ctx,PSO3_ByteSwap16InPlace,p+4+i*2);guest_call(ctx,PSO3_ByteSwap32InPlace,p+0x14);guest_call(ctx,PSO3_ByteSwap32InPlace,p+0x18);}
/** 8027BD2C PSO3_CharCtl_TickSubState (27 instructions). Dispatch the deck substate table, retaining its no-op entry and shared character-selection states. */
void port_CharCtl_TickSubState(CPUState* ctx){u32 self=ctx->gpr[3],state=g_u32(ctx,self+DECKEDIT_SUBSTATE);static const u32 calls[]={0,PSO3_TCDeckEdit_CloseAndResetState,PSO3_TCDeckEdit_OpenSetNameSubMenu,PSO3_TCDeckEdit_ResetSelectionState,PSO3_TCDeckEdit_RebuildMainScreenAndDestroyDeck,PSO3_TCDeckEdit_OpenSelectCharaSubMenu,PSO3_TCDeckEdit_OpenSelectCharaSubMenu,PSO3_TCDeckEdit_OpenSelectCharaSubMenu};if(state<8&&calls[state])guest_call(ctx,calls[state],self);}
/* TWindowMenu fields (named in readability round 3). */
enum {
    WINDOW_HEIGHT = 0x50,   /* f32 current window height (animates to the target) */
    WINDOW_SCROLL = 0x7C,   /* -> WinScroll helper, 0 when the window has no scrollbar */
    WINDOW_SCROLL_POS = 0x6C,   /* f32 pair; +4 (0x70) is the list scroll offset, clamped by ClampGap */
};

/** 8016F010 PSO3_Float_ClampGap_ThunkB (27 instructions). Clamp the owned menu gap against its dynamic available height and optional scrollbar width. */
void port_Float_ClampGap_ThunkB(CPUState* ctx){u32 self=ctx->gpr[3];if(g_u32(ctx,self+0x80)){u32 sp=port_frame_enter(ctx,0x10);write_f32(ctx,sp+8,C44(C44_F32_0_0_A));f32 h=(f32)(g_f32(ctx,self+WINDOW_HEIGHT)-C44(C44_F32_20_0_B));if(g_u32(ctx,self+WINDOW_SCROLL))h=(f32)(h-C44(C44_F32_6_0_B));write_f32(ctx,sp+0xC,h);guest_call(ctx,PSO3_Float_ClampGap,g_u32(ctx,self+0x80),self+WINDOW_SCROLL_POS,sp+8);port_frame_leave(ctx,0x10);}}
/** 80279F98 PSO3_Table_WrapIndexAlt (27 instructions). Adjust a deck index by at most one enabled wrapped-table length. */
void port_Table_WrapIndexAlt(CPUState* ctx){u32 self=ctx->gpr[3],index=ctx->gpr[4];if(guest_call(ctx,PSO3_Object_Check6,self)){u32 size=guest_call(ctx,PSO3_Object_RoundUp130To3,self);if((s32)index<0)index+=size;else if((s32)size<=(s32)index)index-=size;}ctx->gpr[3]=index;}
/** 801C98D4 PSO3_TextTable_FormatByLanguage (27 instructions). Dispatch sentence composition for the selected language, using the original default composer. */
void port_TextTable_FormatByLanguage(CPUState* ctx){u32 call;switch(g_s32(ctx,G_TEXTTBL_MODE)){case 0:call=PSO3_WordSelect_ComposeSentenceE;break;case 2:call=PSO3_WordSelect_ComposeSentenceB;break;case 3:call=PSO3_WordSelect_ComposeSentenceA;break;case 4:call=PSO3_WordSelect_ComposeSentenceC;break;default:call=PSO3_WordSelect_ComposeSentenceD;}guest_call(ctx,call);}
/** 80162778 PSO3_TPairText_Dtor (27 instructions). Release both owned text buffers, destroy the widget base and conditionally free self. */
void port_TPairText_Dtor(CPUState* ctx){u32 self=ctx->gpr[3];s16 flag=(s16)ctx->gpr[4];if(self){g_w32(ctx,self+UIW_VTABLE,G_VTABLE_TPAIRTEXT);guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,self+PAIRTEXT_TEXT_B));guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,self+PAIRTEXT_TEXT_A));guest_call(ctx,PSO3_TUIWidgetBase2_Dtor,self,0);if(flag>0)guest_call(ctx,PSO3_SysFree_8002C634,self);}ctx->gpr[3]=self;}
/** 801C9E28 PSO3_Str_AppendBounded (27 instructions). Append a non-null string only when it fits the tracked sentence buffer capacity. */
void port_Str_AppendBounded(CPUState* ctx){u32 src=ctx->gpr[3],dst=ctx->gpr[4],size=ctx->gpr[5];if(src){u32 n=guest_call(ctx,SDK_strlen,src);if(guest_call(ctx,PSO3_Str_FitsIn128,n,size)){guest_call(ctx,SDK_strncpy,dst+g_u32(ctx,size),src,n);g_w32(ctx,size,g_u32(ctx,size)+n);}}}
/* TTextEntryWidgetE fields (named in readability round 3). */
enum {
    KBDW_TEXT = 0x6C,   /* -> text object being edited */
};

/* Text fields (named in readability round 3). */
enum {
    TEXT_COUNT = 0x10,   /* u32 character count of the text object */
};

/** 801631C4 PSO3_TTextEntryWidgetE_UpdateState (27 instructions). Consume the pending edit flag or delete a character and reset an emptied active entry. */
void port_TTextEntryWidgetE_UpdateState(CPUState* ctx){u32 self=ctx->gpr[3],flags=g_u16(ctx,self+KBDW_FLAGS);if(flags&4)g_w16(ctx,self+KBDW_FLAGS,flags&~4u);else{guest_call(ctx,PSO3_Text_DeleteLast,g_u32(ctx,self+KBDW_TEXT));if((g_u16(ctx,self+KBDW_FLAGS)&2)&&!g_u32(ctx,g_u32(ctx,self+KBDW_TEXT)+TEXT_COUNT))guest_call(ctx,PSO3_TTextEntryWidgetE_ResetState,self);}}
/* TCDeckEdit fields (named in readability round 3). */
enum {
    DECKEDIT_MENU_ARG = 0xBC,   /* u32 ctor argument; here the id passed to GetBattleStats */
};

/* BattleStats fields (named in readability round 3). */
enum {
    BSTATS_OPP_RECORDS = 0x12E0,   /* first of 25 opponent records (stride 0x84) */
    BSREC_SLOTS = 0x14,   /* s16 card/slot count of an opponent record, >=1 means populated */
};

/** 8027B118 PSO3_GetBattleStats_Thunk (27 instructions). Build deck entries from each populated opponent record in the battle-stat table. */
void port_GetBattleStats_Thunk(CPUState* ctx){u32 self=ctx->gpr[3],stats=guest_call(ctx,PSO3_GetBattleStats,g_u32(ctx,self+DECKEDIT_MENU_ARG));if(stats)for(u32 i=0;i<25;++i){u32 record=stats+BSTATS_OPP_RECORDS+i*0x84;if(g_s16(ctx,record+BSREC_SLOTS)>=1)guest_call(ctx,PSO3_TCDeckEdit_CreateAndClose,self,record);}}
/** 8014E848 PSO3_Progress_ComputeFromCount (28 instructions). Return full progress for flagged or completed windows, otherwise the signed counter ratio. */
void port_Progress_ComputeFromCount(CPUState* ctx){u32 self=ctx->gpr[3];f32 v=C44(C44_F32_1_0_B);if(!(g_u32(ctx,self+WINDOW_FLAGS)&0x2000)){u32 sp=port_frame_enter(ctx,0x20),n=g_u32(ctx,self+WINDOW_COUNT)^0x80000000u;f32 count=cv44(ctx,sp+8,n,G_F64_I2D_BIAS);ctx->gpr[3]=n;if(!(count>=C44(C44_F32_7_5_B)))v=(f32)(cv44(ctx,sp+0x10,n,G_F64_I2D_BIAS)/C44(C44_F32_7_5_B));port_frame_leave(ctx,0x20);}set_fpr(ctx,1,v);}
/* TCDeckEdit fields (named in readability round 3). */
enum {
    DECKEDIT_WIDGET_COUNT = 0x130,   /* s32 number of widgets in the list (max 25) */
};

/** 8027ACF0 PSO3_TCDeckEdit_GetCardObj_Thunk3 (28 instructions). Find the lowest unused card-object index by restarting the scan after every occupied match. */
void port_TCDeckEdit_GetCardObj_Thunk3(CPUState* ctx){u32 self=ctx->gpr[3],candidate=0,index=0;while((s32)index<g_s32(ctx,self+DECKEDIT_WIDGET_COUNT)){u32 p=guest_call(ctx,PSO3_TCDeckEdit_GetCardObj,self,index++);if(p&&guest_call(ctx,PSO3_Object_Get40B,p)==candidate){index=0;++candidate;}}ctx->gpr[3]=candidate;}
/** 8014F5F0 PSO3_Float_TestAgainstGlobal (29 instructions). Test the global animated coordinate against the open interval described by two float fields. */
void port_Float_TestAgainstGlobal(CPUState* ctx){u32 at=ctx->gpr[4],size=ctx->gpr[5],sp=port_frame_enter(ctx,0x10);f32 n=cv44(ctx,sp+8,(u32)g_s16(ctx,G_WINDOW_IDLE_ANIM_TIMER)^0x80000000u,G_F64_I2D_BIAS);f32 p=(f32)fma(C44(C44_F32_5_0),n,-C44(C44_F32_100_0));set_fpr(ctx,1,p);f32 start=g_f32(ctx,at);ctx->gpr[3]=!(p<=start)&&!(p>=(f32)(start+g_f32(ctx,size)));port_frame_leave(ctx,0x10);}
/* Vt8045b288 fields (named in readability round 3). */
enum {
    ICONROW_HEIGHT = 0x18,   /* f32 row height (18.0 default) */
    ICONROW_ICON_A = 0x20,   /* u8 first icon id (0x35 = none) */
    ICONROW_ICON_B = 0x21,   /* u8 second icon id (0x35 = none) */
    ICONROW_LEFT_TEXT = 0x24,   /* char* left text (owned, null at start) */
    ICONROW_RIGHT_TEXT = 0x28,   /* char* right text (owned, null at start) */
    ICONROW_USER_DATA = 0x1C,   /* u32 user data word (cleared in ctor) */
};

/** 80160B50 PSO3_Vt8045b288_Ctor (29 instructions). Construct an icon-row widget with default glyphs, colors and null owned strings. */
void port_Vt8045b288_Ctor(CPUState* ctx){u32 self=ctx->gpr[3];guest_call(ctx,PSO3_Vt8045b260_Ctor,self);g_w32(ctx,self+UIW_VTABLE,G_VTABLE_TICONROW);write_f32(ctx,self+ICONROW_HEIGHT,C44(C44_F32_18_0_B));g_w8(ctx,self+ICONROW_ICON_A,0x35);g_w8(ctx,self+ICONROW_ICON_B,0x35);g_w32(ctx,self+ICONROW_LEFT_TEXT,0);g_w32(ctx,self+ICONROW_RIGHT_TEXT,0);for(u32 i=0x2C;i<=0x38;i+=4)g_w32(ctx,self+i,0xFFFFFFFFu);g_w32(ctx,self+ICONROW_USER_DATA,0);ctx->gpr[3]=self;}
/* Widget fields (named in readability round 3). */
enum {
    WIDGET_MODE = 0x18,   /* u8 widget mode: 0 normal, 1..2 forced black color */
    WIDGET_COLOR = 0x14,   /* u32 ARGB color sentinel (white / grey / black / -1) */
};

/** 801827B4 PSO3_Object_SetSentinel14 (29 instructions). Select the widget color sentinel from its mode and active flag. */
void port_Object_SetSentinel14(CPUState* ctx){u32 self=ctx->gpr[3],mode=g_u8(ctx,self+WIDGET_MODE);if(mode==0){u32 color=guest_call(ctx,PSO3_Object_CheckBit0Of19Clear,self)?0xFFFFFFFFu:0xFF909090u;g_w32(ctx,self+WIDGET_COLOR,color);}else if(mode<3)g_w32(ctx,self+WIDGET_COLOR,0xFF000000u);}
/* Struct84 fields (named in readability round 3). */
enum {
    OPPREC_DATE = 0x7C,   /* 8-byte date stamp (DateTime_Get format), first word */
    OPPREC_DATE_WORD2 = 0x80,   /* second word of the 8-byte date stamp */
};

/** 8030B81C PSO3_Struct84_Copy (29 instructions). Copy the 132-byte record in its original forward word-pair load/store order. */
void port_Struct84_Copy(CPUState* ctx){u32 dst=ctx->gpr[3],src=ctx->gpr[4];for(u32 i=0;i<4;i+=2){u32 a=g_u32(ctx,src+i*4),b=g_u32(ctx,src+i*4+4);g_w32(ctx,dst+i*4,a);g_w32(ctx,dst+i*4+4,b);}g_w32(ctx,dst+0x10,g_u32(ctx,src+0x10));for(u32 i=0x14;i<0x74;i+=8){u32 a=g_u32(ctx,src+i),b=g_u32(ctx,src+i+4);g_w32(ctx,dst+i,a);g_w32(ctx,dst+i+4,b);}g_w32(ctx,dst+0x74,g_u32(ctx,src+0x74));g_w32(ctx,dst+0x78,g_u32(ctx,src+0x78));u32 a=g_u32(ctx,src+OPPREC_DATE),b=g_u32(ctx,src+OPPREC_DATE_WORD2);g_w32(ctx,dst+OPPREC_DATE,a);g_w32(ctx,dst+OPPREC_DATE_WORD2,b);}
/** 8016CF94 PSO3_GameData_TestFlags10ViaThunk (29 instructions). Resolve a keyboard table byte pair and substitute the alternate first byte when the game-data flag is active. */
void port_GameData_TestFlags10ViaThunk(CPUState* ctx){u32 p=G_GAMEDATA_TESTFLAGS_CODE_TABLE+ctx->gpr[3]*2,a=ctx->gpr[4],b=ctx->gpr[5],data=ctx->gpr[6];g_w8(ctx,a,g_u8(ctx,p));if(g_u8(ctx,a)==0x1A&&guest_call(ctx,PSO3_GameData_TestFlags10_Thunk,data))g_w8(ctx,a,0x1B);g_w8(ctx,b,g_u8(ctx,p+1));}
/* TPairText fields (named in readability round 3). */
enum {
    PAIRTEXT_SCALE = 0xC,   /* f32 scale, reset to 0.0 when text is replaced */
};

/** 8016247C PSO3_Str_DuplicateWithAlloc (29 instructions). Delete the previous owned text and allocate/copy a bounded duplicate of the supplied string. */
void port_Str_DuplicateWithAlloc(CPUState* ctx){u32 self=ctx->gpr[3],text=ctx->gpr[4];guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,self+PAIRTEXT_TEXT_B));g_w32(ctx,self+PAIRTEXT_TEXT_B,0);if(text){write_f32(ctx,self+PAIRTEXT_SCALE,C44(C44_F32_0_0_B));u32 n=guest_call(ctx,PSO3_Str_Len256,text),p=guest_call(ctx,PSO3_OperatorNew_800A5494,n+1);g_w32(ctx,self+PAIRTEXT_TEXT_B,p);guest_call(ctx,SDK_strncpy,g_u32(ctx,self+PAIRTEXT_TEXT_B),text,n+1);}}
/* TObject fields (named in readability round 3). */
enum {
    OBJ_VTABLE = 0x18,   /* -> class vtable */
};

/* TCShopDeckSequence fields (named in readability round 3). */
enum {
    SHOPDECK_NPC_WINDOW = 0x2C,   /* -> NPC/plain shop window created in state 1, opened in state 9 */
    SHOPDECK_TIMER = 0x30,   /* frames since open (reset to 0 here) */
};

/** 80271570 PSO3_TCShopDeckSequence_State9_ShowGoodbye (29 instructions). Show the shop goodbye message through its virtual handler and advance to the final state. */
void port_TCShopDeckSequence_State9_ShowGoodbye(CPUState* ctx){u32 self=ctx->gpr[3],text=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x27,0x4B);guest_call(ctx,g_u32(ctx,g_u32(ctx,self+OBJ_VTABLE)+0x1C),self,text,1);u32 win=g_u32(ctx,self+SHOPDECK_NPC_WINDOW);if(win)guest_call(ctx,PSO3_TWindow_OpenWithSE,win);guest_call(ctx,PSO3_TShopWindowBase_Set_20,self,10);g_w32(ctx,self+SHOPDECK_TIMER,0);}
/** 8027E244 PSO3_TCCAeObjDeck_CreateAlt (29 instructions). Allocate a deck object, duplicate its parent argument and forward the remaining constructor arguments. */
void port_TCCAeObjDeck_CreateAlt(CPUState* ctx){u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],d=ctx->gpr[6],e=ctx->gpr[7],f=ctx->gpr[8],p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x34C);if(p)guest_call(ctx,PSO3_TCCAeObjDeck_Ctor,p,a,a,b,c,d,e,f);}
/** 8030C000 PSO3_TAdjustDeck_Dtor (29 instructions). Delete the owned adjustment window, destroy the task base and conditionally release the object. */
void port_TAdjustDeck_Dtor(CPUState* ctx){u32 self=ctx->gpr[3];s16 flag=(s16)ctx->gpr[4];if(self){g_w32(ctx,self+TOBJ_VTABLE,VTABLE_TAdjustDeck);u32 p=g_u32(ctx,self+ADJDECK_WINDOW);if(p){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,p);g_w32(ctx,self+ADJDECK_WINDOW,0);}guest_call(ctx,PSO3_TObject_Dtor,self,0);if(flag>0)guest_call(ctx,PSO3_Heap_Free,self);}ctx->gpr[3]=self;}
/* TOptionRumble fields (named in readability round 3). */
enum {
    OPTRUMBLE_MENU = 0x28,   /* option menu window (current entry read from it) */
    OPTRUMBLE_SUBMENU = 0x2C,   /* rumble selection child window */
    OPTRUMBLE_SAVED_SELECTION = 0x1D,   /* s8 last rumble selection value seen */
};

/** 801799C8 PSO3_TOptionRumble_OnRumbleOptionChanged (30 instructions). Track the rumble option value and enqueue feedback only when the selected option changes to enabled. */
void port_TOptionRumble_OnRumbleOptionChanged(CPUState* ctx){u32 self=ctx->gpr[3],entry=guest_call(ctx,PSO3_Window_GetCurrentEntry,g_u32(ctx,self+OPTRUMBLE_MENU)),value=guest_call(ctx,PSO3_TWindow_GetEntryAndWEntry1C_Thunk,g_u32(ctx,self+OPTRUMBLE_SUBMENU));if(entry==5&&(s32)g_s8(ctx,self+OPTRUMBLE_SAVED_SELECTION)!=(s32)value){g_w8(ctx,self+OPTRUMBLE_SAVED_SELECTION,value);if(!g_s8(ctx,self+OPTRUMBLE_SAVED_SELECTION))guest_call(ctx,PSO3_Rumble_QueueEvent13_8014DF08,0xC0,15,(u32)g_s16(ctx,self+0x22));}}
/** 8016B658 PSO3_SysAlloc_ThunkB (30 instructions). Create a missing menu cursor-position object and mark the window as owning it. */
void port_SysAlloc_ThunkB(CPUState* ctx){u32 self=ctx->gpr[3];if(!g_u32(ctx,self+MENULAYOUT_SCROLLBAR)){u32 sp=port_frame_enter(ctx,0x20);write_f32(ctx,sp+0xC,C44(C44_F32_0_0_C));write_f32(ctx,sp+8,(f32)(g_f32(ctx,self+SCROLLBAR_HEIGHT)-C44(C44_F32_8_0)));u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,12);if(p)p=guest_call(ctx,PSO3_Object_InitAndClear8,p,sp+8);g_w32(ctx,self+MENULAYOUT_SCROLLBAR,p);g_w32(ctx,self+WINDOW_FLAGS,g_u32(ctx,self+WINDOW_FLAGS)|0x80);port_frame_leave(ctx,0x20);}}
/** 8014D450 PSO3_Table_FindSlotAndCopyDefault (30 instructions). Find the matching table record and copy it into the shared default-record slot. */
void port_Table_FindSlotAndCopyDefault(CPUState* ctx){u32 id=ctx->gpr[3];s32 count=(s32)guest_call(ctx,PSO3_Global_Get4fdc),i=0;for(;i<count;++i){u32 p=guest_call(ctx,PSO3_Table_GetRecordBc,(u32)i);if(guest_call(ctx,PSO3_Object_Get4E,p)==id)break;}if(i<count){u32 p=guest_call(ctx,PSO3_Table_GetRecordBc,(u32)i);guest_call(ctx,PSO3_CopyStruct_Thunk,G_NET_PROFILE_BUFFER,p);}}
/* TWindow fields (named in readability round 3). */
enum {
    WINDOW_TARGET_Y = 0x40,   /* f32 y the window animates to */
};

/** 8015D454 PSO3_WinScroll_Create (30 instructions). Lazily create the numeric-window scrollbar and reserve its horizontal space. */
void port_WinScroll_Create(CPUState* ctx){u32 self=ctx->gpr[3],data=ctx->gpr[4];if(!g_u32(ctx,self+WINDOW_CHILD)){u32 p=guest_call(ctx,PSO3_SysAlloc_8002C654,0x24);if(p)p=guest_call(ctx,PSO3_WinScroll_Ctor,p,data,(u32)g_s16(ctx,self+WINDOW_SENDER_ID));g_w32(ctx,self+WINDOW_CHILD,p);g_w32(ctx,self+WINDOW_FLAGS,g_u32(ctx,self+WINDOW_FLAGS)|0x40);write_f32(ctx,self+WINDOW_TARGET_Y,(f32)(g_f32(ctx,self+WINDOW_TARGET_Y)+C44(C44_F32_6_0_C)));}}
