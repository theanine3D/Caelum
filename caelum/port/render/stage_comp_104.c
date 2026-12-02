/* Batch104: battle camera/UI orchestration and stage-component ownership.
 * Behavior-preserving PAL ports; guest pointers always use the memory accessors. */
#include "port.h"
#include "layout.h"

enum { OBJECT_VTABLE=0x18, COMPONENT_VTABLE=0x0c,
       CALLBACK_VALUE=0x38, CALLBACK_DELAY=0x3c, CALLBACK_LIFE=0x40,
       CALLBACK_STYLE=0x44, CALLBACK_LAYOUT=0x48,
       CAMERA_TARGET_YAW=0xe4, CAMERA_START_YAW=0xe8, CAMERA_YAW=0xec,
       CAMERA_BOARD_X=0xf0, CAMERA_BOARD_Y=0xf4,
       /* TCCPlayerTexCtrl */
       TEXCTRL_MODEL=0x30, TEXCTRL_SAVED_TEX=0x3c,      /* model; 3 saved portrait texture words */
       TEXCTRL_LOADER_LAST=0x2c, TEXCTRL_LOADER_FIRST=0x24, /* loader children, walked downwards */
       /* TCardCameraDirector (names as ui/btl.c, ui/mng.c) */
       CAMDIR_STATE=0x20, CAMDIR_MODE=0x24, CAMDIR_CUR_SHOT=0x70, CAMDIR_EVENT_ID=0x74, CAMDIR_FIELD_78=0x78,
       CAMDIR_WAIT=0x88, CAMDIR_FLAG_8C=0x8c, CAMDIR_INVALIDATE=0x90,
       CAMDIR_SAVED_EVENT_ID=0xc0, CAMDIR_SAVED_FIELD_6C=0xc4, CAMDIR_SHOT_PENDING=0xc8, CAMDIR_SHOT_DELAY=0xcc, CAMDIR_FLAGS=0xe8,
       /* card slot on the board, scene table row, collision hit (names as ai/, battle_2.c, rules/state.c) */
       CARD_X=0x19, CARD_Y=0x1a,
       ROW_FOLDER_COUNT=0xc, ROW_CALLBACKS=0x10, ROWCB_TERMINATE=4, ROWCB_STRIDE=0x10,
       COLLSTATE_FLAGS=0x18,
       OWNER_FLAGS=0xb8,
       DIRECTOR_BUFFER_SIZE=0x44, DIRECTOR_MODE=0x48, DIRECTOR_DRAW_TASK=0xa4,
       /* stage components */
       STAGECOMP_CHILD_A=0x10, STAGECOMP_CHILD_B=0x14,  /* scene: two owned objects */
       STAGETEX_CHILD=0xb8, STAGETEX_WAVE_EMITTERS=0x2c, STAGETEX_VELOCITY_COMPUTER=0x14,
       STAGETEX_VELOCITY_CONSTANT=0x10,
       /* TCGame */
       TCGAME_STAGE_INDEX=0x44,
       /* stack slots of port_BattleCamera_UpdateForPlayer: u64 int-to-double work words */
       STK_START_POSE=8, STK_CONV_A=0x10, STK_CONV_A_LO=0x14, STK_CONV_B=0x18, STK_CONV_B_LO=0x1c,
       /* stack slots of port_TDrawCallbackHolder_Update: two 16-byte colours */
       STK_COLOR_NEG=8, STK_COLOR_POS=0x18,
       /* float constant pool offsets (GUEST_R2 - x) */
       POOL_F32_0_0=0x3f60,   /* f32 0.0 */
       POOL_F32_0_3=0x3e50,   /* f32 0.3: yaw smoothing factor / board follow factor */
       POOL_F32_14_0=0x3e68,  /* f32 14.0: board cell scale */
       POOL_F32_6_0=0x3e6c,   /* f32 6.0: board X origin */
       POOL_F32_4_0=0x3e60,   /* f32 4.0: board Y origin / row scale */
       POOL_F32_35_0=0x5454 };/* f32 35.0: ground probe height */
