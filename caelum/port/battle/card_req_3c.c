/* Battle3c: card action/defense/discard requests and battle action lifetimes.
 * A few original symbol names reverse constructor/destructor roles; behavior follows the code.
 */
#include "port.h"
#include "leafops.h"
#define SD3C(x) (0x80581F20u+(u32)(s32)(x))
static void set_fpr_single(CPUState* c,unsigned r,f64 x){c->fpr[r]=(f64)(f32)x;c->ps1[r]=c->fpr[r];}
static void store_fpr_f32(CPUState* c,u32 a,unsigned r){g_w32(c,a,lf_f32bits((f32)c->fpr[r]));}
static u32 record3c(CPUState* c,u32 obj){return guest_call(c,PSO3_ActionList_GetActiveRecord_801E5F24,obj);}
static u32 reply3c(CPUState* c,u32 obj){return guest_call(c,PSO3_ActionList_GetActiveField194_801E5E20,obj);}

/* Field offsets of the request objects (REQ_ common to all requests, then per request class), offsets
 * inside the battle action record (ACT_: the record that record3c/reply3c return), and stack slots. */
enum {
    REQ_VTABLE = 0x08,          /* -> vtable of the request object */
    REQ_STATE = 0x14,            /* request stage: 1 = waiting for the first reply, 3 = second reply */
    REQ_TIMER = 0x18,           /* frame counter used by Req8046d760 */
    THROW_WAIT_FRAMES = 0x1C,
    REQUEST_KIND = 0x28,
    REQUEST_CARD = 0x30,
    IDENT_ITEM_SLOT = 0x3A0,    /* identity record: s8 item-drop slot, valid 0..9 */
    VT_SLOT9 = 0x24,            /* vtable slot 9 (byte offset) */
    VT_GET_PAD = 0x44,          /* vtable: returns the pad index of the request */
    VT_GAME_END_DONE = 0x74,    /* vtable: called once the in-game end wait is over */
    VT_SLOT2 = 0x08,            /* vtable slot 2 of a ruler node: deleting destructor */
    CMD_CAMERA = 0x04,          /* sub-command: camera angle pair checked by Camera_IsEitherAngleActive */
    ACT_SEAT = 0x04,            /* action record: seat index */
    ACT_SLOT = 0x08,            /* action record: card slot (0x10 = none) */
    ACT_CARD = 0x10,            /* action record: card id */
    ACT_FLAG78 = 0x78,
    ACT_PARAM7C = 0x7C,
    NO_SLOT = 16,               /* slot value meaning "no card" */
    POOLCARD_ID = 0x08,         /* u16 card id inside an action-pool card */
    EXEC_SIZE = 0x3A8,          /* allocation size of the exec-action request */
    EXEC_ACTION_CTX = 0x1D4,    /* embedded pending-action context */
    REQUEST_ACTION_CTX = 0x34,     /* embedded card state, cleared and reset on construction */
    EXEC_CARD_STATE_SIZE = 0x100,
    CARD_TABLE_STRIDE = 0x50,   /* G_BATTLE_CARD_TABLE: bytes per pad entry */
    CARD_TABLE_PAD = 0x20,      /* pad state inside a table entry */
    DEF_SIZE = 0x2C,
    DEF_CARD_ID = 0x24,         /* u16 chosen card id (0xFFFF = none) */
    DEF_TARGET_CARD = 0x26,     /* u16 id of the card the defense targets */
    DEF_EVENT_1C2 = 0x1C2,
    REQ8046D760_SIZE = 0x1C,
    REQ8046D760_PARAM = 0x14,   /* value stored into the record when the battle sub state is set */
    THROW_SIZE = 0x20,
    THROW_CARD_HANDLE = 0x18,       /* u16 card id to discard (0xFFFF = none) */
    END_NEED_RESET = 0x14,
    END_TICKS = 0x18,           /* frame counter of the current game-end phase */
    END_PHASE = 0x1C,           /* 0 = in-game end, 1 = draft reward, 2 = send end packet */
    GAME_END_WAIT_FRAMES = 15,
    DRAFT_WAIT_FRAMES = 90,
    RULER_SIZE = 0xA20,
    RULER_STATE = 0x1C,
    RULER_SLOT = 0x20,          /* copied from the action record's slot */
    RULER_SEAT = 0x24,          /* copied from the action record's seat */
    RULER_UI_CHILD = 0xA18,     /* UI object, marked for delete on destruction */
    RULER_NODE = 0xA1C,         /* owner node allocated in the constructor */
    RULER_NODE_VT = 0x18,       /* node field -> its vtable */
    OWNER_EMBEDDED = 0x14,      /* owner embedded in the caller object */
    STK_SCALE = 0x10, STK_SCALE_Y = 0x14, STK_POS = 0x08, STK_POS_Y = 0x0C,   /* sprite matrix vectors */
    STK_PACKET = 0x08, STK_PACKET_BYTE = 0x10                                    /* game-end packet */
};
#define RULER_STATE_NEW 0xFFFFFFFEu    /* s32 -2: freshly constructed */
#define ANGLE_45_DEG 0x2000            /* 16-bit angle units: 0x10000 = 360 degrees */
#define SD3C_SCROLL_PHASE (-0x4938)    /* scroll phase counter */
#define SD3C_TEXLIST (-0x4FD0)         /* texture list of the overlay */
#define CP_F32_1_0 (GUEST_R2-0x4928)   /* f32 1.0 */
#define CP_F32_545_0 (GUEST_R2-0x4930) /* f32 545.0 */
#define CP_F32_390_0 (GUEST_R2-0x492C) /* f32 390.0 */
#define CP_F32_0_5 (GUEST_R2-0x493C)   /* f32 0.5 */
#define CP_F32_320_0 (GUEST_R2-0x47AC) /* f32 320.0 */
#define CP_F32_M100_0 (GUEST_R2-0x47A8) /* f32 -100.0 */
#define CP_F32_0_0 (GUEST_R2-0x47F0)   /* f32 0.0 */
#define EXEC_VTABLE G_EXEC_VTABLE
#define DEF_VTABLE G_DEF_VTABLE
#define REQ8046D760_VTABLE G_REQ8046D760_VTABLE
#define THROW_VTABLE G_THROW_VTABLE
#define RULER_ALT_VTABLE G_RULER_ALT_VTABLE
#define RULER_VTABLE G_RULER_VTABLE
#define STR_IN_GAME_END G_STR_IN_GAME_END    /* "----InGameEnd----" */
#define STR_SEND_GAME_END G_STR_SEND_GAME_END  /* "----SendGameEnd----" */
#define STR_NO_REQ_RESET G_STR_NO_REQ_RESET    /* "----NoReqReset----" */

