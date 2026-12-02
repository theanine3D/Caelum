/* Soccer lobby simulation, attached score effects and shared server clock.
 * Canonical PAL ABI for every source region; guest accessors preserve BE data. */
#include "port.h"
#include <math.h>

enum {
    SoccerConfig=G_SCENE, KickRecord=G_SOCCER_SHARED_STATE,
    SoccerPresets=G_SOCCER_PRESETS, SoccerTextures=G_SOCCER_TEXLIST_TABLE,
    LocalPad=G_PAD_STATE, Position=0x38, Velocity=0x344,
    Phase=0x350, LastKick=0x354, GoalLatched=0x360
};
/* Soccer lobby object layouts.  Offsets are from the object pointer (self) unless noted. */
enum {
    /* every TObject: vtable pointer (set to the class table by each constructor) and world position (Vec3) */
    OBJ_VTABLE=0x18, OBJ_POS=0x1C,
    /* score marker (TEventEffects, built by Object_CreateWithVec3D / Alt) */
    MARKER_SIDE=0x28, MARKER_LIFE=0x34, MARKER_ANGLE=0x38, MARKER_SPINNING=0x3C, MARKER_KIND=0x40,
    /* goal celebration (TButtonPromptEffect) */
    CELEB_POS_Y=0x20, CELEB_YAW=0x34, CELEB_START_POS=0x28, CELEB_PARTICLE=0x3C, CELEB_TICKS=0x40, CELEB_AGE=0x44,
    CELEB_MAX_AGE=0x48, CELEB_TRIGGERED=0x4C, CELEB_SIDE=0x50, CELEB_KIND=0x54,
    /* score-cycle controller (TRecordCopier) */
    RECCOPY_LAST_CYCLE=0x1C,
    /* soccer ball (TLobbySoccerBall / TObjEnemy): y and z of the position, gravity, bounce damping, ... */
    BALL_POS_Y=0x3C, BALL_POS_Z=0x40, BALL_GRAVITY=0x33C, BALL_BOUNCE=0x340, BALL_CONTACT=0x30,
    BALL_SPIN_YAW=0x334, BALL_SPIN_PITCH=0x338, BALL_STOPPED=0x358, BALL_STOP_COUNT=0x35C, BALL_VOLUME=0x364,
    /* player object: facing angle */
    PLAYER_ANGLE=0x60,
    /* SoccerConfig record (0x54 bytes copied from SoccerPresets): gravity, bounce, round length in ticks,
     * ball spawn position, the two goal positions, goal radius and mode */
    CFG_GRAVITY=0, CFG_BOUNCE=4, CFG_ROUND_TICKS=0x14, CFG_BALL_SPAWN=0x20,
    CFG_GOAL_A=0x2C, CFG_GOAL_B=0x38, CFG_GOAL_RADIUS=0x44, CFG_MODE=0x48,
    /* KickRecord (shared kick state, also the body of the 6x79 packet): x, y, z, facing angle, goal bit flags,
     * "already consumed" flag, sender phase, button-held flag */
    KICK_X=0, KICK_Y=4, KICK_Z=8, KICK_ANGLE=12, KICK_GOAL_FLAGS=16, KICK_STALE=0x12, KICK_PHASE=20, KICK_HELD=24,
    /* 6x79 kick packet fields */
    PKT79_PHASE=4, PKT79_ANGLE=8, PKT79_X=12, PKT79_Z=16, PKT79_HELD=20,
    /* calendar struct (GetCalendarTime) and "..HH:MM:SS" server clock text */
    CAL_HOUR=4, CAL_MINUTE=5, CAL_SECOND=6, HMS_HOUR=12, HMS_MINUTE=15, HMS_SECOND=18,
    /* system state: saved server-time offset */
    SYS_SERVER_OFFSET=8
};
/* Stack slots (offsets from sp) of the functions below. */
enum {
    STK_CELEB_SPAWN_POS=8, STK_CELEB_SPAWN_Y=12, STK_CELEB_CTRL_PARAMS=0x14, STK_CVT_HI=0x20, STK_CVT_LO=0x24,
    STK_PKT=8, STK_PKT_PHASE=12, STK_PKT_ANGLE=16, STK_PKT_X=20, STK_PKT_Z=24, STK_PKT_HELD=28,
    STK_COPIER_CVT_HI=8, STK_COPIER_CVT_LO=12,
    STK_SPEED_X=8, STK_SPEED_Y=12, STK_SPEED_Z=16, STK_TO_HIT=0x14, STK_TO_HIT_Y=0x18, STK_TO_HIT_Z=0x1C,
    STK_REFLECT=0x20, STK_REFLECT_Y=0x24, STK_REFLECT_Z=0x28, STK_SWEEP_START=0x2C, STK_DIR=0x38, STK_END_POS=0x44,
    STK_BALL_EFFECT_POS=8, STK_BALL_EFFECT_Y=12, STK_BALL_NEXT_POS=0x14,
    STK_ACTION_COS=8, STK_ACTION_SIN=12, STK_ACTION_PKT=0x10, STK_ACTION_SLOT=0x12, STK_ACTION_DIR_X=0x14,
    STK_ACTION_DIR_Z=0x18, STK_ACTION_ZERO=0x1C,
    STK_CALENDAR=8
};
/* Small-data (r13) globals. */
enum {
    SDA_PARENT_A=-0x5064, SDA_PARENT_B=-0x5058, SDA_BALL_MODEL=-0x5620, SDA_LOCAL_SLOT=-0x5BB8,
    SDA_CLOCK_SYNC_COUNT=-0x5DF0, SDA_CLOCK_SAVED_OFFSET=-0x5DEC
};
/* Constant pool (r2) floats, read from the DOL. */
enum {
    POOL_18=-0x6A90,        /* f32 18.0 */
    POOL_0_001=-0x6A8C,     /* f32 0.001 */
    POOL_16=-0x6A88,        /* f32 16.0 */
    POOL_63=-0x6A84,        /* f32 63.0 */
    POOL_ZERO=-0x6A80,      /* f32 0.0 */
    POOL_ONE=-0x6A74,       /* f32 1.0 */
    POOL_TWO=-0x6A64,       /* f32 2.0 */
    POOL_THREE=-0x6A60,     /* f32 3.0 */
    POOL_NEG_500=-0x6A48,   /* f32 -500.0: ball fell out of the world */
    POOL_TICKS_PER_SEC=-0x7EA0, /* f32 30.0 */
    POOL_HOUR_TICKS=-0x7E9C,    /* f32 108000.0 = one hour of 30 Hz ticks */
    POOL_DAY_TICKS=-0x7E98      /* f32 2592000.0 = 24 hours of ticks */
};
#define CYCLE_TICKS 2592            /* one score cycle = 86.4 s of 30 Hz ticks */
#define CYCLE_COUNT 1000            /* cycle index wraps modulo 1000 */
#define CYCLE_WRAP_DISTANCE 999     /* |difference| of 999 = adjacent cycles across the wrap */
#define SCORE_CAP 999               /* a score table entry at 999 is reset */
#define VT_SCORE_MARKER G_VT_SCORE_MARKER /* vtable: TEventEffects */
#define VT_CELEBRATION G_VT_CELEBRATION  /* vtable: TButtonPromptEffect */
#define VT_RECORD_COPIER G_VT_RECORD_COPIER /* vtable: TRecordCopier */
#define VT_SOCCER_BALL G_VT_SOCCER_BALL  /* vtable: TLobbySoccerBall */
#define STR_GOOD_BYE G_STR_GOOD_BYE    /* "Good Bye" chat-log text, posted when the ball expires */
#define STR_GOAL G_STR_GOAL        /* "\tC4Goal" chat-log text */
#define ANGLE_SCALE_HI G_ANGLE_SCALE_HI  /* f64 10430.38 (65536 / 2pi): radians to 16-bit angle units; high word */
#define ANGLE_SCALE_LO G_ANGLE_SCALE_LO  /* low word of the same f64 */
#define CTRL_PARAMS_TABLE G_CTRL_PARAMS_TABLE /* 12 bytes handed to ParticleCtrl_Create (0, 0, 0x8000) */