#define INT_TO_DOUBLE_BIAS G_INT_TO_DOUBLE_BIAS /* f64 2^52+2^31 style bias: int -> double conversion constant */
#define INT_TO_DOUBLE_HI   0x43300000u /* high word of the conversion double */
#define CALLBACK_TEXT_TABLE G_CALLBACK_TEXT_TABLE /* table of text ids per callback style (-1 = none) */
#define CALLBACK_COLOR_POS  G_CALLBACK_COLOR_POS /* 16-byte particle colour for positive values */
#define CALLBACK_COLOR_NEG  G_CALLBACK_COLOR_NEG /* 16-byte particle colour for non-positive values */
#define CAMERA_START_YAW_TABLE G_CAMERA_START_YAW_TABLE /* start yaw per board start-pose direction */
static void set_fpr(CPUState* ctx,unsigned reg,double value){ctx->fpr[reg]=ctx->ps1[reg]=value;}
static void wf104(CPUState* ctx,u32 at,float value){union{float f;u32 u;}v={value};g_w32(ctx,at,v.u);}
static double read_f64(CPUState* ctx,u32 at){union{u64 u;double d;}v={((u64)g_u32(ctx,at)<<32)|g_u32(ctx,at+4)};return v.d;}
static void fmadds_to_fpr(CPUState* ctx,unsigned out,double a,double b,double add){
    double value;if(ppc_fma(ctx,a,b,add,true,false,false,&value))set_fpr(ctx,out,value);
}
static void store_int104(CPUState* ctx,u32 at){
    u64 bits;union{u64 u;double d;}v;
    if(ppc_fctiw(ctx,ctx->fpr[1],true,&bits)){v.u=bits;ctx->fpr[0]=v.d;}
    v.d=ctx->fpr[0];g_w32(ctx,at,(u32)(v.u>>32));g_w32(ctx,at+4,(u32)v.u);
}

/* PSO3_TCCPlayerTexCtrl_Dtor (802CA0F4,65 instructions).
 * r3 controller,r4 signed low-half deletion flag. Return saved portrait texture
 * words to their owner, release its model, mark its three loader children for
 * deletion, destroy TObject and optionally free. Returns self; releases resources. */
void port_TCCPlayerTexCtrl_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],deleting=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    if(self){
        /* set our vtable, then give the saved portrait textures back to their owner */
        g_w32(ctx,self+OBJECT_VTABLE,VTABLE_TCCPlayerTexCtrl);
        guest_call(ctx,PSO3_TCCPlayerTexCtrl_GetPortraitSource,self,sp+8);
        ctx->gpr[3]=g_u32(ctx,sp+8);
        if(ctx->gpr[3])for(u32 i=0;i<3;i++){
            u32 saved=g_u32(ctx,self+TEXCTRL_SAVED_TEX+i*4),owner=g_u32(ctx,sp+8);
            g_w32(ctx,owner+i*4,saved);g_w32(ctx,self+TEXCTRL_SAVED_TEX+i*4,0);
        }
        /* release the model */
        ctx->gpr[3]=g_u32(ctx,self+TEXCTRL_MODEL);
        if(ctx->gpr[3]){guest_call(ctx,PSO3_TBinModel_Release,ctx->gpr[3],1);g_w32(ctx,self+TEXCTRL_MODEL,0);}
        /* mark the three loader children for deletion */
        for(u32 offset=TEXCTRL_LOADER_LAST;;offset-=4){
            ctx->gpr[3]=g_u32(ctx,self+offset);
            if(ctx->gpr[3]){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,ctx->gpr[3]);g_w32(ctx,self+offset,0);}
            if(offset==TEXCTRL_LOADER_FIRST)break;
        }
        /* base destructor, then free if the deleting flag is positive */
        guest_call(ctx,PSO3_TObject_Dtor,self,0);
        if((s16)deleting>0)guest_call(ctx,PSO3_Heap_Free,self);
    }
    ctx->gpr[3]=self;port_frame_leave(ctx,0x20);
}

