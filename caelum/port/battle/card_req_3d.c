/* Battle3d: movement/set-card requests, creature action feedback and card effects. */
#include "port.h"
#include "leafops.h"
#define SD3D(x) (0x80581F20u+(u32)(s32)(x))

/* Request object (TCardRequest..., the task the card client drives), common part. */
enum{REQ_VTABLE=8};
/* Request / active-list vtable slots (byte offsets; same names as sys/battle.c and battle/card_req_2d.c). */
enum{
    SETCARD_VT_NOTIFY=0x24,        /* (req, seq id, debug text): send the request packet */
    REQ_VT_QUERY=0x48,             /* (req, k, 0, 0): nonzero when input k is active / confirmed */
    REQ_VF_GET_CONTROLLER=0x58,    /* returns the battle controller (rules) */
    SETCARD_VT_ACTIVE_UPDATE=0x74  /* active action list object: run the current step */
};
/* Active record / reply packet (record3d / reply3d): the event the request publishes and the answer received. */
enum{
    REC_EVENT=0,        /* event code (1 pick card, 2 coordinates, 8 set card, 9 pick among several) */
    REC_SEAT=4,         /* player seat of the card owner */
    REC_SLOT=8,         /* card slot (15 = card from hand, 16 = none) */
    REC_CARD_ID=0xC,    /* u16 card id */
    REC_ACK=0x6C,       /* set by the idle request to acknowledge */
    REC_X=0x70,         /* target x */
    REC_Y=0x74,         /* target y */
    REC_FLAG78=0x78,    /* set to 1 together with the event code */
    REC_TIMEOUT=0x7C    /* idle time limit in frames (<= 0: none) */
};
/* Card-slot record of a player's hand (BattlePlayer_GetCardSlotRec). */
enum{CARDSLOT_SEAT=0,CARDSLOT_KIND=4,CARDSLOT_CARDREC_ID=6,CARDSLOT_CARD_ID=8};
/* Card placed on the board (ActionPool_FindCard result). */
enum{ONBOARD_CARD_ID=8,ONBOARD_X=0x19,ONBOARD_Y=0x1A};
/* Card definition (Battle_GetCardRecordForPlayer result). */
enum{CARDDEF_TYPE=0x44};
/* Idle request (TCardRequestIdle). */
enum{IDLE_STATE=0x1C,IDLE_TICKS=0x20};
/* Move-card request (CardReq_MoveCard). */
enum{
    MOVECARD_SEAT=0x14,   /* seat of the moved card (-1 unset) */
    MOVECARD_SLOT=0x18,   /* slot of the moved card (-1 unset, 16 none) */
    MOVECARD_DEST_X=0x1C,
    MOVECARD_DEST_Y=0x20,
    MOVECARD_CARD_X=0x24, /* current board x of the card */
    MOVECARD_CARD_Y=0x28,
    MOVECARD_STEP=0x2C,   /* 0..7 stage of the request */
    MOVECARD_FIELD_30=0x30,
    MOVECARD_CARD_ID=0x34 /* u16 */
};
/* Re-init-card request (CardReq_ReInitCard). */
enum{REINIT_STEP=0x14,REINIT_TIMER=0x18,REINIT_SENT=0x1C};
/* Set-card request (CardReq_SetCard). */
enum{
    SETCARD_SEAT=0x14,
    SETCARD_SLOT=0x18,
    SETCARD_FREE_SLOT=0x1C, /* hand slot / seat when the card comes from the hand (slot 15), else -1 */
    SETCARD_DEST_X=0x20,
    SETCARD_DEST_Y=0x24,
    SETCARD_STEP=0x28,    /* 1..9 stage of the request */
    SETCARD_CLIENT_ID=0x2C, /* u16 card id */
    SETCARD_PLAYABLE=0x54
};
/* Vtables written by the constructors. */
#define MOVECARD_VTABLE G_MOVECARD_VTABLE
#define SETCARD_VTABLE G_SETCARD_VTABLE
/* Debug strings passed to OSReport (guest .rodata). */
#define STR_MOVECARD_NOTE_A G_STR_MOVECARD_NOTE_A   /* debug text printed before the MoveCard request */
#define STR_MOVECARD_CALL G_STR_MOVECARD_CALL     /* "TCardClient::task_ptr[pl]->MoveCard( eCardAllIndex( m_nInx ), &pos )" */
#define STR_REINIT_NOTE G_STR_REINIT_NOTE       /* debug text printed before the ReInitCard request */
#define STR_REINIT_CALL G_STR_REINIT_CALL       /* "TCardClient::task_ptr[GetRoot()->GetPlayerNum()]->ReInitCard()" */
/* Constant pool (GUEST_R2 - x) f32 values. */
#define POOL_F32_0_0 0x4790      /* f32 0.0 */
#define POOL_F32_M1_0 0x478C     /* f32 -1.0: "no best cell yet" score */
#define POOL_F32_1_0 0x4788      /* f32 1.0 */
#define POOL_F32_16_0 0x4784     /* f32 16.0: direction-mismatch weight */
#define POOL_F32_0_0_MOJA 0x4578 /* f32 0.0 */
#define POOL_F32_0_0_RIRI 0x450C /* f32 0.0 */
#define POOL_F32_0_0_SHARK 0x44EC /* f32 0.0 */
#define POOL_F32_0_0_DMG 0x4420  /* f32 0.0: damage-number offset lower clamp */
#define POOL_F32_0_0_DMG2 0x441C /* f32 0.0 */
#define POOL_F32_0_995 0x4418    /* f32 0.995 */
#define MAGIC_I2F_BIAS G_MAGIC_I2F_BIAS /* f64 4503601774854144.0 (0x4330000080000000): int-to-float bias */
#define DAMAGE_DEFAULT_OFFSET G_DAMAGE_DEFAULT_OFFSET /* f32[3] = -1.0, -1.0, -1.0: default effect offset */
#define SDA_LARGE_HP_OWNER (-0x46CC) /* r13-0x46CC: figure that owns the large HP display */
/* Figure (TCFigureCreatureBase and subclasses). */
enum{
    FIG_VTABLE=0x18,        /* vtable (+0x48 = query slot) */
    FIG_ANIM_STATE=0xB8,    /* u16 current animation/action index */
    FIG_SCALE_C0=0xC0,      /* f32 */
    FIG_SOUND_POS=0x174,    /* position used for positional sound / effects */
    FIG_VT_QUERY=0x48,      /* vtable slot: query (this) */
    FIG_FLAGS=0x19C         /* state flags: 0x40 = suppress query */
};
/* Stack slots. */
enum{
    FIND_VEC_DELTA=8,       /* vec3: cell - start, normalized */
    FIND_VEC_DIR=0x14,      /* vec3: requested direction */
    FIND_VEC_CELL=0x20,     /* vec3: cell position */
    FIND_VEC_START=0x2C,    /* vec3: start position */
    FIND_BIAS_A=0x38,       /* f64 int-to-float scratch */
    FIND_BIAS_B=0x40,
    FIND_BIAS_C=0x48,
    FIND_BIAS_D=0x50,
    MOVE_POS=8              /* three bytes: x, y, 0 */
};
static void set_fpr_single(CPUState* c,unsigned r,f64 x){c->fpr[r]=(f64)(f32)x;c->ps1[r]=c->fpr[r];}
static void store3d(CPUState* c,u32 a,f64 x){g_w32(c,a,lf_f32bits((f32)x));}
static f64 read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
static void restore3d(CPUState* c,unsigned r,f64 x,f64 paired){
    union{f32 f;u32 u;}p={(f32)paired};if(!(p.u&0x7F800000)&&(p.u&0x7FFFFF))p.u=0;c->fpr[r]=x;c->ps1[r]=p.f;
}
static u32 record3d(CPUState* c,u32 obj){return guest_call(c,PSO3_ActionList_GetActiveRecord_801E5F24,obj);}
static u32 reply3d(CPUState* c,u32 obj){return guest_call(c,PSO3_ActionList_GetActiveField194_801E5E20,obj);}
static u32 active3d(CPUState* c,u32 obj){return guest_call(c,PSO3_ActionList_FindActive,obj);}
static void advance3d(CPUState* c,u32 obj){u32 a=active3d(c,obj);guest_call(c,g_u32(c,g_u32(c,a+REQ_VTABLE)+SETCARD_VT_ACTIVE_UPDATE),a);}
static void event3d(CPUState* c,u32 obj){guest_call(c,PSO3_CardReq_Req8046dc68_SetEventCode,obj);}
static void log3d(CPUState* c,u32 text){c->cr&=~0x02000000u;guest_call(c,SDK_OSReport,text);}
/** Return the player's flag4 mask, or zero for an absent player block. */
/* 801EA788 PSO3_Battle_PlayerHasFlag4: 20 original instructions. */
void port_Battle_PlayerHasFlag4(CPUState* ctx){
    u32 slot=(u32)(s16)ctx->gpr[3];if(guest_call(ctx,PSO3_Battle_GetPlayerBlock38_8022C75C,slot))
        ctx->gpr[3]=g_u32(ctx,guest_call(ctx,PSO3_Battle_GetPlayerBlock38_8022C75C,slot)+8)&4;else ctx->gpr[3]=0;
}
/** Configure AI analysis for a human/CPU player slot. */
/* 801EB310 PSO3_TCardAIAnalysis_SetFlagsFromSlot: 19 original instructions. */
void port_TCardAIAnalysis_SetFlagsFromSlot(CPUState* ctx){
    u32 slot=ctx->gpr[6];if(slot){u32 rec=guest_call(ctx,PSO3_BattlePlayer_GetCardSlotRec_Thunk,ctx->gpr[3],slot);
        s32 kind=g_s16(ctx,rec+CARDSLOT_KIND);if(kind==0||kind==1)guest_call(ctx,PSO3_TCardAIAnalysis_SetFlags3C_Thunk2,(u32)(s8)g_u8(ctx,rec+CARDSLOT_SEAT));}
}
/** Resolve a valid player slot's indirect record, retaining direct records. */
/* 801EF334 PSO3_BattlePlayer_GetCardSlotRec_Thunk: 24 original instructions. */
void port_BattlePlayer_GetCardSlotRec_Thunk(CPUState* ctx){
    u32 obj=ctx->gpr[3],rec=ctx->gpr[4];
    /* No record or seat outside 0..3: nothing to resolve. */
    if(!rec||(s8)g_u8(ctx,rec+CARDSLOT_SEAT)<0||(s8)g_u8(ctx,rec+CARDSLOT_SEAT)>=4){ctx->gpr[3]=0;return;}
    /* Kind 2 records are indirect: look the real record up by seat; others are used directly. */
    if(g_s16(ctx,rec+CARDSLOT_KIND)==2)guest_call(ctx,PSO3_BattlePlayer_GetCardSlotRec_801EF5EC,obj,0,g_u8(ctx,rec+CARDSLOT_SEAT));else ctx->gpr[3]=rec;
}
/** Wait for confirmation or timeout, then acknowledge the active idle request. */
/* 801F063C PSO3_TCardRequestIdle_Update: 48 original instructions. */
void port_TCardRequestIdle_Update(CPUState* ctx){
    u32 obj=ctx->gpr[3];/* count a frame */g_w32(ctx,obj+IDLE_TICKS,g_u32(ctx,obj+IDLE_TICKS)+1);
    if(g_u32(ctx,obj+IDLE_STATE)==0){
        /* Ask the request (vtable slot 0x48) whether it is confirmed; else time out after the record limit. */
        u32 done=guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+REQ_VTABLE)+REQ_VT_QUERY),obj,4,0,0);
        if(!done&&(s32)g_u32(ctx,record3d(ctx,obj)+REC_TIMEOUT)>0)
            done=g_u32(ctx,record3d(ctx,obj)+REC_TIMEOUT)<g_u32(ctx,obj+IDLE_TICKS);
        if(done)g_w32(ctx,obj+IDLE_STATE,1);
    }else if(g_u32(ctx,obj+IDLE_STATE)==1){g_w32(ctx,reply3d(ctx,obj)+REC_ACK,1);guest_call(ctx,PSO3_ActionList_CallActiveVf78,obj);}
}
static f64 biased3d(CPUState* c,u32 sp,unsigned at,u32 v){
    g_w32(c,sp+at+4,v^0x80000000);g_w32(c,sp+at,0x43300000);
    return (f64)(f32)(read_f64(c,sp+at)-read_f64(c,MAGIC_I2F_BIAS));
}
/** Find the usable grid cell closest to the requested direction, weighted by distance. */
/* 801F0BB0 PSO3_TMapGrid16_FindBestCellInDirection: 134 original instructions. */
void port_TMapGrid16_FindBestCellInDirection(CPUState* ctx){
    u32 grid=ctx->gpr[3],start_x=ctx->gpr[4],start_y=ctx->gpr[5],dir_x=ctx->gpr[6],dir_y=ctx->gpr[7];
    u32 out_x=ctx->gpr[8],out_y=ctx->gpr[9],mode=ctx->gpr[10],sp=port_frame_enter(ctx,0xA0);
    /* Save the callee-saved f30/f31 (and paired halves); restored at the end. */
    f64 saved_f30=ctx->fpr[30],saved_ps30=ctx->ps1[30],saved_f31=ctx->fpr[31],saved_ps31=ctx->ps1[31];
    f64 zero=g_f32(ctx,GUEST_R2-POOL_F32_0_0),start_fx=biased3d(ctx,sp,FIND_BIAS_A,start_x),start_fy=biased3d(ctx,sp,FIND_BIAS_B,start_y);
    f64 dir_fx=biased3d(ctx,sp,FIND_BIAS_C,dir_x),dir_fy=biased3d(ctx,sp,FIND_BIAS_D,dir_y);
    /* Start position and requested direction as vec3 (z = 0). */
    store3d(ctx,sp+FIND_VEC_START,start_fx);store3d(ctx,sp+FIND_VEC_START+4,start_fy);store3d(ctx,sp+FIND_VEC_START+8,zero);
    store3d(ctx,sp+FIND_VEC_DIR,dir_fx);store3d(ctx,sp+FIND_VEC_DIR+4,dir_fy);store3d(ctx,sp+FIND_VEC_DIR+8,zero);
    set_fpr_single(ctx,31,g_f32(ctx,GUEST_R2-POOL_F32_M1_0));s32 best_x=-1,best_y=-1;
    /* Scan all 16x16 cells: score = distance * (1 + 16 * (1 - cos angle to the requested direction)); lowest wins. */
    for(u32 cx=0;cx<16;cx++)for(u32 cy=0;cy<16;cy++){
        /* Skip unusable cells and the start cell. */
        if(!guest_call(ctx,PSO3_TMapGrid16_IsCellUsable,grid,cx,cy,mode)||(cx==start_x&&cy==start_y))continue;
        f64 cell_fx=biased3d(ctx,sp,FIND_BIAS_D,cx),cell_fy=biased3d(ctx,sp,FIND_BIAS_C,cy);
        store3d(ctx,sp+FIND_VEC_CELL,cell_fx);store3d(ctx,sp+FIND_VEC_CELL+4,cell_fy);store3d(ctx,sp+FIND_VEC_CELL+8,zero);
        store3d(ctx,sp+FIND_VEC_DELTA,(f64)(f32)(cell_fx-g_f32(ctx,sp+FIND_VEC_START)));
        store3d(ctx,sp+FIND_VEC_DELTA+4,(f64)(f32)(cell_fy-g_f32(ctx,sp+FIND_VEC_START+4)));
        store3d(ctx,sp+FIND_VEC_DELTA+8,(f64)(f32)(zero-g_f32(ctx,sp+FIND_VEC_START+8)));
        /* f30 = cos of the angle between (cell - start) and the direction; f1 = distance. */
        guest_call(ctx,PSO3_Nj_Vec3_Normalize,sp+FIND_VEC_DELTA);guest_call(ctx,PSO3_Nj_Vec3_Dot_80387044,sp+FIND_VEC_DELTA,sp+FIND_VEC_DIR);ctx->fpr[30]=ctx->fpr[1];
        guest_call(ctx,PSO3_Nj_Vec3_Distance_803906A8,sp+FIND_VEC_CELL,sp+FIND_VEC_START);
        set_fpr_single(ctx,3,g_f32(ctx,GUEST_R2-POOL_F32_1_0));set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_0_0));
        set_fpr_single(ctx,2,ctx->fpr[3]-ctx->fpr[30]);set_fpr_single(ctx,4,g_f32(ctx,GUEST_R2-POOL_F32_16_0));
        lf_fma(ctx,2,4,2,3,1,0,0);set_fpr_single(ctx,1,ctx->fpr[1]*ctx->fpr[2]);
        /* Only cells ahead (cos > 0) count; keep the cell with the lowest score (f31 < 0 = none yet). */
        if(!(ctx->fpr[30]<=ctx->fpr[0])&&
           (ctx->fpr[1]<ctx->fpr[31]||!(ctx->fpr[31]>=ctx->fpr[0]))){
            ctx->fpr[31]=ctx->fpr[1];best_x=(s32)cx;best_y=(s32)cy;
        }
    }
    /* Report the cell through the out pointers; r3 = found. */
    if(best_x>=0&&best_y>=0){g_w32(ctx,out_x,(u32)best_x);g_w32(ctx,out_y,(u32)best_y);ctx->gpr[3]=1;}else ctx->gpr[3]=0;
    restore3d(ctx,31,saved_f31,saved_ps31);restore3d(ctx,30,saved_f30,saved_ps30);port_frame_leave(ctx,0xA0);
}
static void create3d(CPUState* c,u32 size,u32 ctor){u32 owner=c->gpr[3],obj=guest_call(c,PSO3_SysAlloc_8002C654,size);
    if(obj)obj=guest_call(c,ctor,obj,owner);c->gpr[3]=obj;}