static u32 sda(CPUState* ctx, s32 off) { return ctx->gpr[13]+(u32)off; }
static float constant(CPUState* ctx, s32 off) { return g_f32(ctx,ctx->gpr[2]+(u32)off); }
static void wf(CPUState* ctx,u32 at,float value) { union {float f;u32 u;} v={value};g_w32(ctx,at,v.u); }
static void fp(CPUState* ctx,double value) { ctx->fpr[1]=value;ctx->ps1[1]=value; }
static void copy3(CPUState* ctx,u32 dst,u32 src) { guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,dst,src); }

/* PSO3_TEventEffects_Dtor, 0x800C10BC, 22 instructions: unlink/free the score effect. */
void port_TEventEffects_Dtor(CPUState* ctx) {
    u32 self=ctx->gpr[3];s16 destroy=(s16)ctx->gpr[4];
    /* restore the base-class vtable, run the base destructor, free when called as a deleting destructor */
    if(self) { g_w32(ctx,self+OBJ_VTABLE,VT_SCORE_MARKER);guest_call(ctx,PSO3_TObject_Dtor,self,0);
        if(destroy>0)guest_call(ctx,PSO3_Heap_Free,self); }
    ctx->gpr[3]=self;
}

/* PSO3_Object_CreateWithVec3D, 0x800C1114, 31 instructions: attach an oriented score marker. */
void port_Object_CreateWithVec3D(CPUState* ctx) {
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],side=ctx->gpr[5],kind=ctx->gpr[6],life=ctx->gpr[7],parent=ctx->gpr[8];
    /* base constructor, class vtable, position, then the marker fields (zeroed except side, life, kind) */
    guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,parent);g_w32(ctx,self+OBJ_VTABLE,VT_SCORE_MARKER);
    copy3(ctx,self+OBJ_POS,pos);g_w32(ctx,self+MARKER_SIDE,side);
    g_w32(ctx,self+0x2C,0);g_w32(ctx,self+MARKER_LIFE,life);g_w32(ctx,self+MARKER_ANGLE,0);
    g_w32(ctx,self+0x30,0);g_w32(ctx,self+MARKER_SPINNING,0);g_w32(ctx,self+MARKER_KIND,kind);ctx->gpr[3]=self;
}

/* PSO3_Object_CreateWithVec3Alt, 0x800C1190, 30 instructions: create a goal-side marker. */
void port_Object_CreateWithVec3Alt(CPUState* ctx) {
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],side=ctx->gpr[5],life=ctx->gpr[6],parent=ctx->gpr[7];
    /* same as Object_CreateWithVec3D but the kind is always 0 */
    guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,parent);g_w32(ctx,self+OBJ_VTABLE,VT_SCORE_MARKER);
    copy3(ctx,self+OBJ_POS,pos);g_w32(ctx,self+MARKER_SIDE,side);
    g_w32(ctx,self+0x2C,0);g_w32(ctx,self+MARKER_LIFE,life);g_w32(ctx,self+MARKER_ANGLE,0);
    g_w32(ctx,self+0x30,0);g_w32(ctx,self+MARKER_SPINNING,0);g_w32(ctx,self+MARKER_KIND,0);ctx->gpr[3]=self;
}

/* PSO3_TButtonPromptEffect_Update, 0x800C12D4, 150 instructions: expire or animate a scored goal.
 * Plays sound and creates particles; these side effects must retain their order. */
void port_TButtonPromptEffect_Update(CPUState* ctx) {
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    /* age the effect; at its maximum age burst two particles and delete it */
    s32 age=g_s32(ctx,self+CELEB_AGE);g_w32(ctx,self+CELEB_AGE,(u32)age+1);
    if(age>=g_s32(ctx,self+CELEB_MAX_AGE)) {
        guest_call(ctx,PSO3_Particle_CreateWithArg,self+OBJ_POS,0x45,0x40);
        guest_call(ctx,PSO3_Particle_CreateWithArg,self+OBJ_POS,0x46,0x40);
        guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,self);
    } else {
        u32 triggered=g_u32(ctx,self+CELEB_TRIGGERED);
        if(!triggered) {
            /* wait until the ball sits in this effect's goal: side and kind pick the KickRecord goal bit */
            u32 mask=g_u32(ctx,self+CELEB_SIDE) ? (g_u32(ctx,self+CELEB_KIND)?0x10:1) : (g_u32(ctx,self+CELEB_KIND)?0x20:2);
            if(g_u16(ctx,KickRecord+KICK_GOAL_FLAGS)&mask) {
                guest_call(ctx,PSO3_SE_Play_80130608,0x40028805u,self+OBJ_POS,0,0);
                guest_call(ctx,PSO3_SE_Play_80130608,0x40051915u,self+OBJ_POS,0,0);
                g_w32(ctx,self+CELEB_TRIGGERED,1);
            }
        } else {
            /* triggered: create the particle controller once (not in mode 6) */
            if(!g_u32(ctx,self+CELEB_PARTICLE)) {
                for(u32 i=0;i<12;i+=4)g_w32(ctx,sp+STK_CELEB_CTRL_PARAMS+i,g_u32(ctx,CTRL_PARAMS_TABLE+i));
                if(g_u16(ctx,SoccerConfig+CFG_MODE)!=6)
                    g_w32(ctx,self+CELEB_PARTICLE,guest_call(ctx,PSO3_ParticleCtrl_Create,self+OBJ_POS,sp+STK_CELEB_CTRL_PARAMS,0xC0,2));
            }
            /* count ticks since the trigger; give up after 1000 */
            s32 old_ticks=g_s32(ctx,self+CELEB_TICKS);g_w32(ctx,self+CELEB_TICKS,(u32)old_ticks+1);
            if(old_ticks>=1000)guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,self);
            else {
                /* yaw angle (TButtonPromptEffect +0x34): advanced by 364 (2 degrees) every tick */
                g_w32(ctx,self+CELEB_YAW,g_u32(ctx,self+CELEB_YAW)+364);
                /* first 20 ticks: spark particle 18 units above the effect */
                if(g_s32(ctx,self+CELEB_TICKS)<=20) {
                    copy3(ctx,sp+STK_CELEB_SPAWN_POS,self+OBJ_POS);
                    wf(ctx,sp+STK_CELEB_SPAWN_Y,(float)(g_f32(ctx,sp+STK_CELEB_SPAWN_Y)+constant(ctx,POOL_18)));
                    guest_call(ctx,PSO3_Particle_Create_800348C4,sp+STK_CELEB_SPAWN_POS,0x1DB);
                }
                /* rise with y += 0.001 * ticks^2 (the int-to-double conversion words are left on the stack) */
                u32 ticks=g_u32(ctx,self+CELEB_TICKS),square=ticks*ticks;
                g_w32(ctx,sp+STK_CVT_HI,0x43300000u);g_w32(ctx,sp+STK_CVT_LO,square^0x80000000u);
                float square_f=(float)(s32)square;
                wf(ctx,self+CELEB_POS_Y,(float)fma((double)constant(ctx,POOL_0_001),square_f,g_f32(ctx,self+CELEB_POS_Y)));
                /* keep the particle controller on the effect */
                u32 particle=g_u32(ctx,self+CELEB_PARTICLE);
                if(particle)guest_call(ctx,PSO3_TObj_SetPos70,particle,self+OBJ_POS);
            }
        }
    }
    port_frame_leave(ctx,0x30);
}