/* PSO3_TDrawCallbackHolder_Update (802D05E4,85 instructions).
 * r3 timed layout effect. Wait its delay, install signed numeric/text callbacks
 * and the corresponding particle color, update the layout, then expire its life.
 * Missing layouts and expired effects mark themselves for deletion. Draw/UI effects. */
void port_TDrawCallbackHolder_Update(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    u32 layout=g_u32(ctx,self+CALLBACK_LAYOUT);
    /* no layout: nothing to show, delete ourselves */
    if(!layout)guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,self);
    else{
        /* count the start delay down; once it is over, show the value and tick the layout */
        u32 delay=g_u32(ctx,self+CALLBACK_DELAY);ctx->gpr[3]=delay;
        if(delay)g_w32(ctx,self+CALLBACK_DELAY,delay-1);
        else{
            if(g_u32(ctx,self+CALLBACK_VALUE)){
                u32 style=g_u32(ctx,self+CALLBACK_STYLE);
                u32 text=g_u32(ctx,CALLBACK_TEXT_TABLE+style*4);
                ctx->gpr[3]=CALLBACK_TEXT_TABLE;
                if((s32)text>=0)guest_call(ctx,PSO3_LayoutElem_SetTextByIndex_8024EFF0,layout,0x479,text);
                guest_call(ctx,PSO3_TDrawCallbackHolder_SetDrawCallback,g_u32(ctx,self+CALLBACK_LAYOUT),0x47b,0u-g_u32(ctx,self+CALLBACK_VALUE));
                /* styles 0-3 also tint the particles: positive and negative values differ */
                if(g_s32(ctx,self+CALLBACK_STYLE)<4){
                    int positive=g_s32(ctx,self+CALLBACK_VALUE)>0;
                    u32 color=positive?CALLBACK_COLOR_POS:CALLBACK_COLOR_NEG;
                    u32 local=positive?sp+STK_COLOR_POS:sp+STK_COLOR_NEG;
                    for(u32 i=0;i<16;i+=4)g_w32(ctx,local+i,g_u32(ctx,color+i));
                    guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,g_u32(ctx,self+CALLBACK_LAYOUT),local);
                }
            }
            /* run the layout's vtable update (slot 0x0c), then use up one life tick */
            layout=g_u32(ctx,self+CALLBACK_LAYOUT);
            guest_call(ctx,g_u32(ctx,g_u32(ctx,layout)+0x0c),layout);
            ctx->gpr[3]=g_u32(ctx,self+CALLBACK_LIFE);g_w32(ctx,self+CALLBACK_LIFE,ctx->gpr[3]-1);
        }
        /* life used up: delete ourselves */
        if(g_s32(ctx,self+CALLBACK_LIFE)<=0)guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,self);
    }
    port_frame_leave(ctx,0x30);
}

/* TCardCameraDirector fields (named in readability round 3). */
enum {
    CAMDIR_FIELD_7C = 0x7C,   /* DELETE */
};

/* PSO3_TCardCameraDirector_Create (80255560,95 instructions).
 * r3 new director,r4 mode. Construct its camera task, initialize camera/turn
 * state and the shared work buffer, then choose the initial camera mode.
 * Returns self; child allocation and shared-buffer writes are observable. */