static void destroy3d(CPUState* c,u32 vt){u32 obj=c->gpr[3],flag=c->gpr[4];if(obj){g_w32(c,obj+REQ_VTABLE,vt);
    guest_call(c,PSO3_TCardRequestBase2_Dtor,obj,0);if((s16)flag>0)guest_call(c,PSO3_SysFree_8002C634,obj);}c->gpr[3]=obj;}
/* 801F1E98 PSO3_CardReq_MoveCard_Create: 18 original instructions. */
void port_CardReq_MoveCard_Create(CPUState* ctx){create3d(ctx,0x38,PSO3_CardReq_MoveCard_Dtor);}
/** Accept movement replies, preserving repeated record/card lookups and stage transitions. */
/* 801F22D8 PSO3_CardReq_MoveCard_OnReplyAdvanceStep: 86 original instructions. */
void port_CardReq_MoveCard_OnReplyAdvanceStep(CPUState* ctx){
    u32 obj=ctx->gpr[3],code=g_u32(ctx,record3d(ctx,obj));
    if(g_u32(ctx,reply3d(ctx,obj))==code){
        u32 step=g_u32(ctx,obj+MOVECARD_STEP);
        /* Step 1: card selected - take seat/slot/destination from the reply and look up the card. */
        if(step==1){
            g_w32(ctx,obj+MOVECARD_DEST_Y,0xFFFFFFFF);g_w32(ctx,obj+MOVECARD_DEST_X,0xFFFFFFFF);g_w32(ctx,obj+MOVECARD_STEP,2);
            g_w32(ctx,obj+MOVECARD_SLOT,g_u32(ctx,reply3d(ctx,obj)+REC_SLOT));g_w32(ctx,obj+MOVECARD_SEAT,g_u32(ctx,reply3d(ctx,obj)+REC_SEAT));
            g_w32(ctx,obj+MOVECARD_DEST_X,g_u32(ctx,reply3d(ctx,obj)+REC_X));g_w32(ctx,obj+MOVECARD_DEST_Y,g_u32(ctx,reply3d(ctx,obj)+REC_Y));
            s32 slot=(s32)g_u32(ctx,obj+MOVECARD_SLOT);
            if(slot>=0&&slot!=16){
                u32 card=guest_call(ctx,PSO3_ActionPool_FindCard,obj,(u32)slot,g_u32(ctx,obj+MOVECARD_SEAT));g_w16(ctx,obj+MOVECARD_CARD_ID,g_u16(ctx,card+ONBOARD_CARD_ID));
                card=guest_call(ctx,PSO3_ActionPool_FindCard,obj,g_u32(ctx,obj+MOVECARD_SLOT),g_u32(ctx,obj+MOVECARD_SEAT));
                if(card){g_w32(ctx,obj+MOVECARD_CARD_X,(u32)(s8)g_u8(ctx,card+ONBOARD_X));g_w32(ctx,obj+MOVECARD_CARD_Y,(u32)(s8)g_u8(ctx,card+ONBOARD_Y));}
            }else g_w16(ctx,obj+MOVECARD_CARD_ID,0xFFFF);
        /* Step 3: destination chosen - take the coordinates from the reply. */
        }else if(step==3){
            g_w32(ctx,obj+MOVECARD_STEP,4);g_w32(ctx,obj+MOVECARD_DEST_X,g_u32(ctx,reply3d(ctx,obj)+REC_X));
            g_w32(ctx,obj+MOVECARD_DEST_Y,g_u32(ctx,reply3d(ctx,obj)+REC_Y));
        }
    }/* Always forward the reply to the child request. */guest_call(ctx,PSO3_TCardRequestBase_ForwardSlot3ToChild,obj);
}
static void choose_event3d(CPUState* c,u32 obj){
    u32 a=active3d(c,obj),count=guest_call(c,PSO3_Object_Get3cE_801E509C,a);
    g_w32(c,record3d(c,obj),(s32)count>1?9:1);g_w32(c,record3d(c,obj)+REC_FLAG78,1);
}
/** Publish card-selection or movement-coordinate events for the current move stage. */
/* 801F2430 PSO3_CardReq_MoveCard_SetEventCode: 51 original instructions. */
void port_CardReq_MoveCard_SetEventCode(CPUState* ctx){
    u32 obj=ctx->gpr[3],step=g_u32(ctx,obj+MOVECARD_STEP);
    /* Step 1 asks for a card; step 3 publishes the target coordinates. */
    if(step==1)choose_event3d(ctx,obj);
    else if(step==3){u32 x=g_u32(ctx,obj+MOVECARD_CARD_X);g_w32(ctx,record3d(ctx,obj)+REC_X,x);
        u32 y=g_u32(ctx,obj+MOVECARD_CARD_Y);g_w32(ctx,record3d(ctx,obj)+REC_Y,y);g_w32(ctx,record3d(ctx,obj),2);}
    event3d(ctx,obj);
}
/** Execute the seven-stage movement request, issuing the original sequence packet. */
/* 801F24FC PSO3_TCardRuler_MoveCard: 105 original instructions. */
void port_TCardRuler_MoveCard(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    switch(g_u32(ctx,obj+MOVECARD_STEP)){
    /* 0: start; 1 and 3: wait for the card / coordinates reply; 2: choose the next step; */
    /* 4: send the MoveCard packet; 5 and 6: issue the client request (6 = with move); */
    /* Step 0: start, go wait for the card reply. */
    case 0:g_w32(ctx,obj+MOVECARD_STEP,1);break;
    /* Steps 1 and 3: run the active step (wait for the reply). */
    case 1:case 3:advance3d(ctx,obj);break;
    /* Step 2: no slot or slot 16 -> client request (5); destination known -> send packet (4); else wait for coordinates (3). */
    case 2:{s32 slot=(s32)g_u32(ctx,obj+MOVECARD_SLOT);
        g_w32(ctx,obj+MOVECARD_STEP,slot<0||slot==16?5:
            (s32)g_u32(ctx,obj+MOVECARD_DEST_X)>=0&&(s32)g_u32(ctx,obj+MOVECARD_DEST_Y)>=0?4:3);break;}
    /* Step 4: if a destination is set, build the (x, y, 0) position and send the MoveCard request packet; then go to step 6. */
    case 4:
        if((s32)g_u32(ctx,obj+MOVECARD_DEST_X)>=0&&(s32)g_u32(ctx,obj+MOVECARD_DEST_Y)>=0){
            g_w8(ctx,sp+MOVE_POS,g_u32(ctx,obj+MOVECARD_DEST_X));g_w8(ctx,sp+MOVE_POS+1,g_u32(ctx,obj+MOVECARD_DEST_Y));g_w8(ctx,sp+MOVE_POS+2,0);
            u32 active=active3d(ctx,obj),seat=(u32)(s16)guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC,active);
            guest_call(ctx,PSO3_Stub_NoOp);log3d(ctx,STR_MOVECARD_NOTE_A);
            u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqIdAndCopy2,g_u32(ctx,G_PLAYER_TABLE+seat*4),g_u32(ctx,obj+MOVECARD_SLOT),sp+MOVE_POS);
            guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+REQ_VTABLE)+SETCARD_VT_NOTIFY),obj,seq,STR_MOVECARD_CALL);guest_call(ctx,PSO3_Stub_NoOp);
        }g_w32(ctx,obj+MOVECARD_STEP,6);break;
    /* Steps 5 and 6: issue the client request (flag 1 only for step 6), finish at step 7. */
    case 5:case 6:{u32 step=g_u32(ctx,obj+MOVECARD_STEP),active=active3d(ctx,obj);
        guest_call(ctx,PSO3_CardClient_IssueRequest,active,step==6?1:0);g_w32(ctx,obj+MOVECARD_STEP,7);break;}
    }port_frame_leave(ctx,0x20);
}
/* 801F26A0 PSO3_CardReq_MoveCard_Ctor: 22 original instructions. */
void port_CardReq_MoveCard_Ctor(CPUState* ctx){destroy3d(ctx,MOVECARD_VTABLE);}
/** Construct movement selection with unset source/destination slots. */
/* 801F26F8 PSO3_CardReq_MoveCard_Dtor: 28 original instructions. */
void port_CardReq_MoveCard_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Ctor);g_w32(ctx,obj+REQ_VTABLE,MOVECARD_VTABLE);g_w32(ctx,obj+MOVECARD_STEP,0);
    for(unsigned off=MOVECARD_SEAT;off<=MOVECARD_CARD_Y;off+=4)g_w32(ctx,obj+off,0xFFFFFFFF);
    g_w16(ctx,obj+MOVECARD_CARD_ID,0xFFFF);g_w32(ctx,obj+MOVECARD_FIELD_30,0);ctx->gpr[3]=obj;
}
/** Reinitialize the active card, wait for completion and release its client request. */
/* 801F294C PSO3_CardReq_ReInitCard: 74 original instructions. */
void port_CardReq_ReInitCard(CPUState* ctx){
    u32 obj=ctx->gpr[3];switch(g_u32(ctx,obj+REINIT_STEP)){
    /* 0: run the active step; 1: send ReInitCard (wait 60 frames, or 10 if nothing sent); 2: count down, then issue the request. */
    case 0:advance3d(ctx,obj);break;
    case 1:
        if(g_u32(ctx,obj+REINIT_SENT)){
            guest_call(ctx,PSO3_Stub_NoOp);log3d(ctx,STR_REINIT_NOTE);u32 active=active3d(ctx,obj);
            u32 seat=(u32)(s16)guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC,active);
            u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqId_Thunk2,g_u32(ctx,G_PLAYER_TABLE+seat*4));
            guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+REQ_VTABLE)+SETCARD_VT_NOTIFY),obj,seq,STR_REINIT_CALL);guest_call(ctx,PSO3_Stub_NoOp);
            g_w32(ctx,obj+REINIT_TIMER,60);
        }else g_w32(ctx,obj+REINIT_TIMER,10);g_w32(ctx,obj+REINIT_STEP,2);break;
    case 2:
        if(g_u32(ctx,obj+REINIT_TIMER))g_w32(ctx,obj+REINIT_TIMER,g_u32(ctx,obj+REINIT_TIMER)-1);
        if(!g_u32(ctx,obj+REINIT_TIMER)){guest_call(ctx,PSO3_CardClient_IssueRequest,active3d(ctx,obj),0);g_w32(ctx,obj+REINIT_STEP,3);}break;
    }
}
/** Collect playable hand card IDs and costs, including placement validation for field cards. */
/* 801F30B0 PSO3_TCardRuler_CollectPlayableHandCards: 117 original instructions. */
void port_TCardRuler_CollectPlayableHandCards(CPUState* ctx){
    /* r4 = out card ids (u16[]), r5 = out costs (s32[]); r3 = number collected. */
    u32 obj=ctx->gpr[3],ids=ctx->gpr[4],costs=ctx->gpr[5],count=0;
    u32 seat=(u32)(s16)guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC,active3d(ctx,obj));
    u32 mode=guest_call(ctx,PSO3_Object_GetByIndex5c_801EF3B0,active3d(ctx,obj),0xFFFFFFFF);
    u32 rules=guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+REQ_VTABLE)+REQ_VF_GET_CONTROLLER),obj);
    u32 team=guest_call(ctx,PSO3_Battle_GetPlayerTeam_801EF394,active3d(ctx,obj),0xFFFFFFFF);
    /* Hand slots 1..6: skip empty slots and cards that cannot be paid for. */
    for(u32 i=1;i<7;i++){
        u32 rec=guest_call(ctx,PSO3_BattlePlayer_GetCardSlotRec_801EF5EC,active3d(ctx,obj),i,seat);
        if(!rec||g_s16(ctx,rec+CARDSLOT_CARD_ID)==-1)continue;
        u32 card=guest_call(ctx,PSO3_Battle_GetCardRecordForPlayer_801E97F0,(u32)g_s16(ctx,rec+CARDSLOT_CARDREC_ID),0xFFFFFFFF);
        s32 cost=(s32)guest_call(ctx,PSO3_Card_ComputeSetCost,rules,seat,(u32)g_s16(ctx,rec+CARDSLOT_CARD_ID));
        if(!card||cost<0)continue;
        s32 type=(s8)g_u8(ctx,card+CARDDEF_TYPE);u32 allowed=0;
        /* Type 2/3 (creature/item): needs a valid set square; type 5: validated directly. */
        if(type==2||type==3){
            if(!mode&&!guest_call(ctx,PSO3_Card_ValidateSet,rules,(u32)(s8)g_u8(ctx,rec+CARDSLOT_SEAT),(u32)g_s16(ctx,rec+CARDSLOT_CARD_ID),0,0xFFFFFFFF))allowed=1;
            else{u32 active=guest_call(ctx,PSO3_ActionList_FindActive_Thunk,obj);
                allowed=guest_call(ctx,PSO3_Board_MarkValidSetSquares,5,(u32)g_s16(ctx,rec+CARDSLOT_CARD_ID),team,active,0,rules)!=0;}
        }else if(type==5)allowed=guest_call(ctx,PSO3_Card_ValidateSet,rules,seat,(u32)g_s16(ctx,rec+CARDSLOT_CARD_ID),0,0xFFFFFFFF)==0;
        if(allowed){g_w16(ctx,ids+2*count,g_u16(ctx,rec+CARDSLOT_CARD_ID));g_w32(ctx,costs+4*count,(u32)cost);count++;}
    }ctx->gpr[3]=count;
}
/* 801F3408 PSO3_CardReq_SetCard_Create: 18 original instructions. */
void port_CardReq_SetCard_Create(CPUState* ctx){create3d(ctx,0x58,PSO3_CardReq_SetCard_Dtor);}
/** Accept matching set-card replies and update card/seat/placement stages. */
/* 801F3868 PSO3_Ruler_StateDispatchB: 113 original instructions. */
void port_Ruler_StateDispatchB(CPUState* ctx){
    u32 obj=ctx->gpr[3],code=g_u32(ctx,record3d(ctx,obj));
    if(g_u32(ctx,reply3d(ctx,obj))==code)switch(g_u32(ctx,obj+SETCARD_STEP)){
    /* 1: card chosen; 3: placement chosen; 5: card from hand; 8: confirmed. */
    case 1:{
        g_w32(ctx,obj+SETCARD_STEP,2);g_w32(ctx,obj+SETCARD_SLOT,g_u32(ctx,reply3d(ctx,obj)+REC_SLOT));
        g_w32(ctx,obj+SETCARD_SEAT,g_u32(ctx,reply3d(ctx,obj)+REC_SEAT));g_w32(ctx,obj+SETCARD_DEST_X,g_u32(ctx,reply3d(ctx,obj)+REC_X));
        g_w32(ctx,obj+SETCARD_DEST_Y,g_u32(ctx,reply3d(ctx,obj)+REC_Y));s32 slot=(s32)g_u32(ctx,obj+SETCARD_SLOT);
        if(slot==15){g_w16(ctx,obj+SETCARD_CLIENT_ID,g_u16(ctx,reply3d(ctx,obj)+REC_CARD_ID));
            g_w32(ctx,obj+SETCARD_FREE_SLOT,g_u32(ctx,obj+SETCARD_SEAT));g_w32(ctx,obj+SETCARD_STEP,6);}
        else if(slot>=0&&slot!=16){u32 card=guest_call(ctx,PSO3_ActionPool_FindCard,obj,(u32)slot,g_u32(ctx,obj+SETCARD_SEAT));g_w16(ctx,obj+SETCARD_CLIENT_ID,g_u16(ctx,card+ONBOARD_CARD_ID));}
        else g_w16(ctx,obj+SETCARD_CLIENT_ID,0xFFFF);break;}
    case 3:g_w32(ctx,obj+SETCARD_STEP,4);g_w32(ctx,obj+SETCARD_DEST_X,g_u32(ctx,reply3d(ctx,obj)+REC_X));
        g_w32(ctx,obj+SETCARD_DEST_Y,g_u32(ctx,reply3d(ctx,obj)+REC_Y));break;
    case 5:g_w32(ctx,obj+SETCARD_STEP,6);g_w32(ctx,obj+SETCARD_SEAT,g_u32(ctx,reply3d(ctx,obj)+REC_SEAT));
        g_w32(ctx,obj+SETCARD_SLOT,g_u32(ctx,reply3d(ctx,obj)+REC_SLOT));
        g_w32(ctx,obj+SETCARD_FREE_SLOT,g_u32(ctx,obj+SETCARD_SLOT)==15&&(s32)g_u32(ctx,obj+SETCARD_SEAT)>=0?g_u32(ctx,obj+SETCARD_SEAT):0xFFFFFFFF);break;
    case 8:g_w32(ctx,obj+SETCARD_STEP,9);g_w32(ctx,obj+SETCARD_SLOT,g_u32(ctx,reply3d(ctx,obj)+REC_SLOT));g_w32(ctx,obj+SETCARD_SEAT,g_u32(ctx,reply3d(ctx,obj)+REC_SEAT));break;
    }guest_call(ctx,PSO3_TCardRequestBase_ForwardSlot3ToChild,obj);
}
/** Publish the event matching the current set-card stage. */
/* 801F3A2C PSO3_Ruler_SetEventCodeForState: 69 original instructions. */
void port_Ruler_SetEventCodeForState(CPUState* ctx){
    u32 obj=ctx->gpr[3];switch(g_u32(ctx,obj+SETCARD_STEP)){
    case 1:choose_event3d(ctx,obj);break;
    case 3:g_w32(ctx,record3d(ctx,obj),2);break;
    case 5:{g_w32(ctx,record3d(ctx,obj),8);u32 seat=(u32)(s16)guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC,active3d(ctx,obj));
        g_w32(ctx,record3d(ctx,obj)+REC_SEAT,seat);g_w32(ctx,record3d(ctx,obj)+REC_SLOT,15);
        u32 card=g_u16(ctx,obj+SETCARD_CLIENT_ID);g_w16(ctx,record3d(ctx,obj)+REC_CARD_ID,card);break;}
    case 8:g_w32(ctx,record3d(ctx,obj),1);g_w32(ctx,record3d(ctx,obj)+REC_FLAG78,1);break;
    }event3d(ctx,obj);
}
/* 801F3F90 PSO3_CardReq_SetCard_Ctor: 22 original instructions. */
void port_CardReq_SetCard_Ctor(CPUState* ctx){destroy3d(ctx,SETCARD_VTABLE);}
/** Construct a set-card request with empty selection/placement and no secondary object. */
/* 801F3FE8 PSO3_CardReq_SetCard_Dtor: 26 original instructions. */
void port_CardReq_SetCard_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Ctor);g_w32(ctx,obj+REQ_VTABLE,SETCARD_VTABLE);g_w32(ctx,obj+SETCARD_STEP,0);
    g_w32(ctx,obj+SETCARD_SEAT,0xFFFFFFFF);g_w32(ctx,obj+SETCARD_SLOT,0xFFFFFFFF);
    g_w32(ctx,obj+SETCARD_DEST_Y,0xFFFFFFFF);g_w32(ctx,obj+SETCARD_DEST_X,0xFFFFFFFF);g_w32(ctx,obj+SETCARD_PLAYABLE,0);ctx->gpr[3]=obj;
}