/* PSO3_TButtonPromptEffect_Dtor, 0x800C152C, 29 instructions: remove the particle then free. */
void port_TButtonPromptEffect_Dtor(CPUState* ctx) {
    u32 self=ctx->gpr[3];s16 destroy=(s16)ctx->gpr[4];
    if(self) { g_w32(ctx,self+OBJ_VTABLE,VT_CELEBRATION);u32 particle=g_u32(ctx,self+CELEB_PARTICLE);
        if(particle){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,particle);g_w32(ctx,self+CELEB_PARTICLE,0);}
        guest_call(ctx,PSO3_TObject_Dtor,self,0);if(destroy>0)guest_call(ctx,PSO3_Heap_Free,self); }
    ctx->gpr[3]=self;
}

/* PSO3_Object_CreateWithVec3C, 0x800C15A0, 40 instructions: initialize a goal celebration. */
void port_Object_CreateWithVec3C(CPUState* ctx) {
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],life=ctx->gpr[5],side=ctx->gpr[6],kind=ctx->gpr[7],parent=ctx->gpr[8];
    /* position, a copy of it as the start position, then start 16 units lower; counters cleared */
    guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,parent);g_w32(ctx,self+OBJ_VTABLE,VT_CELEBRATION);
    copy3(ctx,self+OBJ_POS,pos);copy3(ctx,self+CELEB_START_POS,self+OBJ_POS);
    wf(ctx,self+CELEB_POS_Y,(float)(g_f32(ctx,self+CELEB_POS_Y)-constant(ctx,POOL_16)));
    g_w32(ctx,self+CELEB_PARTICLE,0);g_w32(ctx,self+CELEB_YAW,0);g_w32(ctx,self+0x38,0);
    g_w32(ctx,self+CELEB_MAX_AGE,life);g_w32(ctx,self+CELEB_AGE,0);g_w32(ctx,self+CELEB_TICKS,0);
    g_w32(ctx,self+CELEB_SIDE,side);g_w32(ctx,self+CELEB_KIND,kind);g_w32(ctx,self+CELEB_TRIGGERED,0);ctx->gpr[3]=self;
}

/* PSO3_Object_CreateWithClockAndAlloc, 0x800C1640, 13 instructions: allocate the cycle controller. */
void port_Object_CreateWithClockAndAlloc(CPUState* ctx) {
    u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x20);
    if(p)p=guest_call(ctx,PSO3_Object_CreateWithClock,p,g_u32(ctx,sda(ctx,SDA_PARENT_A)));
    ctx->gpr[3]=p;
}

/* PSO3_SE_PlayIfHeldAndSend, 0x800C1674, 46 instructions: emit kick sound and6x79 packet. */
void port_SE_PlayIfHeldAndSend(CPUState* ctx) {
    u32 pos=ctx->gpr[3],angle=ctx->gpr[4],phase=ctx->gpr[5],sp=port_frame_enter(ctx,0x30);
    /* build the 6x79 packet on the stack: phase, angle, ball x and z */
    guest_call(ctx,PSO3_Record_InitKind79,sp+STK_PKT);g_w32(ctx,sp+STK_PKT_PHASE,phase);g_w32(ctx,sp+STK_PKT_ANGLE,angle);
    wf(ctx,sp+STK_PKT_X,g_f32(ctx,pos));wf(ctx,sp+STK_PKT_Z,g_f32(ctx,pos+8));
    u32 held=guest_call(ctx,PSO3_Pad_IsHeld,LocalPad,4);
    /* different kick sound when the button is held; the flag goes in the packet, then it is sent */
    guest_call(ctx,PSO3_SE_Play_80130608,held?0x40018511u:0x40028800u,pos,0,0);
    g_w8(ctx,sp+STK_PKT_HELD,held?1:0);guest_call(ctx,PSO3_Net_SendViaDispatch_Thunk10,sp+STK_PKT);port_frame_leave(ctx,0x30);
}

/* PSO3_ByteSwap16At2And32Alt50, 0x800C1760, 19 instructions: endian-convert6x79 fields. */
void port_ByteSwap16At2And32Alt50(CPUState* ctx) {
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16AtPlus2,packet);
    /* the four 32-bit fields: phase, angle, x, z */
    for(u32 off=4;off<=16;off+=4)guest_call(ctx,PSO3_ByteSwap32InPlace,packet+off);
}