void port_TCardCameraDirector_Create(CPUState* ctx){
    u32 self=ctx->gpr[3],mode=ctx->gpr[4];port_frame_enter(ctx,0x10);
    /* base constructor, vtable, mode and buffer size */
    guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,g_u32(ctx,G_TOBJECT_PARENT));
    g_w32(ctx,self+OBJECT_VTABLE,G_TCARDCAMERADIRECTOR_VTABLE);g_w32(ctx,self+DIRECTOR_MODE,mode);
    g_w32(ctx,self+DIRECTOR_BUFFER_SIZE,mode?0:g_u32(ctx,G_CARD_CAMERA_DIRECTOR_BUFFER_SIZE));
    /* mark the camera slots unused (0xffff / 0xffffffff) */
    const u32 half_slots[]={0x4c,0x58,0x64};
    const u32 word_slots[]={0x50,0x5c,0x68,0x54};
    for(unsigned i=0;i<3;i++)g_w16(ctx,self+half_slots[i],0xffff);
    for(unsigned i=0;i<4;i++)g_w32(ctx,self+word_slots[i],0xffffffffu);
    /* allocate the draw-line task and flag it */
    g_w32(ctx,self+DIRECTOR_DRAW_TASK,guest_call(ctx,PSO3_Heap_AllocThunk,self,g_u32(ctx,self+DIRECTOR_BUFFER_SIZE)));
    ctx->gpr[3]=g_u32(ctx,self+DIRECTOR_DRAW_TASK);
    if(ctx->gpr[3])guest_call(ctx,PSO3_TAdDrawLineTask_SetFlag4,ctx->gpr[3]);
    /* clear state words and set the float/turn defaults */
    const u32 cleared[]={0xb4,0xb0,0xa0,0xac,0xb8,0xbc,0xa8,CAMDIR_FLAGS};
    for(unsigned i=0;i<8;i++)g_w32(ctx,self+cleared[i],0);
    set_fpr(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_0_0));
    g_w32(ctx,self+CAMDIR_EVENT_ID,18);g_w32(ctx,self+CAMDIR_FIELD_78,18);g_w32(ctx,self+CAMDIR_FIELD_7C,18);
    g_w32(ctx,self+CAMDIR_WAIT,0);g_w32(ctx,self+CAMDIR_CUR_SHOT,9);g_w32(ctx,self+CAMDIR_FLAG_8C,0);g_w32(ctx,self+CAMDIR_INVALIDATE,0);
    for(u32 offset=0x28;offset<=0x3c;offset+=4)wf104(ctx,self+offset,(float)ctx->fpr[0]);
    g_w32(ctx,self+0x40,0);g_w32(ctx,self+CAMDIR_SAVED_FIELD_6C,0xffffffffu);g_w32(ctx,self+CAMDIR_SAVED_EVENT_ID,18);
    g_w32(ctx,self+CAMDIR_STATE,0xffffffffu);g_w32(ctx,self+CAMDIR_MODE,0xffffffffu);
    g_w32(ctx,self+CAMDIR_SHOT_PENDING,0);g_w32(ctx,self+CAMDIR_SHOT_DELAY,20);
    /* clear the shared work buffer, then pick the initial camera mode */
    guest_call(ctx,SDK_memset,G_DIRECTOR_BASE,0,0x5a18);
    u32 active=guest_call(ctx,PSO3_Battle_GetCardIdFromPlayerSub8C_Thunk);
    guest_call(ctx,PSO3_TCardCameraDirector_SetCameraMode,self,active?0xffffffffu:0);
    ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}

/* PSO3_BattleCamera_UpdateForPlayer (802629F4,167 instructions).
 * r3 player camera frame. Update its layout, derive start/current facing, smooth
 * the signed yaw, install the board callback and follow the first valid card
 * position in each of four card groups. Set its secondary-owner flag for type10.
 * Guest stack holds start pose and integer-conversion words. UI/camera effects. */