/* Figure subclass fields (TCFigureHumor / Moja / RiRi / Shark). */
enum{
    FIG_TARGET_OBJ=0x14,    /* object this figure is attached to (compared with the local player) */
    HUMOR_DISP_VALUE=0x206, /* u16 displayed HP value (from the player controller, or 9000 for the large display) */
    HUMOR_DISP_MODE=0x208,  /* u16 display mode (5 normal, 2 large) */
    HUMOR_DISP_LIMIT=0x20A, /* u16 display limit (40 normal, 9000 large) */
    FIG_MOTION_ID=0x538,    /* current motion id (read from the SDA cache by motion3d); Humor: player slot */
    HUMOR_INIT_FLAGS=0x53C, /* flags passed to InitDisplayHP; high half 2 = large display kind */
    SHARK_ATTACK_MODE=0x540,/* Shark attack variant (selects the sound) */
    RIRI_ATTACK_MODE=0x544, /* RiRi attack variant (selects the sound) */
    RIRI_FLAG_54C=0x54C     /* set to 1/0 together with the SetF_C0 call */
};
/* Stack slots of SpawnDamageNumbersSplit and MovePath_PushPos. */
enum{DMG_STK_AUX=8,DMG_STK_OFFSET=0x14,DMG_STK_EFFECT_VEC=0x20,PATH_STK_POINT=8};
/* InitDisplayHP stack slots. */
enum{STK_FCTIW_RESULT=8,STK_FCTIW_RESULT_LO=0xC};
/* Large-display constants. */
#define HP_LARGE_DISPLAY_KIND 2   /* flags>>16 value that selects the large HP display */
#define HP_LARGE_VALUE 9000       /* HP shown / limit in the large display */
#define HP_NORMAL_LIMIT 40
#define HP_MODE_NORMAL 5
#define HP_MODE_LARGE 2
#define OBJFLAG_LARGE_HP 0x20     /* ORed into the target object's flags */
/* OnActionFlags input bits (shared by Moja, RiRi, Shark). */
enum{
    ACT_FLAG_IDLE=1,
    ACT_FLAG_WALK=2,
    ACT_FLAG_WALK2=4,
    ACT_FLAG_HIT=8,
    ACT_FLAG_ATTACK_A=0x10,
    ACT_FLAG_ATTACK_SOUND=0x20,
    ACT_FLAG_SPECIAL_SOUND=0x40,
    ACT_FLAG_RIRI_100=0x100,
    ACT_FLAG_ATTACK_B=0x400
};
/* Sound ids (SE_Play first argument). */
enum{
    SE_MOJA_ATTACK=0x38F11,SE_MOJA_20=0x38F03,SE_MOJA_40=0x38F25,
    SE_RIRI_ATTACK=0x40038F15,SE_RIRI_20=0x40038F07,SE_RIRI_40_ALT=0x38F2C,SE_RIRI_40=0x40038F2A,
    SE_SHARK_20=0x40038F06,SE_SHARK_40_A=0x38F2C,SE_SHARK_40_B=0x38F21,SE_SHARK_40=0x40038F2A
};
/** Initialize figure HP presentation and the optional large-display owner. */
/* 801FFB48 PSO3_TCFigureHumor_InitDisplayHP: 49 original instructions. */
void port_TCFigureHumor_InitDisplayHP(CPUState* ctx){
    u32 obj=ctx->gpr[3],target=ctx->gpr[4],large=ctx->gpr[6],flags=ctx->gpr[7],sp=port_frame_enter(ctx,0x20);
    /* Default display: limit 40, mode 5, remember the flags. */
    g_w16(ctx,obj+HUMOR_DISP_LIMIT,HP_NORMAL_LIMIT);g_w32(ctx,obj+HUMOR_INIT_FLAGS,flags);g_w16(ctx,obj+HUMOR_DISP_MODE,HP_MODE_NORMAL);
    /* If this figure is attached to the local player's object, show the value the player controller reports. */
    u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,obj+FIG_MOTION_ID));
    if(player&&g_u32(ctx,obj+FIG_TARGET_OBJ)==player){
        guest_call(ctx,PSO3_TObjPlayer_GetControllerOrFlags,player);lf_fctiw(ctx,0,1,1);u64 bits=lf_f64bits(ctx->fpr[0]);
        g_w32(ctx,sp+STK_FCTIW_RESULT,(u32)(bits>>32));g_w32(ctx,sp+STK_FCTIW_RESULT_LO,(u32)bits);g_w16(ctx,obj+HUMOR_DISP_VALUE,(u32)bits);
    }
    if(large&&(!g_u32(ctx,SD3D(SDA_LARGE_HP_OWNER))||g_u32(ctx,SD3D(SDA_LARGE_HP_OWNER))==obj)&&(flags>>16)==HP_LARGE_DISPLAY_KIND){
        /* Claim the large HP display: 9000 value/limit, large mode, flag the target object. */
        g_w32(ctx,SD3D(SDA_LARGE_HP_OWNER),obj);g_w16(ctx,obj+HUMOR_DISP_VALUE,HP_LARGE_VALUE);g_w16(ctx,obj+HUMOR_DISP_LIMIT,HP_LARGE_VALUE);
        g_w16(ctx,obj+HUMOR_DISP_MODE,HP_MODE_LARGE);guest_call(ctx,PSO3_Obj_OrFlags14,target,OBJFLAG_LARGE_HP);
    }port_frame_leave(ctx,0x20);
}
static void se3d(CPUState* c,u32 obj,u32 sound){guest_call(c,PSO3_SE_Play_80130608,sound,obj+FIG_SOUND_POS,0,0);}
static void motion3d(CPUState* c,u32 obj,s32 flagoff,s32 valueoff,u32 value){
    if(!g_u8(c,SD3D(flagoff))){g_w32(c,SD3D(valueoff),value);g_w8(c,SD3D(flagoff),1);}
    g_w32(c,obj+FIG_MOTION_ID,g_u32(c,SD3D(valueoff)));
}
/** Apply Moja animation flags in priority order, initializing cached motion IDs lazily. */
/* 80202378 PSO3_TCFigureMoja_OnActionFlags: 88 original instructions. */
void port_TCFigureMoja_OnActionFlags(CPUState* ctx){
    u32 obj=ctx->gpr[3],flags=ctx->gpr[4];
    /* Basic states first: idle, walk, hit. */
    if(flags&ACT_FLAG_IDLE)g_w16(ctx,obj+FIG_ANIM_STATE,0);if(flags&ACT_FLAG_WALK)g_w16(ctx,obj+FIG_ANIM_STATE,2);if(flags&ACT_FLAG_HIT)g_w16(ctx,obj+FIG_ANIM_STATE,1);
    /* Attack A: sound, state 3, cache motion id 0x1B (SDA flag/value slots). */
    if(flags&ACT_FLAG_ATTACK_A){se3d(ctx,obj,SE_MOJA_ATTACK);g_w16(ctx,obj+FIG_ANIM_STATE,3);motion3d(ctx,obj,-0x466C,-0x4670,0x1B);}
    /* Attack B: reset the scale to 0.0, sound, state 4, cache motion id 0x3E. */
    if(flags&ACT_FLAG_ATTACK_B){set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_0_0_MOJA));store3d(ctx,obj+FIG_SCALE_C0,ctx->fpr[0]);
        se3d(ctx,obj,SE_MOJA_ATTACK);g_w16(ctx,obj+FIG_ANIM_STATE,4);motion3d(ctx,obj,-0x4664,-0x4668,0x3E);}
    if(flags&ACT_FLAG_WALK2)g_w16(ctx,obj+FIG_ANIM_STATE,2);
    if(flags&ACT_FLAG_ATTACK_SOUND){se3d(ctx,obj,SE_MOJA_20);g_w16(ctx,obj+FIG_ANIM_STATE,6);}
    if(flags&ACT_FLAG_SPECIAL_SOUND){se3d(ctx,obj,SE_MOJA_40);g_w16(ctx,obj+FIG_ANIM_STATE,7);}ctx->gpr[3]=0;
}
/** Apply RiRi's action animation, attack variant and positional sound choices. */
/* 802051C4 PSO3_TCFigureRiRi_OnActionFlags: 112 original instructions. */
void port_TCFigureRiRi_OnActionFlags(CPUState* ctx){
    u32 obj=ctx->gpr[3],flags=ctx->gpr[4];
    /* Basic states first. */
    if(flags&ACT_FLAG_RIRI_100)g_w16(ctx,obj+FIG_ANIM_STATE,6);if(flags&ACT_FLAG_IDLE)g_w16(ctx,obj+FIG_ANIM_STATE,2);
    if(flags&ACT_FLAG_WALK)g_w16(ctx,obj+FIG_ANIM_STATE,2);if(flags&ACT_FLAG_HIT)g_w16(ctx,obj+FIG_ANIM_STATE,6);
    /* Attack A: sound, state 0, scale 0.0 via SetF_C0 with the 0x54C flag set, cache motion id 0x23. */
    if(flags&ACT_FLAG_ATTACK_A){se3d(ctx,obj,SE_RIRI_ATTACK);g_w16(ctx,obj+FIG_ANIM_STATE,0);
        set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-POOL_F32_0_0_RIRI));g_w32(ctx,obj+RIRI_FLAG_54C,1);guest_call(ctx,PSO3_TCFigureCreatureBase_SetF_C0,obj);
        motion3d(ctx,obj,-0x45E0,-0x45E4,0x23);}
    /* Attack B: same sound and state, 0x54C flag cleared, cache motion id 0x20. */
    if(flags&ACT_FLAG_ATTACK_B){se3d(ctx,obj,SE_RIRI_ATTACK);set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-POOL_F32_0_0_RIRI));
        g_w16(ctx,obj+FIG_ANIM_STATE,0);g_w32(ctx,obj+RIRI_FLAG_54C,0);guest_call(ctx,PSO3_TCFigureCreatureBase_SetF_C0,obj);motion3d(ctx,obj,-0x45D8,-0x45DC,0x20);}
    if(flags&ACT_FLAG_WALK2)g_w16(ctx,obj+FIG_ANIM_STATE,2);
    if(flags&ACT_FLAG_ATTACK_SOUND){se3d(ctx,obj,SE_RIRI_20);g_w16(ctx,obj+FIG_ANIM_STATE,4);}
    /* Special: the sound depends on the attack variant (2..3 -> one id, otherwise another). */
    if(flags&ACT_FLAG_SPECIAL_SOUND){s32 mode=(s32)g_u32(ctx,obj+RIRI_ATTACK_MODE);se3d(ctx,obj,mode>=2&&mode<4?SE_RIRI_40_ALT:SE_RIRI_40);g_w16(ctx,obj+FIG_ANIM_STATE,5);}
    ctx->gpr[3]=0;
}
/** Apply Shark's prioritized action/motion flags and attack-dependent sound. */
/* 80205D10 PSO3_TCFigureShark_OnActionFlags: 98 original instructions. */
void port_TCFigureShark_OnActionFlags(CPUState* ctx){
    u32 obj=ctx->gpr[3],flags=ctx->gpr[4];
    /* Basic states first: idle, walk, hit. */
    if(flags&ACT_FLAG_IDLE)g_w16(ctx,obj+FIG_ANIM_STATE,0);if(flags&ACT_FLAG_WALK)g_w16(ctx,obj+FIG_ANIM_STATE,2);if(flags&ACT_FLAG_HIT)g_w16(ctx,obj+FIG_ANIM_STATE,1);
    /* Attack A: state 3, cache motion id 0x17. */
    if(flags&ACT_FLAG_ATTACK_A){g_w16(ctx,obj+FIG_ANIM_STATE,3);motion3d(ctx,obj,-0x45C4,-0x45C8,0x17);}
    /* Attack B: state 3, scale 0.0 via SetF_C0, cache motion id 0x19. */
    if(flags&ACT_FLAG_ATTACK_B){set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-POOL_F32_0_0_SHARK));g_w16(ctx,obj+FIG_ANIM_STATE,3);
        guest_call(ctx,PSO3_TCFigureCreatureBase_SetF_C0,obj);motion3d(ctx,obj,-0x45BC,-0x45C0,0x19);}
    if(flags&ACT_FLAG_WALK2)g_w16(ctx,obj+FIG_ANIM_STATE,2);
    if(flags&ACT_FLAG_ATTACK_SOUND){se3d(ctx,obj,SE_SHARK_20);g_w16(ctx,obj+FIG_ANIM_STATE,6);}
    /* Special: the sound depends on the attack variant (5, 3..4, otherwise). */
    if(flags&ACT_FLAG_SPECIAL_SOUND){s32 mode=(s32)g_u32(ctx,obj+SHARK_ATTACK_MODE);se3d(ctx,obj,mode==5?SE_SHARK_40_A:mode>=3&&mode<5?SE_SHARK_40_B:SE_SHARK_40);g_w16(ctx,obj+FIG_ANIM_STATE,8);}
    ctx->gpr[3]=0;
}
/** Query the creature only when its suppression flag is clear. */
/* 80209A2C PSO3_Card_QueryIfNotFlag: 16 original instructions. */
void port_Card_QueryIfNotFlag(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(g_u32(ctx,obj+FIG_FLAGS)&0x40)ctx->gpr[3]=0;
    else guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+FIG_VTABLE)+FIG_VT_QUERY),obj);
}
/** Play a sound/effect at the figure unless its cinematic motion requires a global one. */
/* 80209B80 PSO3_TCFigureCreatureBase_PlaySeAtPos: 41 original instructions. */
void port_TCFigureCreatureBase_PlaySeAtPos(CPUState* ctx){
    u32 obj=ctx->gpr[3],sound=ctx->gpr[4],kind=ctx->gpr[5],cinematic=guest_call(ctx,PSO3_CineFigure_GetMotionFrameCounter_802CF498,obj);
    if((s32)kind<=0)guest_call(ctx,PSO3_SE_Play_80130608,sound,cinematic?0:obj+FIG_SOUND_POS,0,cinematic?0:1);
    else guest_call(ctx,PSO3_Object_CreateWithVec3WithAlloc_802D16B0,sound,kind,cinematic?0:obj+FIG_SOUND_POS);
}
/** Split damage feedback into count chunks, keeping the remainder in the first effect. */
/* 80209C24 PSO3_TCFigureCreatureBase_SpawnDamageNumbersSplit: 93 original instructions. */
void port_TCFigureCreatureBase_SpawnDamageNumbersSplit(CPUState* ctx){
    u32 obj=ctx->gpr[3],id=ctx->gpr[4],count=ctx->gpr[5],value=ctx->gpr[6];
    u32 a=ctx->gpr[7],b=ctx->gpr[8],c=ctx->gpr[9],sp=port_frame_enter(ctx,0x50);
    /* One chunk: spawn the damage effect directly (default offset, optionally looked up from the owner's table). */
    if((s32)count<=1){
        if(obj){
            for(unsigned off=0;off<12;off+=4)g_w32(ctx,sp+DMG_STK_EFFECT_VEC+off,g_u32(ctx,DAMAGE_DEFAULT_OFFSET+off));
            u32 owner=guest_call(ctx,PSO3_TCFigureCreatureBase_GetOwnerCardData_80210960,obj),table=guest_call(ctx,PSO3_Table_GetSlotEntry,owner,4,0x13);
            if((s16)id!=-1&&table&&guest_call(ctx,PSO3_fabsf_ThunkFViaThunk,table,id,sp+DMG_STK_OFFSET,sp+DMG_STK_AUX)){
                set_fpr_single(ctx,1,g_f32(ctx,sp+DMG_STK_OFFSET));set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_0_0_DMG));
                if(!(ctx->fpr[1]<=ctx->fpr[0]))store3d(ctx,sp+DMG_STK_OFFSET,ctx->fpr[0]);
                set_fpr_single(ctx,1,g_f32(ctx,sp+DMG_STK_OFFSET));set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_0_0_DMG2));
                if(!(ctx->fpr[1]>=ctx->fpr[0]))store3d(ctx,sp+DMG_STK_OFFSET,ctx->fpr[0]);
                set_fpr_single(ctx,2,g_f32(ctx,sp+DMG_STK_OFFSET));set_fpr_single(ctx,1,g_f32(ctx,sp+DMG_STK_OFFSET+4));set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-POOL_F32_0_995));
                store3d(ctx,sp+DMG_STK_EFFECT_VEC,ctx->fpr[2]);store3d(ctx,sp+DMG_STK_EFFECT_VEC+4,ctx->fpr[1]);store3d(ctx,sp+DMG_STK_EFFECT_VEC+8,ctx->fpr[0]);
            }
            u32 slot=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,obj,0xFFFFFFFF),data=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,slot);
            guest_call(ctx,PSO3_Effect_SpawnRandomClipPlayerWithAlloc,obj,data,obj+FIG_SOUND_POS,value,a,b,c,sp+DMG_STK_EFFECT_VEC);
        }
    /* Several chunks: first gets value/count plus the remainder, the others value/count each. */
    }else{
        s32 each=(s32)value/(s32)count;u32 first=(u32)each+value-(u32)each*count;
        guest_call(ctx,PSO3_TCFigureCreatureBase_SpawnDamageNumbersSplit,obj,id,1,first,a,b,c);
        for(u32 i=0;i<count-1;i++)guest_call(ctx,PSO3_TCFigureCreatureBase_SpawnDamageNumbersSplit,obj,id,1,(u32)each,a,b,c);
    }port_frame_leave(ctx,0x50);
}
/** Append a path point with two float coordinates; f30/f31 are scalar-only saves here. */
/* 80210458 PSO3_TCFigureCreatureBase_MovePath_PushPos: 25 original instructions. */
void port_TCFigureCreatureBase_MovePath_PushPos(CPUState* ctx){
    u32 obj=ctx->gpr[3],id=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    f64 saved30=ctx->fpr[30],saved31=ctx->fpr[31];ctx->fpr[31]=ctx->fpr[2];ctx->fpr[30]=ctx->fpr[1];
    guest_call(ctx,PSO3_Struct_ClearAndInitFloats2,sp+PATH_STK_POINT);g_w32(ctx,sp+PATH_STK_POINT,id);store3d(ctx,sp+PATH_STK_POINT+8,ctx->fpr[30]);store3d(ctx,sp+PATH_STK_POINT+0xC,ctx->fpr[31]);
    guest_call(ctx,PSO3_TCFigureCreatureBase_MovePath_Push,obj,sp+PATH_STK_POINT);ctx->fpr[31]=saved31;ctx->fpr[30]=saved30;port_frame_leave(ctx,0x30);
}
/* CardFigure fields and attack record fields (ActionPool_GetRecord result). */
enum{
    FIGURE_REC_INDEX=0x420, /* next record index */
    FIGURE_REC_LIST=0x424,  /* record list (Obj_GetSub20ForFrameItem) */
    ATKREC_KIND=0,          /* 5 = attack, 6 = move */
    ATKREC_SLOT=0x58,       /* s16 slot of the target card */
    ATKREC_FLAGS=0x154      /* bit 0 = record is active */
};
/** Advance through attack records, skipping inactive move records and resolving the owner. */
/* 80210810 PSO3_CardFigure_NextAttackRecord: 66 original instructions. */
void port_CardFigure_NextAttackRecord(CPUState* ctx){
    u32 obj=ctx->gpr[3],out=ctx->gpr[4],resume=ctx->gpr[5],rec;
    /* Fresh start: fetch the record list and rewind. */
    if(!resume){g_w32(ctx,obj+FIGURE_REC_LIST,guest_call(ctx,PSO3_Obj_GetSub20ForFrameItem,obj));g_w32(ctx,obj+FIGURE_REC_INDEX,0);}
    if(!g_u32(ctx,obj+FIGURE_REC_LIST)){g_w32(ctx,out,0);ctx->gpr[3]=0;return;}
    /* Skip inactive move records. */
    do{u32 index=g_u32(ctx,obj+FIGURE_REC_INDEX);g_w32(ctx,obj+FIGURE_REC_INDEX,index+1);
        rec=guest_call(ctx,PSO3_ActionPool_GetRecord_802175C8,g_u32(ctx,obj+FIGURE_REC_LIST),index);
    }while(rec&&!(g_u32(ctx,rec+ATKREC_FLAGS)&1)&&g_u32(ctx,rec+ATKREC_KIND)==6);
    /* No usable record (missing, inactive, or neither attack nor move): report none. */
    if(!rec||!(g_u32(ctx,rec+ATKREC_FLAGS)&1)||(g_u32(ctx,rec+ATKREC_KIND)!=5&&g_u32(ctx,rec+ATKREC_KIND)!=6)){
        g_w32(ctx,out,0);ctx->gpr[3]=0;return;}
    u32 owner=guest_call(ctx,PSO3_TCFigureCreatureBase_GetOwnerCardData_80210960,obj);if(!owner){g_w32(ctx,out,0);ctx->gpr[3]=0;return;}
    /* Result: the card owner of the record's slot; return value = record is a move. */
    g_w32(ctx,out,guest_call(ctx,PSO3_BattleCtx_GetSlotOwner140,owner,(u32)g_s16(ctx,rec+ATKREC_SLOT)));ctx->gpr[3]=g_u32(ctx,rec+ATKREC_KIND)==6;
}
/* Big-card frame effect (TCAeFrmBigCard) fields and vtables. */
enum{
    BIGCARD_VTABLE_A=0x88,   /* secondary vtable (restored by the destructor) */
    BIGCARD_SLOT_VALUE=0xD8, /* sub-object holding the card slot value */
    BIGCARD_CLIP_MAIN=0x188, /* main animation clip player */
    BIGCARD_CLIP_AUX=0x18C,  /* auxiliary animation clip player */
    BIGCARD_AUX_ENABLE=0x194,/* non-zero: create the auxiliary clip */
    BIGCARD_VTABLE_B=0x180,  /* tertiary vtable (restored by the destructor) */
    BIGCARD_SIZE=0x19C       /* allocation size */
};
#define BIGCARD_VTABLE_A_ADDR G_VTABLE_BIGCARD
#define BIGCARD_VTABLE_B_ADDR G_VTABLE_BIGCARD2
#define BATTLERES_MAIN 14      /* battle resource id: main clip set */
#define BATTLERES_AUX 13       /* battle resource id: auxiliary clip set */
#define CLIP_SIZE 0x88         /* TAeAnimClipPlayer allocation size */
#define AUX_CLIP_INDEX 0x266   /* clip index of the auxiliary player */
/* 802133C8 PSO3_TCAeFrmBigCard_Create: 20 original instructions. */
void port_TCAeFrmBigCard_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,BIGCARD_SIZE);
    if(obj)obj=guest_call(ctx,PSO3_TCAeFrmBigCard_Ctor,obj,a,b);ctx->gpr[3]=obj;
}
static void delete_clip3d(CPUState* c,u32 obj,u32 off,int clear_always){
    u32 child=g_u32(c,obj+off);if(child)guest_call(c,g_u32(c,g_u32(c,child)+8),child,1);
    if(child||clear_always)g_w32(c,obj+off,0);
}
/** Replace the main and auxiliary animation players from their battle resource entries. */
/* 80213A8C PSO3_Effect_CreateClipPlayerFromBattleRes: 72 original instructions. */
void port_Effect_CreateClipPlayerFromBattleRes(CPUState* ctx){
    u32 obj=ctx->gpr[3],index=ctx->gpr[4],res=guest_call(ctx,PSO3_BattleRes_GetLazy_802255C4,BATTLERES_MAIN,1);
    /* Drop both existing players. */
    delete_clip3d(ctx,obj,BIGCARD_CLIP_MAIN,1);delete_clip3d(ctx,obj,BIGCARD_CLIP_AUX,1);
    /* Main clip: only for a valid index. */
    if(res&&(s32)index>=0){u32 player=guest_call(ctx,PSO3_SysAlloc_8002C654,CLIP_SIZE);
        if(player)player=guest_call(ctx,PSO3_TAeAnimClipPlayer_Ctor2_8024F838,player,res,index,0,1);g_w32(ctx,obj+BIGCARD_CLIP_MAIN,player);}
    /* Auxiliary clip: only when the aux flag is set. */
    res=guest_call(ctx,PSO3_BattleRes_GetLazy_802255C4,BATTLERES_AUX,1);
    if(res&&g_u32(ctx,obj+BIGCARD_AUX_ENABLE)){u32 player=guest_call(ctx,PSO3_SysAlloc_8002C654,CLIP_SIZE);
        if(player)player=guest_call(ctx,PSO3_TAeAnimClipPlayer_Ctor2_8024F838,player,res,AUX_CLIP_INDEX,0x10,1);g_w32(ctx,obj+BIGCARD_CLIP_AUX,player);}
}
/** Restore the card slot state and destroy both animation clips plus base frame resources. */
/* 80213C70 PSO3_TCAeFrmBigCard_Dtor: 65 original instructions. */
void port_TCAeFrmBigCard_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){
        /* Restore this class's vtables, then write the card's slot value back to the frame item table (unless slot 4). */
        g_w32(ctx,obj+BIGCARD_VTABLE_A,BIGCARD_VTABLE_A_ADDR);g_w32(ctx,obj+BIGCARD_VTABLE_B,BIGCARD_VTABLE_B_ADDR);
        u32 rect=guest_call(ctx,PSO3_TCAeFrm_GetRectPtr_802132E4,obj);
        if(g_s16(ctx,rect+4)!=4){u32 value=guest_call(ctx,PSO3_Object_Get0WordC,obj+BIGCARD_SLOT_VALUE);
            rect=guest_call(ctx,PSO3_TCAeFrm_GetRectPtr_802132E4,obj);u32 slot=(u32)g_s16(ctx,rect+4);
            u32 data=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,obj);guest_call(ctx,PSO3_Table_SetSlot5d9c,data,slot,value);}
        /* Destroy both clip players, the slot sub-object and the base frame; free the block if asked. */
        delete_clip3d(ctx,obj,BIGCARD_CLIP_AUX,0);delete_clip3d(ctx,obj,BIGCARD_CLIP_MAIN,0);
        guest_call(ctx,PSO3_SysFree_Thunk15,obj+BIGCARD_SLOT_VALUE,0);guest_call(ctx,PSO3_TCAeFrm_Dtor,obj,0);
        if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);
    }ctx->gpr[3]=obj;
}