/* PSO3_TBinModel_Release_Thunk, 0x800C17C0, 36 instructions: reset kick and release soccer media. */
void port_TBinModel_Release_Thunk(CPUState* ctx) {
    /* park the shared kick at (63, 0, 63) marked consumed, free the ball model, then the nine textures */
    g_w16(ctx,KickRecord+KICK_STALE,1);wf(ctx,KickRecord+KICK_X,constant(ctx,POOL_63));
    wf(ctx,KickRecord+KICK_Y,constant(ctx,POOL_ZERO));wf(ctx,KickRecord+KICK_Z,constant(ctx,POOL_63));g_w32(ctx,KickRecord+KICK_ANGLE,0);
    guest_call(ctx,PSO3_TBinModel_Release,g_u32(ctx,sda(ctx,SDA_BALL_MODEL)),1);g_w32(ctx,sda(ctx,SDA_BALL_MODEL),0);
    for(u32 i=0;i<9;i++){guest_call(ctx,PSO3_Texture_ReleaseAndFree7,g_u32(ctx,SoccerTextures+i*4));g_w32(ctx,SoccerTextures+i*4,0);}
}

/* PSO3_EnemyBall_LoadModels, 0x800C1850, 105 instructions: load ball model and nine texture sets. */
void port_EnemyBall_LoadModels(CPUState* ctx) {
    /* reset the shared kick to the parked state (63, 0, 63), consumed, button not held */
    wf(ctx,KickRecord+KICK_X,constant(ctx,POOL_63));g_w16(ctx,KickRecord+KICK_STALE,1);
    wf(ctx,KickRecord+KICK_Y,constant(ctx,POOL_ZERO));wf(ctx,KickRecord+KICK_Z,constant(ctx,POOL_63));
    g_w32(ctx,KickRecord+KICK_ANGLE,0);g_w8(ctx,KickRecord+KICK_HELD,0);g_w32(ctx,G_SOCCER_COUNTER_TABLE,0);g_w32(ctx,G_SOCCER_COUNTER_TABLE_1,0);
    u32 model=guest_call(ctx,PSO3_SysAlloc_8002C654,0x444);
    if(model)model=guest_call(ctx,PSO3_TBinModel_LoadByName_8001C990,model,5,G_PTR_STR_BIRI_BALL_BML,0,0,0,0);
    g_w32(ctx,sda(ctx,SDA_BALL_MODEL),model);
    /* the nine texture sets (PVM file names in the DOL) */
    static const u32 names[]={G_STR_ROBBY_CHU_GVM,G_STR_BIRI_BALL_GVM,G_STR_BOM_BALL_GVM,G_STR_SOFT_BALL_GVM,G_STR_ROKEORANGE_CHUROKE_GVM,
        G_STR_ROKEBLUE_PSO_CHUROKE_GVM,G_STR_ROBBY_CAT_GVM,G_STR_FD_OBJ804_GORL03_GVM,G_STR_FD_OBJ804_GORL03_B_GVM};
    for(u32 i=0;i<9;i++)g_w32(ctx,SoccerTextures+4*i,guest_call(ctx,PSO3_LoadPvmFileTls,names[i]));
}

/* PSO3_TRecordCopier_Update, 0x800C19F4, 142 instructions: reset scores and spawn on adjacent cycles. */
void port_TRecordCopier_Update(CPUState* ctx) {
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    /* pad combo resets both score slots */
    if(guest_call(ctx,PSO3_Pad_IsHeld,LocalPad,0x10000) && guest_call(ctx,PSO3_Pad_IsPressed,LocalPad,0x400)) {
        guest_call(ctx,PSO3_TRecordCopier_SetGlobalSlot,1,0);guest_call(ctx,PSO3_TRecordCopier_SetGlobalSlot,0,0);
    }
    /* a score at the cap is reset */
    if((s16)guest_call(ctx,PSO3_Table_GetEntrySigned,1)>=SCORE_CAP)guest_call(ctx,PSO3_TRecordCopier_SetGlobalSlot,1,0);
    else if((s16)guest_call(ctx,PSO3_Table_GetEntrySigned,0)>=SCORE_CAP)guest_call(ctx,PSO3_TRecordCopier_SetGlobalSlot,0,0);
    u32 cycle=guest_call(ctx,PSO3_Clock_GetDayIndex),delta=cycle-g_u32(ctx,self+RECCOPY_LAST_CYCLE);
    /* |delta| through fabsf (int-to-double conversion words are left on the stack) */
    g_w32(ctx,sp+STK_COPIER_CVT_HI,0x43300000u);g_w32(ctx,sp+STK_COPIER_CVT_LO,delta^0x80000000u);
    fp(ctx,(double)(s32)delta);guest_call(ctx,PSO3_fabsf_80013FE8);
    s32 distance=(s32)ctx->fpr[1];
    /* the cycle moved on by one (or wrapped): load that cycle's preset and respawn ball and goal markers */
    if(distance==1 || distance==CYCLE_WRAP_DISTANCE) {
        g_w16(ctx,KickRecord+KICK_STALE,1);s32 index=(s32)cycle%10; /* one of the ten presets */
        if(index>=10)index=9;if(index<0)index=0;
        guest_call(ctx,PSO3_TRecordCopier_CopyRecord54,SoccerConfig,SoccerPresets+84*(u32)index);
        u32 p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x3A4);
        if(p)guest_call(ctx,PSO3_TObjEnemy_RegisterFieldObject,p,g_u32(ctx,sda(ctx,SDA_PARENT_A)));
        /* goal-side markers (no kind) */
        for(int side=1;side>=0;side--) {
            p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x44);
            if(p)guest_call(ctx,PSO3_Object_CreateWithVec3Alt,p,SoccerConfig+(side?CFG_GOAL_B:CFG_GOAL_A),(u32)side,
                (u32)g_s16(ctx,SoccerConfig+CFG_ROUND_TICKS),g_u32(ctx,sda(ctx,SDA_PARENT_B)));
        }
        /* preset markers (kind 1) */
        for(int side=1;side>=0;side--) {
            p=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x44);
            if(p)guest_call(ctx,PSO3_Object_CreateWithVec3D,p,SoccerPresets+(side?0x384:0x390),(u32)side,1,
                (u32)g_s16(ctx,SoccerConfig+CFG_ROUND_TICKS),g_u32(ctx,sda(ctx,SDA_PARENT_B)));
        }
    }
    g_w32(ctx,self+RECCOPY_LAST_CYCLE,cycle);port_frame_leave(ctx,0x30);
}

/* TRecordCopier fields (named in readability round 3). */
enum {
    CFG_BALL_REACH = 0x1C,   /* f32 player-ball contact reach / ball burst height offset */
};

/* PSO3_TRecordCopier_CopyRecord54, 0x800C1C2C, 49 instructions: copy a typed84-byte spawn preset.
 * Padding at+0x1A,+0x49..4B is intentionally retained. */