void port_BattleCamera_UpdateForPlayer(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    /* update the frame, find the player it follows and its layout */
    guest_call(ctx,PSO3_TCAeFrm_Update_8021DAD0,self);
    u32 frame=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,self);
    u32 player=guest_call(ctx,PSO3_TObject_CallVf12_801DD254,frame,0xffffffffu);
    u32 layout=guest_call(ctx,PSO3_Object_ProcessM_80214604,self);
    if(player){
        /* start yaw: from the team, overridden by the player's board start pose */
        u32 team=guest_call(ctx,PSO3_Battle_GetPlayerTeam_801EF394,player,0xffffffffu);
        g_w32(ctx,self+CAMERA_START_YAW,team?0:0x8000);
        u32 seat=(u32)(s32)(s16)guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC,player);
        frame=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,self);
        u32 board=guest_call(ctx,PSO3_TCFigure_Get6930_80212988,frame);
        if(guest_call(ctx,PSO3_Board_GetPlayerStartPose,board,seat,sp+STK_START_POSE,0))
            g_w32(ctx,self+CAMERA_START_YAW,g_u32(ctx,CAMERA_START_YAW_TABLE+(u32)g_s8(ctx,sp+STK_START_POSE+2)*4));
        frame=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,self);
        u32 owner=guest_call(ctx,PSO3_Obj_GetWord0_801DEA04,frame);
        if(guest_call(ctx,PSO3_CheckThresholdForIndex_802537A0,g_u32(ctx,owner+OWNER_FLAGS))){
            frame=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,self);
            g_w32(ctx,self+CAMERA_TARGET_YAW,guest_call(ctx,PSO3_Object_Get67f8,frame));
        }else g_w32(ctx,self+CAMERA_TARGET_YAW,g_u32(ctx,self+CAMERA_START_YAW));
        /* smooth the signed 16-bit yaw delta by 0.3 (int -> double -> float -> int on the guest stack) */
        u32 old_yaw=g_u32(ctx,self+CAMERA_YAW);
        s32 delta=(s16)(g_u32(ctx,self+CAMERA_TARGET_YAW)-old_yaw);
        g_w32(ctx,sp+STK_CONV_A,INT_TO_DOUBLE_HI);g_w32(ctx,sp+STK_CONV_A_LO,(u32)delta^0x80000000u);
        ctx->fpr[2]=read_f64(ctx,INT_TO_DOUBLE_BIAS);set_fpr(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_0_3));
        ctx->fpr[1]=read_f64(ctx,sp+STK_CONV_A);set_fpr(ctx,1,(float)(ctx->fpr[1]-ctx->fpr[2]));
        set_fpr(ctx,1,(float)(ctx->fpr[1]*ctx->fpr[0]));store_int104(ctx,sp+STK_CONV_B);
        g_w32(ctx,self+CAMERA_YAW,old_yaw+(u32)(s32)(s16)g_u32(ctx,sp+STK_CONV_B_LO));
        /* with a layout: install the board draw callback and follow the first valid card */
        if(layout){
            guest_call(ctx,PSO3_AeAnim_ResetChannelFrames_8024EEAC,layout);
            guest_call(ctx,PSO3_LayoutElem_SetDrawCallback_8024EF14,layout,0xe9,PSO3_BattleBoard_RenderSprites,self);
            for(u32 group=0;group<4;group++)for(u32 slot=0;slot<16;slot++){
                u32 card=guest_call(ctx,PSO3_BattlePlayer_GetCardSlotRec_801EF5EC,player,slot,group);
                if(!card || !(g_u32(ctx,card+0x0c)&0x10u) || g_s8(ctx,card+CARD_X)<0 || g_s8(ctx,card+CARD_Y)<0)continue;
                s32 x=g_s8(ctx,card+CARD_X),y=g_s8(ctx,card+CARD_Y);
                g_w32(ctx,sp+STK_CONV_B_LO,(u32)x^0x80000000u);g_w32(ctx,sp+STK_CONV_B,INT_TO_DOUBLE_HI);
                ctx->fpr[3]=read_f64(ctx,INT_TO_DOUBLE_BIAS);set_fpr(ctx,4,g_f32(ctx,GUEST_R2-POOL_F32_14_0));
                ctx->fpr[1]=read_f64(ctx,sp+STK_CONV_B);set_fpr(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_6_0));
                set_fpr(ctx,1,(float)(ctx->fpr[1]-ctx->fpr[3]));set_fpr(ctx,6,g_f32(ctx,self+CAMERA_BOARD_X));
                g_w32(ctx,sp+STK_CONV_A_LO,(u32)y^0x80000000u);set_fpr(ctx,5,g_f32(ctx,GUEST_R2-POOL_F32_0_3));
                fmadds_to_fpr(ctx,2,ctx->fpr[4],ctx->fpr[1],ctx->fpr[0]);
                g_w32(ctx,sp+STK_CONV_A,INT_TO_DOUBLE_HI);set_fpr(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_4_0));
                ctx->fpr[1]=read_f64(ctx,sp+STK_CONV_A);set_fpr(ctx,2,(float)(ctx->fpr[2]-ctx->fpr[6]));
                set_fpr(ctx,1,(float)(ctx->fpr[1]-ctx->fpr[3]));
                fmadds_to_fpr(ctx,2,ctx->fpr[5],ctx->fpr[2],ctx->fpr[6]);
                fmadds_to_fpr(ctx,0,ctx->fpr[4],ctx->fpr[1],ctx->fpr[0]);wf104(ctx,self+CAMERA_BOARD_X,(float)ctx->fpr[2]);
                set_fpr(ctx,1,g_f32(ctx,self+CAMERA_BOARD_Y));set_fpr(ctx,0,(float)(ctx->fpr[0]-ctx->fpr[1]));
                fmadds_to_fpr(ctx,0,ctx->fpr[5],ctx->fpr[0],ctx->fpr[1]);wf104(ctx,self+CAMERA_BOARD_Y,(float)ctx->fpr[0]);
                break;
            }
        }
        /* player type 10 owns the frame as secondary owner */
        u32 type=guest_call(ctx,g_u32(ctx,g_u32(ctx,player+8)+0x14),player);
        guest_call(ctx,PSO3_TCAeFrm_SetSecondaryOwner_80212A30,self,type==10?1:0);
    }
    port_frame_leave(ctx,0x30);
}