/** Render four rotating/scaled overlays using the synchronized scroll phase. */
/* 801D9960 PSO3_Ui_DrawRotScaledSprite: 65 original instructions. */
void port_Ui_DrawRotScaledSprite(CPUState* ctx){
    s32 phase=(s32)((0u-g_u32(ctx,SD3C(SD3C_SCROLL_PHASE)))<<16)/30;
    u32 sp=port_frame_enter(ctx,0x20);
    guest_call(ctx,PSO3_Nj_SetAlphaBlendDefault_8009F5B8);guest_call(ctx,PSO3_Fog_Disable_800FB938);guest_call(ctx,PSO3_Gx_ResetFullScreenView_8001E7A8);
    guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,SD3C(SD3C_TEXLIST)));
    guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,2,0xFFFFFFFF);
    set_fpr_single(ctx,0,g_f32(ctx,CP_F32_1_0));set_fpr_single(ctx,2,g_f32(ctx,CP_F32_545_0));
    set_fpr_single(ctx,1,g_f32(ctx,CP_F32_390_0));store_fpr_f32(ctx,sp+STK_SCALE,2);store_fpr_f32(ctx,sp+STK_SCALE_Y,1);
    store_fpr_f32(ctx,sp+STK_POS,0);store_fpr_f32(ctx,sp+STK_POS_Y,0);guest_call(ctx,PSO3_Tex_SetRotScaleMatrix,sp+STK_SCALE,sp+STK_POS,0,(u32)phase);
    const s32 angles[]={0,ANGLE_45_DEG,-ANGLE_45_DEG};
    for(unsigned i=0;i<3;i++){
        set_fpr_single(ctx,1,g_f32(ctx,CP_F32_1_0));set_fpr_single(ctx,0,g_f32(ctx,CP_F32_0_5));
        store_fpr_f32(ctx,sp+STK_POS,1);store_fpr_f32(ctx,sp+STK_POS_Y,0);
        guest_call(ctx,PSO3_Tex_SetRotScaleMatrix,sp+STK_SCALE,sp+STK_POS,(u32)angles[i],(u32)phase);
    }
    guest_call(ctx,PSO3_Nj_End2D_8038D650);guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);port_frame_leave(ctx,0x20);
}
static void camera3c(CPUState* ctx){
    u32 cmd=ctx->gpr[3];if(!guest_call(ctx,PSO3_SubCmd_ValidateFieldObjTarget,cmd)){ctx->gpr[3]=0;return;}
    ctx->gpr[3]=guest_call(ctx,PSO3_Camera_IsEitherAngleActive,cmd+CMD_CAMERA)==0;
}
/* 801DA77C PSO3_SubCmd_ValidateFieldObjTargetCameraA: 19 original instructions. */
void port_SubCmd_ValidateFieldObjTargetCameraA(CPUState* ctx){camera3c(ctx);}
/* 801DA7C8 PSO3_SubCmd_ValidateFieldObjTargetCameraB: 19 original instructions. */
void port_SubCmd_ValidateFieldObjTargetCameraB(CPUState* ctx){camera3c(ctx);}
static void create3c(CPUState* ctx,u32 size,u32 ctor){
    u32 owner=ctx->gpr[3],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,size);
    if(obj)obj=guest_call(ctx,ctor,obj,owner);ctx->gpr[3]=obj;
}
static void destroy3c(CPUState* ctx,u32 vtable){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+REQ_VTABLE,vtable);
        guest_call(ctx,PSO3_TCardRequestBase2_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}
    ctx->gpr[3]=obj;
}
/* 801E3510 PSO3_CardReq_ExecAction_Create: 18 original instructions. */
void port_CardReq_ExecAction_Create(CPUState* ctx){create3c(ctx,EXEC_SIZE,PSO3_CardReq_ExecAction_Dtor);}
/* 801E4F90 PSO3_CardReq_ExecAction_Ctor: 22 original instructions. */
void port_CardReq_ExecAction_Ctor(CPUState* ctx){destroy3c(ctx,EXEC_VTABLE);}
/* CardReq_ExecAction fields (named in readability round 3). */
enum {
    EXEC_CARD_SLOT = 0x1C,   /* s32 card slot of the action (-1 none) */
    EXEC_SEAT = 0x18,   /* s32 seat / team index of the action (-1 none) */
};