void port_TRecordCopier_CopyRecord54(CPUState* ctx) {
    u32 dst=ctx->gpr[3],src=ctx->gpr[4];
    for(u32 off=0;off<0x14;off+=4)wf(ctx,dst+off,g_f32(ctx,src+off));
    g_w16(ctx,dst+CFG_ROUND_TICKS,g_u16(ctx,src+CFG_ROUND_TICKS));
    for(u32 off=0x16;off<=0x19;off++)g_w8(ctx,dst+off,g_u8(ctx,src+off));
    wf(ctx,dst+CFG_BALL_REACH,g_f32(ctx,src+CFG_BALL_REACH));
    /* The original preloads each pair before either store, preserving aliasing. */
    for(u32 off=0x20;off<=0x38;off+=12){u32 a=g_u32(ctx,src+off),b=g_u32(ctx,src+off+4);g_w32(ctx,dst+off,a);g_w32(ctx,dst+off+4,b);
        if(off<0x38)g_w32(ctx,dst+off+8,g_u32(ctx,src+off+8));}
    g_w32(ctx,dst+0x40,g_u32(ctx,src+0x40));wf(ctx,dst+CFG_GOAL_RADIUS,g_f32(ctx,src+CFG_GOAL_RADIUS));
    g_w16(ctx,dst+CFG_MODE,g_u16(ctx,src+CFG_MODE));wf(ctx,dst+0x4C,g_f32(ctx,src+0x4C));wf(ctx,dst+0x50,g_f32(ctx,src+0x50));
}

/* PSO3_TRecordCopier_Dtor, 0x800C1D1C, 24 instructions: close score window and destroy controller. */
void port_TRecordCopier_Dtor(CPUState* ctx) {
    u32 self=ctx->gpr[3];s16 destroy=(s16)ctx->gpr[4];
    if(self){g_w32(ctx,self+OBJ_VTABLE,VT_RECORD_COPIER);guest_call(ctx,PSO3_TRecordCopier_CallHelper154b28,0x80450000u);
        guest_call(ctx,PSO3_TObject_Dtor,self,0);if(destroy>0)guest_call(ctx,PSO3_Heap_Free,self);}
    ctx->gpr[3]=self;
}

/* PSO3_TRecordCopier_CallHelper154b28, 0x800C1D7C, 8 instructions: close soccer score window. */
void port_TRecordCopier_CallHelper154b28(CPUState* ctx) { guest_call(ctx,PSO3_Window_Close_Thunk8,ctx->gpr[3]); }

/* PSO3_Object_CreateWithClock, 0x800C1D9C, 24 instructions: remember current cycle, create score UI. */
void port_Object_CreateWithClock(CPUState* ctx) {
    u32 self=ctx->gpr[3],parent=ctx->gpr[4];guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,parent);
    /* vtable, current cycle as the last seen cycle, then zero both score slots */
    g_w32(ctx,self+OBJ_VTABLE,VT_RECORD_COPIER);g_w32(ctx,self+RECCOPY_LAST_CYCLE,guest_call(ctx,PSO3_Clock_GetDayIndex));
    guest_call(ctx,PSO3_TWindowTimer_CreateAlt_Thunk);guest_call(ctx,PSO3_TRecordCopier_SetGlobalSlot,1,0);guest_call(ctx,PSO3_TRecordCopier_SetGlobalSlot,0,0);ctx->gpr[3]=self;
}

/* PSO3_Sub6x79_SetSharedState804a24d4, 0x800C1DFC, 27 instructions: receive the shared kick. */
void port_Sub6x79_SetSharedState804a24d4(CPUState* ctx) {
    /* byte-swap, mark the kick fresh (not consumed), copy x, z, angle, held flag and phase; y is 0 */
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And32Alt50,packet);g_w16(ctx,KickRecord+KICK_STALE,0);
    wf(ctx,KickRecord+KICK_X,g_f32(ctx,packet+PKT79_X));wf(ctx,KickRecord+KICK_Y,constant(ctx,POOL_ZERO));
    wf(ctx,KickRecord+KICK_Z,g_f32(ctx,packet+PKT79_Z));g_w32(ctx,KickRecord+KICK_ANGLE,g_u32(ctx,packet+PKT79_ANGLE));
    g_w8(ctx,KickRecord+KICK_HELD,g_u8(ctx,packet+PKT79_HELD));g_w32(ctx,KickRecord+KICK_PHASE,g_u32(ctx,packet+PKT79_PHASE));
}

/* TLobbySoccerBall fields (named in readability round 3). */
enum {
    BALL_VERT_FACTOR = 0x394,   /* f32 vertical bounce factor, damped by BALL_BOUNCE each bounce */
};