/* Stage exit sequences stop audio, dispose HUD/textures, then reverse the stage
 * init table. Keep these host effects in the exact original order. */
static void stage_end104(CPUState* ctx,u32 table,u32 bytes){
    port_frame_enter(ctx,0x10);guest_call(ctx,PSO3_Adx_StopAll);guest_call(ctx,PSO3_Tex_ReleaseInfoDsp);
    guest_call(ctx,PSO3_Tex_ReleaseCardWindow);guest_call(ctx,PSO3_BattleHud_Destroy);guest_call(ctx,PSO3_Scene_CurrentSub_Call4adbc);
    guest_call(ctx,PSO3_InitTable_RunReverse,table,bytes);port_frame_leave(ctx,0x10);
}
/* PSO3_CardMode0C_Stage0C_End (802B49E0,16 instructions).
 * No arguments; terminate stage0C. Result comes from reverse init. Audio/GX effects. */
void port_CardMode0C_Stage0C_End(CPUState* ctx){stage_end104(ctx,G_STAGE0C_INIT_TABLE,0x48);}
/* PSO3_CardMode0D_Stage0D_End (802B4BA4,16 instructions).
 * No arguments; terminate stage0D. Result comes from reverse init. Audio/GX effects. */
void port_CardMode0D_Stage0D_End(CPUState* ctx){stage_end104(ctx,G_STAGE0D_INIT_TABLE,0x40);}

/* PSO3_StageComp_Prop_Dtor (801DD690,22 instructions).
 * r3 prop,r4 signed low-half deletion flag: destroy root, optionally free, return self. */