/** Initialize the execution request, card state and pending action context. */
/* 801E4FE8 PSO3_CardReq_ExecAction_Dtor: 45 original instructions. */
void port_CardReq_ExecAction_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Ctor);g_w32(ctx,obj+REQ_VTABLE,EXEC_VTABLE);
    guest_call(ctx,PSO3_ActionCtx_PrepareExec_801E50A4,obj+EXEC_ACTION_CTX);g_w32(ctx,obj+REQUEST_KIND,0);g_w32(ctx,obj+REQ_STATE,0);
    g_w32(ctx,obj+EXEC_CARD_SLOT,0xFFFFFFFF);g_w32(ctx,obj+0x20,0xFFFFFFFF);
    g_w32(ctx,obj+0x24,0xFFFFFFFF);g_w32(ctx,obj+EXEC_SEAT,0xFFFFFFFF);g_w32(ctx,obj+REQUEST_KIND,0);
    g_w16(ctx,obj+REQUEST_CARD,0xFFFF);g_w16(ctx,obj+REQUEST_CARD+2,0xFFFF);g_w16(ctx,obj+0x134,0xFFFF);
    g_w32(ctx,obj+0x138,0);g_w32(ctx,obj+0x184,0);guest_call(ctx,SDK_memset,obj+REQUEST_ACTION_CTX,0,EXEC_CARD_STATE_SIZE);
    guest_call(ctx,PSO3_CardState_Reset_8024E9E8,obj+REQUEST_ACTION_CTX);g_w32(ctx,obj+0x3A4,0);g_w32(ctx,obj+0x280,0);ctx->gpr[3]=obj;
}
/** Check the action's pad while respecting HUD readiness and restricted input masks. */
/* 801E5A20 PSO3_CardReq_ExecAction_IsPressed: 70 original instructions. */
void port_CardReq_ExecAction_IsPressed(CPUState* ctx){
    u32 obj=ctx->gpr[3],mask=ctx->gpr[4],active=guest_call(ctx,PSO3_ActionList_FindActive,obj);
    if(active){u32 hud=guest_call(ctx,PSO3_Obj_Get61A0_80158288,active);if(hud&&guest_call(ctx,PSO3_BattleHud_IsSetPhaseReady,hud,0)){
        ctx->gpr[3]=0;return;}}
    if(guest_call(ctx,PSO3_CardReq_ExecAction_IsInputBlocked,obj,0)&&
       (mask==2||mask==4||mask==0x10||mask==0x20||mask==0x40||mask==0x80||mask==0x400)){
        ctx->gpr[3]=0;return;}
    u32 pad=guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+REQ_VTABLE)+VT_GET_PAD),obj);
    if(guest_call(ctx,PSO3_Pad_IsPressed,G_BATTLE_CARD_TABLE+pad*CARD_TABLE_STRIDE+CARD_TABLE_PAD,mask)){
        guest_call(ctx,PSO3_CardReq_ExecAction_PokeActiveAction,obj);ctx->gpr[3]=1;
    }else ctx->gpr[3]=0;
}
/** Forward a request's two arguments to the active child's ninth virtual slot. */
/* 801E5E88 PSO3_CardReq_ExecAction_ForwardToActiveSlot9: 20 original instructions. */
void port_CardReq_ExecAction_ForwardToActiveSlot9(CPUState* ctx){
    u32 a=ctx->gpr[4],b=ctx->gpr[5],active=guest_call(ctx,PSO3_ActionList_FindActive);
    if(active)guest_call(ctx,g_u32(ctx,g_u32(ctx,active+REQ_VTABLE)+VT_SLOT9),active,a,b);
}
/* 801E687C PSO3_CardReq_Defense_Create: 18 original instructions. */
void port_CardReq_Defense_Create(CPUState* ctx){create3c(ctx,DEF_SIZE,PSO3_CardReq_Defense_Dtor);}
/** Consume a matching defense reply and advance the selected-card request stage. */
/* 801E68C4 PSO3_CardReq_Defense_OnReplyAdvanceStep: 67 original instructions. */
void port_CardReq_Defense_OnReplyAdvanceStep(CPUState* ctx){
    u32 obj=ctx->gpr[3],code=g_u32(ctx,record3c(ctx,obj));
    if(g_u32(ctx,reply3c(ctx,obj))==code){
        u32 step=g_u32(ctx,obj+REQ_STATE);
        if(step==3){
            g_w32(ctx,obj+REQ_STATE,4);s32 slot=(s32)g_u32(ctx,reply3c(ctx,obj)+ACT_SLOT);
            u32 seat=g_u32(ctx,reply3c(ctx,obj)+ACT_SEAT);
            if(slot>=0&&slot!=16){u32 card=guest_call(ctx,PSO3_ActionPool_FindCard,obj,(u32)slot,seat);g_w16(ctx,obj+DEF_TARGET_CARD,g_u16(ctx,card+POOLCARD_ID));}
            else g_w16(ctx,obj+DEF_TARGET_CARD,0xFFFF);
            g_w16(ctx,obj+DEF_CARD_ID,g_u16(ctx,reply3c(ctx,obj)+ACT_CARD));
        }else if(step==1){
            g_w32(ctx,obj+REQ_STATE,2);s32 card=g_s16(ctx,reply3c(ctx,obj)+ACT_CARD);
            if(card!=-1)g_w16(ctx,obj+DEF_CARD_ID,g_u16(ctx,reply3c(ctx,obj)+ACT_CARD));else g_w16(ctx,obj+DEF_CARD_ID,0xFFFF);
        }
    }
    guest_call(ctx,PSO3_TCardRequestBase_ForwardSlot3ToChild,obj);
}
/** Publish the defense selection event or the subsequent card action event. */
/* 801E69D0 PSO3_CardReq_Defense_SetEventCode: 46 original instructions. */
void port_CardReq_Defense_SetEventCode(CPUState* ctx){
    u32 obj=ctx->gpr[3],step=g_u32(ctx,obj+REQ_STATE);
    if(step==3){g_w16(ctx,obj+DEF_TARGET_CARD,0xFFFF);g_w32(ctx,record3c(ctx,obj),1);g_w32(ctx,record3c(ctx,obj)+ACT_FLAG78,1);}
    else if(step==1){
        g_w32(ctx,record3c(ctx,obj)+ACT_PARAM7C,DEF_EVENT_1C2);g_w32(ctx,record3c(ctx,obj),7);g_w32(ctx,record3c(ctx,obj)+ACT_FLAG78,0);
        u32 card=g_u16(ctx,obj+DEF_CARD_ID);g_w16(ctx,record3c(ctx,obj)+ACT_CARD,card);
    }
    guest_call(ctx,PSO3_CardReq_Req8046dc68_SetEventCode,obj);
}
/* 801E70EC PSO3_CardReq_Defense_Ctor: 22 original instructions. */
void port_CardReq_Defense_Ctor(CPUState* ctx){destroy3c(ctx,DEF_VTABLE);}
/* CardReq_Defense fields (named in readability round 3). */
enum {
    DEFREQ_DELAY = 0x18,   /* s32 wait before the next step */
    DEFREQ_DEFENDER_ID = 0x28,   /* s16 card id of the defender, -1 none */
};