/* PSO3_TLobbySoccerBall_MoveWithBounce, 0x800C2118, 174 instructions: sweep and reflect a moving ball. */
void port_TLobbySoccerBall_MoveWithBounce(CPUState* ctx) {
    u32 self=ctx->gpr[3],pos=ctx->gpr[4],vel=ctx->gpr[5],sp=port_frame_enter(ctx,0xC0);
    /* end of the step = pos + vel; direction = normalized vel, speed = its length (no motion: return 0) */
    for(u32 i=0;i<12;i+=4)wf(ctx,sp+STK_END_POS+i,(float)(g_f32(ctx,pos+i)+g_f32(ctx,vel+i)));
    copy3(ctx,sp+STK_DIR,vel);guest_call(ctx,PSO3_Nj_Vec3_Length_8038725C,sp+STK_DIR);double speed=ctx->fpr[1];
    if(speed==constant(ctx,POOL_ZERO)){ctx->gpr[3]=0;port_frame_leave(ctx,0xC0);return;}
    /* sweep start = pos - 3 * vel (back-extended), then collide the segment start..end with the level */
    guest_call(ctx,PSO3_Nj_Vec3_Normalize,sp+STK_DIR);copy3(ctx,sp+STK_SWEEP_START,pos);
    for(u32 i=0;i<12;i+=4){float step=(float)(g_f32(ctx,sp+STK_DIR+i)*speed);
        wf(ctx,sp+STK_SWEEP_START+i,(float)-fma((double)constant(ctx,POOL_THREE),step,-(double)g_f32(ctx,sp+STK_SWEEP_START+i)));}
    u32 hit=guest_call(ctx,PSO3_csnVector,sp+STK_SWEEP_START,sp+STK_END_POS,0x17EF);
    if(hit){
        /* hit: plane = {point[3], normal[3]} of the struck triangle. Reflect vel about the normal:
         * r = vel - 2 (vel . n) n */
        u32 plane=g_u32(ctx,hit+4);float point[3],normal[3];
        for(u32 i=0;i<3;i++){point[i]=g_f32(ctx,plane+4*i);normal[i]=g_f32(ctx,plane+12+4*i);wf(ctx,sp+STK_REFLECT+4*i,g_f32(ctx,vel+4*i));}
        guest_call(ctx,PSO3_Nj_Vec3_Dot_80387044,sp+STK_REFLECT,plane+12);float twice_dot=(float)(constant(ctx,POOL_TWO)*ctx->fpr[1]);
        for(u32 i=0;i<3;i++)wf(ctx,sp+STK_REFLECT+4*i,(float)-fma((double)twice_dot,normal[i],-(double)g_f32(ctx,sp+STK_REFLECT+4*i)));
        /* vector from pos to the hit point in the xz plane (its length is computed and left in fpr[1]) */
        wf(ctx,sp+STK_TO_HIT,(float)(point[0]-g_f32(ctx,pos)));wf(ctx,sp+STK_TO_HIT_Y,constant(ctx,POOL_ZERO));
        wf(ctx,sp+STK_TO_HIT_Z,(float)(point[2]-g_f32(ctx,pos+8)));guest_call(ctx,PSO3_Nj_Vec3_Length_8038725C,sp+STK_TO_HIT);
        /* new horizontal velocity = reflected xz damped by the ball's bounce factor */
        wf(ctx,vel,(float)(g_f32(ctx,sp+STK_REFLECT)*g_f32(ctx,self+BALL_BOUNCE)));
        wf(ctx,vel+8,(float)(g_f32(ctx,sp+STK_REFLECT_Z)*g_f32(ctx,self+BALL_BOUNCE)));
        guest_call(ctx,PSO3_Nj_Vec3_Normalize,sp+STK_REFLECT);
        /* +0x394 (vertical factor, meaning not determined) is damped too and drives the new vertical velocity */
        wf(ctx,self+BALL_VERT_FACTOR,(float)(g_f32(ctx,self+BALL_VERT_FACTOR)*g_f32(ctx,self+BALL_BOUNCE)));
        wf(ctx,vel+4,(float)(g_f32(ctx,sp+STK_REFLECT_Y)*g_f32(ctx,self+BALL_VERT_FACTOR)));
        /* ball nearly stopped (speed < 1 - bounce): zero the velocity */
        wf(ctx,sp+STK_SPEED_X,g_f32(ctx,vel));wf(ctx,sp+STK_SPEED_Z,g_f32(ctx,vel+8));wf(ctx,sp+STK_SPEED_Y,g_f32(ctx,self+BALL_VERT_FACTOR));
        guest_call(ctx,PSO3_Nj_Vec3_Length_8038725C,sp+STK_SPEED_X);
        if(ctx->fpr[1]<(float)(constant(ctx,POOL_ONE)-g_f32(ctx,self+BALL_BOUNCE)))
            for(u32 i=0;i<12;i+=4)wf(ctx,vel+i,constant(ctx,POOL_ZERO));
        /* move to the hit: add the new xz velocity, y rests 0.001 above the surface point along the reflection */
        wf(ctx,pos,(float)(g_f32(ctx,pos)+g_f32(ctx,vel)));
        wf(ctx,pos+8,(float)(g_f32(ctx,pos+8)+g_f32(ctx,vel+8)));
        wf(ctx,pos+4,(float)fma((double)constant(ctx,POOL_0_001),g_f32(ctx,sp+STK_REFLECT_Y),point[1]));
    }
    ctx->gpr[3]=hit?1:0;port_frame_leave(ctx,0xC0);
}

/* PSO3_TLobbySoccerBall_ApplyNetSnapshot, 0x800C282C, 29 instructions: consume non-stale kick. */
void port_TLobbySoccerBall_ApplyNetSnapshot(CPUState* ctx) {
    u32 self=ctx->gpr[3];
    /* a fresh kick that is not older than the last applied one (phase compare): take its position, then set the
     * velocity from the angle; either way mark it consumed */
    if(!g_s16(ctx,KickRecord+KICK_STALE) && g_s32(ctx,self+LastKick)<=g_s32(ctx,KickRecord+KICK_PHASE)) {
        g_w32(ctx,self+LastKick,g_u32(ctx,KickRecord+KICK_PHASE));
        for(u32 i=0;i<12;i+=4)wf(ctx,self+Position+i,g_f32(ctx,KickRecord+i));
        guest_call(ctx,PSO3_Nj_Vec3_LengthAndCopy,self,g_u32(ctx,KickRecord+KICK_ANGLE));
    }
    g_w16(ctx,KickRecord+KICK_STALE,1);
}

/* PSO3_TLobbySoccerBall_Update, 0x800C28A0, 98 instructions: tick lifetime, kick, gravity and bounces. */
void port_TLobbySoccerBall_Update(CPUState* ctx) {
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    /* phase = position inside the 86.4 s cycle; past the round length the ball bursts, says goodbye and is deleted */
    s32 time=(s32)guest_call(ctx,PSO3_Clock_GetServerTime,0),phase=time%CYCLE_TICKS;g_w32(ctx,self+Phase,(u32)phase);
    if(phase>=g_s16(ctx,SoccerConfig+CFG_ROUND_TICKS)) {
        copy3(ctx,sp+STK_BALL_EFFECT_POS,self+Position);wf(ctx,sp+STK_BALL_EFFECT_Y,(float)(g_f32(ctx,sp+STK_BALL_EFFECT_Y)+g_f32(ctx,SoccerConfig+0x1C)));
        guest_call(ctx,PSO3_Particle_CreateWithArg,sp+STK_BALL_EFFECT_POS,0x45,0x40);guest_call(ctx,PSO3_Particle_CreateWithArg,sp+STK_BALL_EFFECT_POS,0x46,0x40);
        u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,self);guest_call(ctx,PSO3_ChatLog_Post,id,STR_GOOD_BYE,0x1B);
        guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,self);
    } else {
        /* goals/kick for the local player, apply a network kick, delete if fallen below -500 */
        guest_call(ctx,PSO3_TLobbySoccerBall_CheckGoalsAndKick,self,g_u32(ctx,sda(ctx,SDA_LOCAL_SLOT))&0xFFFF);
        guest_call(ctx,PSO3_TLobbySoccerBall_ApplyNetSnapshot,self);
        if(g_f32(ctx,self+BALL_POS_Y)<=constant(ctx,POOL_NEG_500))guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,self);
        /* gravity into the y velocity, advance the position, then up to three bounce sweeps */
        copy3(ctx,sp+STK_BALL_NEXT_POS,self+Position);
        wf(ctx,self+Velocity+4,(float)(g_f32(ctx,self+Velocity+4)+g_f32(ctx,self+BALL_GRAVITY)));
        guest_call(ctx,PSO3_Nj_Vec3_Add_80386F6C,self+Position,self+Velocity);
        for(int bounce=0;bounce<3;bounce++) {
            if(!guest_call(ctx,PSO3_TLobbySoccerBall_MoveWithBounce,self,sp+STK_BALL_NEXT_POS,self+Velocity))break;
            copy3(ctx,self+Position,sp+STK_BALL_NEXT_POS);
            for(u32 i=0;i<12;i+=4)wf(ctx,sp+STK_BALL_NEXT_POS+i,(float)(g_f32(ctx,sp+STK_BALL_NEXT_POS+i)+g_f32(ctx,self+Velocity+i)));
        }
    }
    port_frame_leave(ctx,0x30);
}