void port_StageComp_Prop_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],deleting=ctx->gpr[4];port_frame_enter(ctx,0x10);
    if(self){g_w32(ctx,self+COMPONENT_VTABLE,G_STAGECOMP_PROP_VTABLE);guest_call(ctx,PSO3_StageComp_Root_Dtor,self,0);
        if((s16)deleting>0)guest_call(ctx,PSO3_SysFree_8002C634,self);}
    ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}
/* PSO3_StageComp_AnimBase_Dtor (801E0748,28 instructions).
 * r3 animation base,r4 deletion flag. Clear the active-animation singleton only
 * when it points at self, then destroy root/optionally free; return self. */
void port_StageComp_AnimBase_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],deleting=ctx->gpr[4];port_frame_enter(ctx,0x10);
    if(self){
        g_w32(ctx,self+COMPONENT_VTABLE,G_STAGECOMP_ANIMBASE_VTABLE);
        if(g_u32(ctx,G_STAGECOMP_ANIMBASE_INSTANCE)==self)g_w32(ctx,G_STAGECOMP_ANIMBASE_INSTANCE,0);
        guest_call(ctx,PSO3_StageComp_Root_Dtor,self,0);if((s16)deleting>0)guest_call(ctx,PSO3_SysFree_8002C634,self);
    }
    ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}
/* PSO3_StageComp_StageTex_Dtor (802BDDB8,38 instructions).
 * r3 textured prop,r4 deletion flag. Delete its child, destroy five velocity
 * entries and both scalar velocity members, then prop/free; return self. */
void port_StageComp_StageTex_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],deleting=ctx->gpr[4];port_frame_enter(ctx,0x10);
    if(self){
        g_w32(ctx,self+COMPONENT_VTABLE,G_STAGETEX_VTABLE);
        guest_call(ctx,PSO3_Object_DeleteAndSysFree2,g_u32(ctx,self+STAGETEX_CHILD),1);
        guest_call(ctx,SDK___destroy_arr,self+STAGETEX_WAVE_EMITTERS,PSO3_TWaveEmitter_Dtor,0x1c,5);
        guest_call(ctx,PSO3_TVelocityComputer_Dtor,self+STAGETEX_VELOCITY_COMPUTER,0xffffffffu);
        guest_call(ctx,PSO3_TVelocityConstant_Dtor,self+STAGETEX_VELOCITY_CONSTANT,0xffffffffu);
        guest_call(ctx,PSO3_StageComp_Prop_Dtor,self,0);if((s16)deleting>0)guest_call(ctx,PSO3_SysFree_8002C634,self);
    }
    ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}
/* PSO3_StageComp_Scene_Dtor (801F4330,56 instructions).
 * r3 scene component,r4 deletion flag. Decrement scene count and clear its shared
 * pointer at zero, call its class cleanup, delete both owned objects, then prop/
 * optional free. Return self; owned destructors can release rendering resources. */
void port_StageComp_Scene_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],deleting=ctx->gpr[4];port_frame_enter(ctx,0x10);
    if(self){
        g_w32(ctx,self+COMPONENT_VTABLE,G_VTABLE_SCENEBASE);
        u32 count=g_u32(ctx,G_SCENEBASE_INSTANCE_COUNT)-1;g_w32(ctx,G_SCENEBASE_INSTANCE_COUNT,count);
        if(!count)g_w32(ctx,G_SD_SCENE,0);
        guest_call(ctx,g_u32(ctx,g_u32(ctx,self+COMPONENT_VTABLE)+0x2c),self);
        for(u32 offset=STAGECOMP_CHILD_A;offset<=STAGECOMP_CHILD_B;offset+=4){
            ctx->gpr[3]=g_u32(ctx,self+offset);
            if(ctx->gpr[3]){
                u32 child=ctx->gpr[3];guest_call(ctx,g_u32(ctx,g_u32(ctx,child+OBJECT_VTABLE)+8),child,1);
                g_w32(ctx,self+offset,0);
            }
        }
        guest_call(ctx,PSO3_StageComp_Prop_Dtor,self,0);if((s16)deleting>0)guest_call(ctx,PSO3_SysFree_8002C634,self);
    }
    ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}