/** Construct the defense request with empty card references. */
/* 801E7144 PSO3_CardReq_Defense_Dtor: 25 original instructions. */
void port_CardReq_Defense_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Ctor);g_w32(ctx,obj+REQ_VTABLE,DEF_VTABLE);
    g_w32(ctx,obj+REQ_STATE,0);g_w32(ctx,obj+DEFREQ_DELAY,0);g_w16(ctx,obj+DEFREQ_DEFENDER_ID,0xFFFF);
    g_w16(ctx,obj+DEF_CARD_ID,0xFFFF);g_w16(ctx,obj+DEF_TARGET_CARD,0xFFFF);g_w32(ctx,obj+0x1C,0);ctx->gpr[3]=obj;
}
/* 801E7538 PSO3_CardReq_Req8046d760_Create: 20 original instructions. */
void port_CardReq_Req8046d760_Create(CPUState* ctx){create3c(ctx,REQ8046D760_SIZE,PSO3_CardReq_Req8046d760_Dtor);}
/** Process the generic request's reply then forward completion to its child. */
/* 801E7588 PSO3_CardReq_Req8046d760_OnReplyAdvanceStep: 15 original instructions. */
void port_CardReq_Req8046d760_OnReplyAdvanceStep(CPUState* ctx){
    u32 obj=ctx->gpr[3];record3c(ctx,obj);reply3c(ctx,obj);guest_call(ctx,PSO3_TCardRequestBase_ForwardSlot3ToChild,obj);
}
/** Select the generic action event according to the active battle player state. */
/* 801E75C4 PSO3_CardReq_Req8046d760_SetEventCode: 38 original instructions. */
void port_CardReq_Req8046d760_SetEventCode(CPUState* ctx){
    u32 obj=ctx->gpr[3];g_w32(ctx,record3c(ctx,obj),4);
    u32 active=guest_call(ctx,PSO3_ActionList_FindActive,obj);u32 use=guest_call(ctx,PSO3_Object_Get78Bit0,active);
    if(!use){active=guest_call(ctx,PSO3_ActionList_FindActive,obj);use=guest_call(ctx,PSO3_Battle_GetPlayerSub8CIfCardBattle_Thunk,active);}
    g_w32(ctx,record3c(ctx,obj)+ACT_PARAM7C,use?REQ8046D760_PARAM:0);g_w32(ctx,record3c(ctx,obj),4);guest_call(ctx,PSO3_CardReq_Req8046dc68_SetEventCode,obj);
}
/* 801E77C0 PSO3_CardReq_Req8046d760_Ctor: 22 original instructions. */
void port_CardReq_Req8046d760_Ctor(CPUState* ctx){destroy3c(ctx,REQ8046D760_VTABLE);}
/* 801E7818 PSO3_CardReq_Req8046d760_Dtor: 20 original instructions. */
void port_CardReq_Req8046d760_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Ctor);g_w32(ctx,obj+REQ_VTABLE,REQ8046D760_VTABLE);
    g_w32(ctx,obj+REQ_STATE,0);g_w32(ctx,obj+REQ_TIMER,0);ctx->gpr[3]=obj;
}
/* 801E78D4 PSO3_CardReq_ThrowCard_Create: 18 original instructions. */
void port_CardReq_ThrowCard_Create(CPUState* ctx){create3c(ctx,THROW_SIZE,PSO3_CardReq_ThrowCard_Dtor);}
/** Consume the discard reply's seat/card selection, allowing an absent card. */
/* 801E791C PSO3_CardReq_ThrowCard_OnReplyAdvanceStep: 45 original instructions. */
void port_CardReq_ThrowCard_OnReplyAdvanceStep(CPUState* ctx){
    u32 obj=ctx->gpr[3],code=g_u32(ctx,record3c(ctx,obj));
    if(g_u32(ctx,reply3c(ctx,obj))==code&&g_u32(ctx,obj+REQ_STATE)==1){
        g_w32(ctx,obj+REQ_STATE,2);u32 seat=g_u32(ctx,reply3c(ctx,obj)+ACT_SEAT);
        s32 slot=(s32)g_u32(ctx,reply3c(ctx,obj)+ACT_SLOT);u32 card=0;
        if(slot>=0&&slot!=16)card=guest_call(ctx,PSO3_ActionPool_FindCard,obj,(u32)slot,seat);
        g_w16(ctx,obj+THROW_CARD_HANDLE,card?g_u16(ctx,card+POOLCARD_ID):0xFFFF);
    }
    guest_call(ctx,PSO3_TCardRequestBase_ForwardSlot3ToChild,obj);
}
/** Publish the discard event with its seat and no-card sentinel. */
/* 801E79D0 PSO3_CardReq_ThrowCard_SetEventCode: 44 original instructions. */
void port_CardReq_ThrowCard_SetEventCode(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(g_u32(ctx,obj+REQ_STATE)==1){
        u32 active=guest_call(ctx,PSO3_ActionList_FindActive,obj),count=guest_call(ctx,PSO3_Object_Get3cE_801E509C,active);
        g_w32(ctx,record3c(ctx,obj),(s32)count>1?9:1);g_w32(ctx,record3c(ctx,obj)+ACT_FLAG78,1);
        g_w32(ctx,record3c(ctx,obj)+ACT_SLOT,NO_SLOT);active=guest_call(ctx,PSO3_ActionList_FindActive,obj);
        u32 seat=(u32)(s16)guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC,active);g_w32(ctx,record3c(ctx,obj)+ACT_SEAT,seat);
    }
    guest_call(ctx,PSO3_CardReq_Req8046dc68_SetEventCode,obj);
}
/* 801E7C4C PSO3_CardReq_ThrowCard_Ctor: 22 original instructions. */
void port_CardReq_ThrowCard_Ctor(CPUState* ctx){destroy3c(ctx,THROW_VTABLE);}
/* 801E7CA4 PSO3_CardReq_ThrowCard_Dtor: 20 original instructions. */
void port_CardReq_ThrowCard_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Ctor);g_w32(ctx,obj+REQ_VTABLE,THROW_VTABLE);
    g_w32(ctx,obj+REQ_STATE,0);g_w32(ctx,obj+THROW_WAIT_FRAMES,0);ctx->gpr[3]=obj;
}
/** Advance battle-end waits, draft rewards and the final completion packet. */
/* 801E7DEC PSO3_CardReq_GameEnd: 86 original instructions. */
void port_CardReq_GameEnd(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    g_w32(ctx,obj+END_TICKS,g_u32(ctx,obj+END_TICKS)+1);
    switch(g_u32(ctx,obj+END_PHASE)){
    case 0: /* in-game end: log, wait 15 frames, then tell the active child to finish */
        ctx->cr&=~0x02000000u;guest_call(ctx,SDK_OSReport,STR_IN_GAME_END);
        if((s32)g_u32(ctx,obj+END_TICKS)>GAME_END_WAIT_FRAMES){
            u32 active=guest_call(ctx,PSO3_ActionList_FindActive,obj);guest_call(ctx,g_u32(ctx,g_u32(ctx,active+REQ_VTABLE)+VT_GAME_END_DONE),active);
            g_w32(ctx,obj+END_TICKS,0);
        }break;
    case 1: /* draft reward: after 90 frames add drafted cards and switch card mode */
        if((s32)g_u32(ctx,obj+END_TICKS)<DRAFT_WAIT_FRAMES)break;
        g_w32(ctx,obj+END_PHASE,2);if(guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C))break;
        guest_call(ctx,PSO3_DeckCard_AddFromDraft);if(guest_call(ctx,PSO3_Scenario_GetCurrentIfBattleMode2Alt2)){
            u32 identity=guest_call(ctx,PSO3_GetCurrentIdentity_8011B56C,0);
            if(identity)guest_call(ctx,PSO3_Global_Set4108Clamped10,(u32)(s8)g_u8(ctx,identity+IDENT_ITEM_SLOT));
        }
        guest_call(ctx,PSO3_CardMode_Change,0x16);break;
    case 2: /* send the end packet once, log, clear the reset flag */
        if(guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)&&guest_call(ctx,PSO3_Battle_IsLocalIdxEq5BAC)){
            guest_call(ctx,PSO3_GetGlobalByte6CC8_ThunkJ,sp+STK_PACKET);g_w8(ctx,sp+STK_PACKET_BYTE,0);guest_call(ctx,PSO3_Net_SendPacketTraced_Thunk6,sp+STK_PACKET);
            ctx->cr&=~0x02000000u;guest_call(ctx,SDK_OSReport,STR_SEND_GAME_END);
        }
        if(g_u32(ctx,obj+END_NEED_RESET)==0){ctx->cr&=~0x02000000u;guest_call(ctx,SDK_OSReport,STR_NO_REQ_RESET);}
        g_w32(ctx,obj+END_NEED_RESET,0);break;
    }
    port_frame_leave(ctx,0x20);
}
/* 801E80CC PSO3_TCardRulerAction_Create2: 18 original instructions. */
void port_TCardRulerAction_Create2(CPUState* ctx){create3c(ctx,RULER_SIZE,PSO3_TCardRulerAction_CreateThunk);}
/** Initialize the alternate ruler-action class on top of the common implementation. */
/* 801E816C PSO3_TCardRulerAction_CreateThunk: 15 original instructions. */
void port_TCardRulerAction_CreateThunk(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCardRulerAction_Ctor);g_w32(ctx,obj+REQ_VTABLE,RULER_ALT_VTABLE);ctx->gpr[3]=obj;
}
/* 801E8708 PSO3_TCardRulerAction_Create: 18 original instructions. */
void port_TCardRulerAction_Create(CPUState* ctx){create3c(ctx,RULER_SIZE,PSO3_TCardRulerAction_Ctor);}
/** Tear down ruler-action UI children, the base request and optional allocation. */
/* 801E9580 PSO3_TCardRulerAction_Dtor: 41 original instructions. */
void port_TCardRulerAction_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){
        g_w32(ctx,obj+REQ_VTABLE,RULER_VTABLE);u32 child=g_u32(ctx,obj+RULER_UI_CHILD);
        if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,obj+RULER_UI_CHILD,0);}
        child=g_u32(ctx,obj+RULER_NODE);if(child){guest_call(ctx,g_u32(ctx,g_u32(ctx,child+RULER_NODE_VT)+VT_SLOT2),child,1);g_w32(ctx,obj+RULER_NODE,0);}
        guest_call(ctx,PSO3_TCardRequestBase_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);
    }ctx->gpr[3]=obj;
}
/** Construct the action ruler, owner node and its two groups of four vectors. */
/* 801E9624 PSO3_TCardRulerAction_Ctor: 64 original instructions. */
void port_TCardRulerAction_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Create);g_w32(ctx,obj+REQ_VTABLE,RULER_VTABLE);g_w32(ctx,obj+RULER_UI_CHILD,0);
    u32 node=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x1C);if(node)node=guest_call(ctx,PSO3_TObject_Ctor_80134A60,node,0);
    g_w32(ctx,obj+RULER_NODE,node);g_w32(ctx,obj+RULER_STATE,RULER_STATE_NEW);
    g_w32(ctx,obj+RULER_SLOT,g_u32(ctx,record3c(ctx,obj)+ACT_SLOT));g_w32(ctx,obj+RULER_SEAT,g_u32(ctx,record3c(ctx,obj)+ACT_SEAT));
    set_fpr_single(ctx,2,g_f32(ctx,CP_F32_320_0));set_fpr_single(ctx,1,g_f32(ctx,CP_F32_M100_0));set_fpr_single(ctx,0,g_f32(ctx,CP_F32_0_0));
    for(int base=0x4C;base>=0x28;base-=12)store_fpr_f32(ctx,obj+(u32)base,2);
    for(int base=0x50;base>=0x2C;base-=12)store_fpr_f32(ctx,obj+(u32)base,1);
    for(int base=0x54;base>=0x30;base-=12)store_fpr_f32(ctx,obj+(u32)base,0);
    for(int base=0x7C;base>=0x58;base-=12)store_fpr_f32(ctx,obj+(u32)base,2);
    for(int base=0x80;base>=0x5C;base-=12)store_fpr_f32(ctx,obj+(u32)base,1);
    for(int base=0x84;base>=0x60;base-=12)store_fpr_f32(ctx,obj+(u32)base,0);ctx->gpr[3]=obj;
}
/** Allocate a ruler-stat snapshot using the explicit owner or the caller's embedded one. */
/* 801E9C54 PSO3_TCardRulerStat_CreateAndSnapshot: 29 original instructions. */
void port_TCardRulerStat_CreateAndSnapshot(CPUState* ctx){
    u32 owner=ctx->gpr[4];if(!owner){owner=ctx->gpr[3];if(owner)owner+=OWNER_EMBEDDED;}
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xF0);if(obj)obj=guest_call(ctx,PSO3_TCardRulerStat_Ctor,obj,owner);
    if(obj)guest_call(ctx,PSO3_AI_Sim_SnapshotBattleState,obj);ctx->gpr[3]=obj;
}