/* PSO3_TNpcPlayer_SendSub40WithInit, 0x800C2A28, 27 instructions: reset local player's lobby action. */
void port_TNpcPlayer_SendSub40WithInit(CPUState* ctx) {
    u32 sp=port_frame_enter(ctx,0x20);
    /* action packet for the local player: slot and the sin/cos of its facing angle */
    guest_call(ctx,PSO3_TNpcPlayer_InitSub40,sp+STK_ACTION_PKT);
    u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,sda(ctx,SDA_LOCAL_SLOT)));
    if(player) {
        g_w16(ctx,sp+STK_ACTION_SLOT,g_u32(ctx,sda(ctx,SDA_LOCAL_SLOT)));
        guest_call(ctx,PSO3_Nj_SinCosC,player,g_u32(ctx,player+PLAYER_ANGLE),sp+STK_ACTION_SIN,sp+STK_ACTION_COS);
        wf(ctx,sp+STK_ACTION_DIR_X,g_f32(ctx,sp+STK_ACTION_SIN));wf(ctx,sp+STK_ACTION_DIR_Z,g_f32(ctx,sp+STK_ACTION_COS));g_w32(ctx,sp+STK_ACTION_ZERO,0);
        guest_call(ctx,PSO3_TNpcPlayer_SendSub40_Inner,sp+STK_ACTION_PKT);
    }
    port_frame_leave(ctx,0x20);
}

/* PSO3_TLobbySoccerBall_CheckGoalsAndKick, 0x800C2A94, 210 instructions: score goals and kick on contact. */
void port_TLobbySoccerBall_CheckGoalsAndKick(CPUState* ctx) {
    u32 self=ctx->gpr[3],slot=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,slot&0xFFFF);
    if(player) {
        /* four goals (two from the config, two from the preset table); a ball resting inside one sets its bit in
         * KickRecord's goal flags and scores once (latched) */
        static const u32 goals[]={SoccerConfig+CFG_GOAL_A,SoccerConfig+CFG_GOAL_B,G_SOCCER_GOAL_C,G_SOCCER_GOAL_D};
        static const u32 bits[]={2,1,0x10,0x20};
        for(u32 i=0;i<4;i++) {
            guest_call(ctx,PSO3_Nj_Vec3_Distance_803906A8,goals[i],self+Position);
            if(ctx->fpr[1]<=g_f32(ctx,SoccerConfig+CFG_GOAL_RADIUS)) {
                guest_call(ctx,PSO3_Nj_Vec3_Length_8038725C,self+Velocity);
                if(ctx->fpr[1]==constant(ctx,POOL_ZERO)) {
                    g_w16(ctx,KickRecord+KICK_GOAL_FLAGS,g_u16(ctx,KickRecord+KICK_GOAL_FLAGS)|bits[i]);
                    if(!g_u32(ctx,self+GoalLatched)) {
                        guest_call(ctx,i<2?PSO3_Table_IncEntry:PSO3_Table_Add3,(i==0 || i==3)?1:0);
                        g_w32(ctx,self+GoalLatched,1);
                    }
                }
            }
        }
        /* announce a goal in the chat log; release the latch once the ball is out of every goal */
        u32 flags=g_u16(ctx,KickRecord+KICK_GOAL_FLAGS);
        if((flags&0x33) && !(flags&0xC)) {
            u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,self);guest_call(ctx,PSO3_ChatLog_Post,id,STR_GOAL,0x1B);
        }
        if(!(g_u16(ctx,KickRecord+KICK_GOAL_FLAGS)&0x33) && g_u32(ctx,self+GoalLatched))g_w32(ctx,self+GoalLatched,0);
        /* count each time the ball comes to rest ("Go!" text from the constant pool is posted) */
        guest_call(ctx,PSO3_Nj_Vec3_Length_8038725C,self+Velocity);double speed=ctx->fpr[1];
        if(speed==constant(ctx,POOL_ZERO)) {
            if(!g_u32(ctx,self+BALL_STOPPED)) {
                g_w32(ctx,self+BALL_STOP_COUNT,g_u32(ctx,self+BALL_STOP_COUNT)+1);
                u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,self);guest_call(ctx,PSO3_ChatLog_Post,id,ctx->gpr[2]-0x6A44u,0x1B);
            }
            g_w32(ctx,self+BALL_STOPPED,1);
        } else g_w32(ctx,self+BALL_STOPPED,0);
        /* player touches the ball (within the config reach): on first contact work out the kick angle with atan2f
         * (ball minus player, x and z) in 16-bit angle units; a resting ball is kicked and the kick is sent */
        guest_call(ctx,PSO3_Nj_Vec3_Distance_803906A8,self+Position,player+Position);
        if(ctx->fpr[1]>g_f32(ctx,SoccerConfig+0x1C))g_w32(ctx,self+BALL_CONTACT,0);
        else if(g_u32(ctx,self+BALL_CONTACT)!=1) {
            g_w32(ctx,self+BALL_CONTACT,1);
            fp(ctx,(float)(g_f32(ctx,self+Position)-g_f32(ctx,player+Position)));
            ctx->fpr[2]=(float)(g_f32(ctx,self+BALL_POS_Z)-g_f32(ctx,player+BALL_POS_Z));ctx->ps1[2]=ctx->fpr[2];
            guest_call(ctx,PSO3_atan2f_8001594C);
            union {u64 u;double d;} scale;scale.u=((u64)g_u32(ctx,ANGLE_SCALE_HI)<<32)|g_u32(ctx,ANGLE_SCALE_LO);
            s32 angle=(s32)(scale.d*ctx->fpr[1]);
            if(speed==constant(ctx,POOL_ZERO)) {
                guest_call(ctx,PSO3_SE_PlayIfHeldAndSend,self+Position,(u32)angle,g_u32(ctx,self+Phase));
                guest_call(ctx,PSO3_TNpcPlayer_SendSub40WithInit,self);
            }
        }
    }
    port_frame_leave(ctx,0x30);
}

/* PSO3_TLobbySoccerBall_Dtor, 0x800C2ED4, 26 instructions: unregister, detach collision and free. */
void port_TLobbySoccerBall_Dtor(CPUState* ctx) {
    u32 self=ctx->gpr[3];s16 destroy=(s16)ctx->gpr[4];
    if(self){g_w32(ctx,self+OBJ_VTABLE,VT_SOCCER_BALL);guest_call(ctx,PSO3_TObjFieldBase_Unregister,self);
        guest_call(ctx,PSO3_Object_Clear9cA4,self);guest_call(ctx,PSO3_TObjEnemyBase_Dtor,self,0);
        if(destroy>0)guest_call(ctx,PSO3_Heap_Free,self);}
    ctx->gpr[3]=self;
}