/* PSO3_Scene_GetCurrentSubAndVec3 (80191D40,56 instructions).
 * r3 position,r4 optional six-float output. Raise the probe, query the ground
 * using the scene-specific collision mask and require surface flag0x4000.
 * Copy the surface's six floats in order and return1, otherwise return0. */
void port_Scene_GetCurrentSubAndVec3(CPUState* ctx){
    u32 position=ctx->gpr[3],output=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    u32 mask=guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)==0x20?0x4000:0x56ef;
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+8,position);
    set_fpr(ctx,1,g_f32(ctx,sp+12));set_fpr(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_35_0));
    set_fpr(ctx,0,(float)(ctx->fpr[1]+ctx->fpr[0]));wf104(ctx,sp+12,(float)ctx->fpr[0]);
    u32 hit=guest_call(ctx,PSO3_csnVecterUnder,sp+8,mask),result=0;
    if(hit && (g_u32(ctx,g_u32(ctx,hit+4)+COLLSTATE_FLAGS)&0x4000)){
        if(output)for(u32 i=0;i<24;i+=4){set_fpr(ctx,0,g_f32(ctx,g_u32(ctx,hit+4)+i));wf104(ctx,output+i,(float)ctx->fpr[0]);}
        result=1;
    }
    ctx->gpr[3]=result;port_frame_leave(ctx,0x30);
}

/* PSO3_TCGame_DtorStageComponents (802299B0,65 instructions).
 * r3 game,r4 deletion flag. Delete children/card modules, run each selected
 * stage's terminator list in order, reverse shared initialization and clear the
 * current-game pointer if owned. Destroy TObject/optionally free, return self.
 * Terminators retain pass-through registers; lists require a zero triple sentinel.
 * Callees stop audio/release render assets; host effects need independent replay. */
void port_TCGame_DtorStageComponents(CPUState* ctx){
    u32 self=ctx->gpr[3],deleting=ctx->gpr[4];port_frame_enter(ctx,0x20);
    if(self){
        g_w32(ctx,self+OBJECT_VTABLE,0x8047A2DCu);
        guest_call(ctx,PSO3_TObject_DeleteChildren_801348F0,self);guest_call(ctx,PSO3_TCGame_ShutdownCardModules,self);
        ctx->gpr[3]=g_u32(ctx,G_STAGE_SCENE_TABLE);
        u32 stage=ctx->gpr[3]+g_u32(ctx,self+TCGAME_STAGE_INDEX)*32;
        for(u32 pass=0;(s32)pass<g_s32(ctx,stage+ROW_FOLDER_COUNT);++pass){
            u32 entry=g_u32(ctx,stage+ROW_CALLBACKS);
            while(g_u32(ctx,entry)||g_u32(ctx,entry+4)||g_u32(ctx,entry+8)){
                u32 terminate=g_u32(ctx,entry+ROWCB_TERMINATE);
                if(terminate)guest_call(ctx,terminate);
                entry+=ROWCB_STRIDE;
            }
        }
        if(g_s32(ctx,stage+ROW_FOLDER_COUNT)>=2)guest_call(ctx,PSO3_CardBattle_InitObjects);
        guest_call(ctx,PSO3_InitTable_RunReverse,G_PTR_SYS_INIT_MAP_SET_MOD_TEX_INIT,0x70);
        if(g_u32(ctx,G_CURRENT_TCGAME)==self)g_w32(ctx,G_CURRENT_TCGAME,0);
        guest_call(ctx,PSO3_TObject_Dtor,self,0);if((s16)deleting>0)guest_call(ctx,PSO3_Heap_Free,self);
    }
    ctx->gpr[3]=self;port_frame_leave(ctx,0x20);
}