/* TObjEnemy fields (named in readability round 3). */
enum {
    BALL_VOLUME_FLAGS = 0x37C,   /* u32 hit-volume flags of the ball volume (BALL_VOLUME + 0x18) */
};

/* PSO3_TObjEnemy_RegisterFieldObject, 0x800C2F3C, 65 instructions: initialize the ball/collision volume. */
void port_TObjEnemy_RegisterFieldObject(CPUState* ctx) {
    u32 self=ctx->gpr[3],parent=ctx->gpr[4];guest_call(ctx,PSO3_TObjEnemyBase_Ctor,self,parent);
    /* ball starts at rest at the configured spawn point */
    g_w32(ctx,self+OBJ_VTABLE,VT_SOCCER_BALL);
    for(u32 i=0;i<16;i+=4)wf(ctx,self+0x390+i,constant(ctx,POOL_ZERO));
    for(u32 i=0;i<12;i+=4){wf(ctx,self+Velocity+i,constant(ctx,POOL_ZERO));wf(ctx,self+Position+i,g_f32(ctx,SoccerConfig+CFG_BALL_SPAWN+i));}
    g_w32(ctx,self+Phase,0);g_w32(ctx,self+LastKick,0);g_w32(ctx,self+BALL_SPIN_YAW,0);g_w32(ctx,self+BALL_SPIN_PITCH,0);
    /* gravity and bounce damping from the config; the collision volume (zero centre, 2.0 and 1.0 extents) */
    wf(ctx,self+BALL_GRAVITY,g_f32(ctx,SoccerConfig+CFG_GRAVITY));wf(ctx,self+BALL_BOUNCE,g_f32(ctx,SoccerConfig+CFG_BOUNCE));g_w32(ctx,self+BALL_STOPPED,0);
    for(u32 i=0;i<12;i+=4)wf(ctx,self+BALL_VOLUME+i,constant(ctx,POOL_ZERO));
    wf(ctx,self+0x370,constant(ctx,POOL_TWO));wf(ctx,self+0x374,constant(ctx,POOL_ONE));
    g_w32(ctx,self+0x378,1);g_w32(ctx,self+BALL_VOLUME_FLAGS,0x40107);
    guest_call(ctx,PSO3_TObjFieldBase_UseSharedVolume,self,self+BALL_VOLUME);guest_call(ctx,PSO3_TObjFieldBase_AssignIdAndRegister,self);
    g_w32(ctx,self+BALL_STOP_COUNT,0);g_w16(ctx,KickRecord+KICK_GOAL_FLAGS,0);g_w8(ctx,KickRecord+KICK_HELD,0);g_w32(ctx,self+GoalLatched,0);ctx->gpr[3]=self;
}

/* The soccer cycle uses the shared server clock. These retain retail's first-sync
 * fallback and subsequent-sync saved offset policy, including its one-hour bias. */
static s32 calendar_ticks(CPUState* ctx,u32 calendar) {
    guest_call(ctx,PSO3_GetCalendarTime,calendar);
    /* seconds since midnight from hour/minute/second, converted to 30 Hz ticks */
    u32 seconds=(g_u8(ctx,calendar+CAL_HOUR)*60+g_u8(ctx,calendar+CAL_MINUTE))*60+g_u8(ctx,calendar+CAL_SECOND);
    return (s32)(float)((float)seconds*constant(ctx,POOL_TICKS_PER_SEC));
}

/* PSO3_Clock_SyncServerTime, 0x8001B37C, 78 instructions: reconcile server and local time. */
void port_Clock_SyncServerTime(CPUState* ctx) {
    u32 text=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    u32 state=guest_call(ctx,PSO3_SysState_Get5404);
    if(state) {
        /* delta = server time - local time of day, in ticks */
        s32 local=calendar_ticks(ctx,sp+STK_CALENDAR);
        s32 remote=(s32)guest_call(ctx,PSO3_ParseClockHmsToSeconds,text);
        s32 count=g_s32(ctx,sda(ctx,SDA_CLOCK_SYNC_COUNT)),delta=(s32)((u32)remote-(u32)local);
        /* later syncs add one hour (retail bias); wrap into a positive day; first sync saves the offset in the
         * small-data global, later ones store it in the system state */
        if(count>=1)delta=(s32)(float)((float)delta+constant(ctx,POOL_HOUR_TICKS));
        while(delta<0)delta=(s32)(float)((float)delta+constant(ctx,POOL_DAY_TICKS));
        if(count>=1)g_w32(ctx,state+SYS_SERVER_OFFSET,(u32)delta);
        else {g_w32(ctx,sda(ctx,SDA_CLOCK_SAVED_OFFSET),(u32)delta);g_w32(ctx,sda(ctx,SDA_CLOCK_SYNC_COUNT),(u32)count+1);}
    }
    port_frame_leave(ctx,0x30);
}

/* PSO3_ParseClockHmsToSeconds, 0x8001B4BC, 34 instructions: parse HMS and return30Hz ticks. */
void port_ParseClockHmsToSeconds(CPUState* ctx) {
    u32 text=ctx->gpr[3];u32 hour=guest_call(ctx,PSO3_ParseTwoDigits,text+HMS_HOUR);
    u32 minute=guest_call(ctx,PSO3_ParseTwoDigits,text+HMS_MINUTE),seconds=(hour*60+minute)*60;
    seconds+=guest_call(ctx,PSO3_ParseTwoDigits,text+HMS_SECOND);
    ctx->gpr[3]=(u32)(s32)(float)((float)(s32)seconds*constant(ctx,POOL_TICKS_PER_SEC));
}

/* PSO3_Clock_GetDayIndex, 0x8001B574, 15 instructions: retail86.4sec cycle modulo1000. */
void port_Clock_GetDayIndex(CPUState* ctx) {
    s32 time=(s32)guest_call(ctx,PSO3_Clock_GetServerTime,0);ctx->gpr[3]=(u32)((time/CYCLE_TICKS)%CYCLE_COUNT);
}

/* PSO3_Clock_GetServerTime, 0x8001B5B0, 49 instructions: local RTC plus selected offset. */
void port_Clock_GetServerTime(CPUState* ctx) {
    u32 fallback=ctx->gpr[3],sp=port_frame_enter(ctx,0x30),offset;
    u32 state=guest_call(ctx,PSO3_SysState_Get5404);
    /* offset: global default without state; else the first-sync offset (fallback) or the saved one */
    if(!state)offset=guest_call(ctx,PSO3_Global_GetAddr1a5e00);
    else offset=fallback?g_u32(ctx,sda(ctx,SDA_CLOCK_SAVED_OFFSET)):g_u32(ctx,state+SYS_SERVER_OFFSET);
    ctx->gpr[3]=(u32)calendar_ticks(ctx,sp+STK_CALENDAR)+offset;port_frame_leave(ctx,0x30);
}
