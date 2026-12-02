/* Battle3e: battle frame lifetimes, sequence packets and camera transitions. */
#include "port.h"
#include "leafops.h"
#define SD3E(x) (0x80581F20u+(u32)(s32)(x))
/* Battle packet / network-record slots (SD3E = r13-based small-data block). */
#define BATTLE_PENDING_FLAG        SD3E(-0x4424)  /* u32: 1 while a pending action is stored */
#define BATTLE_PENDING_PLAYER      SD3E(-0x4420)  /* s32: source player of the pending action, -1 = none */
#define BATTLE_EFFECT_QUEUE_COUNT  SD3E(-0x443C)  /* s32: entries used in the card-effect queue */
#define BATTLE_PHASE_STATE_B       SD3E(-0x4410)  /* u32: cleared on phase change away from 1, 4 or 5 */
enum {
    /* Packet layout (after the byte-swap helper ran). */
    PKT_PLAYER = 8,          /* s8 / s16: player index the packet is for */
    /* Battle packet being built on the stack (sp + 8 is the packet header). */
    STK_PKT = 8,
    STK_PKT_SEQ = 0x10,      /* u32: sequence id from PSO3_Battle_AllocSeqId4430 */
    STK_PKT_CODE = 0x18,     /* u8/u16: command code or client id */
    STK_PKT_CODE2 = 0x19,    /* u8: second command byte */
    STK_PKT_PHASE = 0x1A,    /* u16: phase number */
    STK_PKT_DICE = 0x1C,     /* u16: dice value, or copy of the action context */
    CLIENT_ID = 0x1C,        /* u16: client id of the sending frame object */
    /* Battle player object. */
    BPLAYER_ACTION_COUNT = 0x34,    /* s32: used entries of the action-history array */
    BPLAYER_CARD_SLOTS = 0x254,     /* 9 card-slot records of 0x100 bytes */
    BPLAYER_ACTION_HISTORY = 0xEF8, /* up to 32 action contexts of 0x64 bytes */
    /* Camera director. */
    CAMDIR_MODE = 0x20,
    CAMDIR_SHOT = 0x24,
    /* Action record (as in battle/action.c). */
    AREC_CARD = 0x58,        /* s16: the card the record refers to */
    AREC_COND = 0x150,       /* s8: condition code */
    AREC_FLAGS = 0x154,      /* u32 */
    /* Session tables (offsets from SESSION_TABLES_BASE). */
    SESSTAB_PLAYER_PTRS = 0x38,  /* 4 pointers to player objects */
    SESSTAB_BYTE_348 = 0x348,    /* 0x18-byte phase record copied from the packet */
    SESSTAB_PHASE_NO = 0x34A,    /* s8: previous phase number */
    SESSTAB_RECORD_658 = 0x658,  /* record reset to -1 on leaving phase 1 */
    /* Player block. */
    PBLK_VALUE_1B78 = 0x1B78,
    PBLK_FLAG_1B7A = 0x1B7A
};
enum {
    /* Big-card frame (TCAeFrmBigCard). */
    BIGCARD_VTABLE = 0x88,        /* u32: vtable pointer */
    BIGCARD_COLOR = 0x58,         /* u32: 0xFFFFFF (white) */
    BIGCARD_SLOT_STATE = 0xD8,    /* embedded CardSlotState record */
    BIGCARD_SLOT_ENTRY = 0x178,   /* u32: table entry of the shown slot */
    BIGCARD_PRIOR_ID_A = 0x17C,   /* u32: -1 = none */
    BIGCARD_VTABLE2 = 0x180,      /* u32: second vtable pointer */
    BIGCARD_CHILD_VALUE = 0x184,  /* u32: value from the child object's vf+0x14, 0 if no child */
    BIGCARD_FIELD_188 = 0x188,    /* u32: cleared by the ctor */
    BIGCARD_FIELD_18C = 0x18C,    /* u32: cleared by the ctor */
    BIGCARD_SHOWN_A = 0x190,      /* u32: cleared by Reset */
    BIGCARD_SHOWN_B = 0x194,      /* u32: cleared by Reset */
    BIGCARD_PRIOR_ID_B = 0x198,   /* u32: -1 = none */
    /* Rectangle record returned by TCAeFrm_GetRectPtr. */
    RECT_SLOT = 4,                /* s16: slot index */
    /* Card slot state record. */
    CSS_ID = 0,                   /* u32: -1 = none */
    CSS_FIELD_4 = 4,
    CSS_F32_8 = 8,
    CSS_U16_C = 0xC,              /* u16: 0xFFFF = none */
    CSS_F32_10 = 0x10,
    CSS_NESTED = 0x54,            /* nested card-state record */
    CSS_ID_B = 0xA0,              /* u32: -1 = none */
    CSS_FIELD_A4 = 0xA4,
    CSS_VTABLE = 0xA8,
    /* Phase frame (TCAeFrmPhase). */
    PHFRM_VTABLE = 0x88,
    PHFRM_PLAYER = 0xD8,          /* u32: selected player, -1 = none */
    PHFRM_PENDING = 0xDC,         /* u32: pending transition, 0 = none */
    PHFRM_ID_E0 = 0xE0,           /* u32: -1 = none */
    PHFRM_ID_E4 = 0xE4,           /* u32: -1 = none */
    /* Ready frame (TCardReadyFrame). */
    READYFRM_VTABLE = 0x88,
    READYFRM_CHILD_B = 0x130,     /* child object, freed through its own vtable */
    READYFRM_CHILD_A = 0x140,     /* child object (secondary base, vtable at +0x18) */
    /* Scripted camera. */
    SCAM_FIELD_54 = 0x54,         /* copied from the motion object (+0x1C of its header) */
    SCAM_FLAGS = 0xA8,            /* bit 0: snap to terrain height */
    SCAM_POS = 0xCC,              /* vec3: camera position */
    SCAM_TARGET = 0xD8,           /* vec3: look-at target */
    SCAM_TIME = 0xEC,             /* f32: playback time */
    SCAM_TIME_STEP = 0xF0,        /* f32: time added per update */
    SCAM_SCALE = 0xF4,            /* vec3: per-axis scale of the sampled path */
    SCAM_MOTION = 0x160,          /* motion object: +4 points at a header whose +4 is the frame count */
    SCAM_MATRIX = 0x164,          /* transform matrix applied to position and target */
    SCAM_TARGET_OVERRIDE = 0x194, /* vec3 used as target while SCAM_OVERRIDE_ON is set */
    SCAM_OVERRIDE_ON = 0x1A0,     /* u32 */
    /* Scripted camera stack slots. */
    STK_SC_RAY_START = 8,         /* vec3 (y at sp+0xC) */
    STK_SC_RAY_START_Y = 0xC,
    STK_SC_RAY_END = 0x14,        /* vec3 (y at sp+0x18) */
    STK_SC_RAY_END_Y = 0x18,
    STK_SC_TMP = 0x20,            /* vec3: transformed point */
    STK_SC_DIR = 0x2C,            /* vec3: normalised direction */
    STK_SC_OUTPTRS = 0x38,        /* 4 pointers to the output vectors below */
    STK_SC_POS = 0x48,            /* vec3: sampled position */
    STK_SC_DELTA = 0x54,          /* vec3: sampled direction offset */
    STK_SC_OUT_C = 0x60,
    STK_SC_OUT_D = 0x64,
    STK_SC_CONV_HI = 0x70,        /* u32 high word of the int->double conversion (0x43300000) */
    STK_SC_CONV_LO = 0x74,        /* u32 low word: frame count - 1 */
    /* Camera director. */
    CAMDIR_FIELD_50 = 0x50,
    CAMDIR_CUR_CFG = 0x5C,
    CAMDIR_ID_A = 0x64,           /* s16 */
    CAMDIR_NEW_SHOT = 0x6C,
    CAMDIR_CUR_SHOT = 0x70,
    CAMDIR_ID_B = 0x80,           /* s16 */
    CAMDIR_FIELD_90 = 0x90,
    CAMDIR_LOCK = 0xC8,           /* u32: set while a special shot is locked */
    CAMDIR_FLAGS = 0xE8           /* bit 0 set by shot 8 */
};
#define VTABLE_BIGCARD    G_VTABLE_BIGCARD
#define VTABLE_BIGCARD2   G_VTABLE_BIGCARD2
#define VTABLE_CARDSLOT   G_VTABLE_CARDSLOT
#define VTABLE_PHASEFRM   G_VTABLE_PHASEFRM
#define VTABLE_READYFRM   G_VTABLE_READYFRM
static void set_fpr_single(CPUState* c,unsigned r,f64 x){c->fpr[r]=(f64)(f32)x;c->ps1[r]=c->fpr[r];}
static void store_fpr_f32(CPUState* c,u32 a,unsigned r){g_w32(c,a,lf_f32bits((f32)c->fpr[r]));}
static f64 read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
/** Reset the displayed card after consulting its current slot object. */
/* 80213D74 PSO3_TCAeFrmBigCard_Reset: 22 original instructions. */
void port_TCAeFrmBigCard_Reset(CPUState* ctx){
    u32 obj=ctx->gpr[3],rect=guest_call(ctx,PSO3_TCAeFrm_GetRectPtr_802132E4,obj),slot=(u32)g_s16(ctx,rect+RECT_SLOT);
    u32 data=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,obj);guest_call(ctx,PSO3_Object_GetAt5e08_801E06D0,data,slot);
    g_w32(ctx,obj+BIGCARD_SHOWN_A,0);g_w32(ctx,obj+BIGCARD_SHOWN_B,0);g_w32(ctx,obj+BIGCARD_PRIOR_ID_A,0xFFFFFFFF);g_w32(ctx,obj+BIGCARD_PRIOR_ID_B,0xFFFFFFFF);ctx->gpr[3]=0;
}
/** Construct a big-card frame and remember the slot's prior presentation state. */
/* 80213E70 PSO3_TCAeFrmBigCard_Ctor: 63 original instructions. */
void port_TCAeFrmBigCard_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor);guest_call(ctx,PSO3_CardSlotState_Init_Thunk,obj+BIGCARD_SLOT_STATE);
    g_w32(ctx,obj+BIGCARD_VTABLE,VTABLE_BIGCARD);g_w32(ctx,obj+BIGCARD_VTABLE2,VTABLE_BIGCARD2);
    guest_call(ctx,PSO3_TCFrameItem_SetClassName,obj,obj,G_STR_TCAE_FRM_BIG_CARD);g_w32(ctx,obj+BIGCARD_COLOR,0xFFFFFF);
    g_w32(ctx,obj+BIGCARD_FIELD_18C,0);g_w32(ctx,obj+BIGCARD_FIELD_188,0);
    u32 data=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,obj);
    if(guest_call(ctx,PSO3_TObject_CallVf12_801DD254,data,0xFFFFFFFF)){
        data=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,obj);u32 child=guest_call(ctx,PSO3_TObject_CallVf12_801DD254,data,0xFFFFFFFF);
        g_w32(ctx,obj+BIGCARD_CHILD_VALUE,guest_call(ctx,g_u32(ctx,g_u32(ctx,child+8)+0x14),child));
    }else g_w32(ctx,obj+BIGCARD_CHILD_VALUE,0);
    guest_call(ctx,PSO3_TCAeFrmBigCard_Reset,obj);u32 rect=guest_call(ctx,PSO3_TCAeFrm_GetRectPtr_802132E4,obj);
    if(g_s16(ctx,rect+RECT_SLOT)!=4){rect=guest_call(ctx,PSO3_TCAeFrm_GetRectPtr_802132E4,obj);u32 slot=(u32)g_s16(ctx,rect+RECT_SLOT);
        data=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,obj);g_w32(ctx,obj+BIGCARD_SLOT_ENTRY,guest_call(ctx,PSO3_Table_GetSlot5d9c,data,slot));}
    ctx->gpr[3]=obj;
}
/** Initialize the embedded slot state and its nested card-state record. */
/* 802144E4 PSO3_CardSlotState_Init_Thunk: 44 original instructions. */
void port_CardSlotState_Init_Thunk(CPUState* ctx){
    u32 obj=ctx->gpr[3];set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x4338));g_w32(ctx,obj+CSS_VTABLE,VTABLE_CARDSLOT);
    g_w32(ctx,obj+CSS_ID,0xFFFFFFFF);g_w32(ctx,obj+CSS_ID_B,0xFFFFFFFF);g_w32(ctx,obj+CSS_FIELD_4,0);store_fpr_f32(ctx,obj+CSS_F32_8,0);
    g_w16(ctx,obj+CSS_U16_C,0xFFFF);store_fpr_f32(ctx,obj+CSS_F32_10,0);g_w32(ctx,obj+CSS_FIELD_A4,0);guest_call(ctx,PSO3_CardSlotState_Init_801DEAC0,obj+CSS_NESTED);ctx->gpr[3]=obj;
}
/* 802155B8 PSO3_TCAeFrmPhase_Create: 20 original instructions. */
void port_TCAeFrmPhase_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0xE8);
    if(obj)obj=guest_call(ctx,PSO3_TCAeFrmPhase_Ctor,obj,a,b);ctx->gpr[3]=obj;
}
/* 80215B44 PSO3_TCAeFrmPhase_Dtor: 22 original instructions. */
void port_TCAeFrmPhase_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+PHFRM_VTABLE,G_VTABLE_PHASEFRM);
        guest_call(ctx,PSO3_TCAeFrm_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}ctx->gpr[3]=obj;
}
/** Construct a phase frame with no selected player or pending transition. */
/* 80215B9C PSO3_TCAeFrmPhase_Ctor: 26 original instructions. */
void port_TCAeFrmPhase_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor);g_w32(ctx,obj+PHFRM_VTABLE,VTABLE_PHASEFRM);
    guest_call(ctx,PSO3_TCFrameItem_SetClassName,obj,obj,G_STR_TCAE_FRM_PHASE);g_w32(ctx,obj+PHFRM_PLAYER,0xFFFFFFFF);g_w32(ctx,obj+PHFRM_PENDING,0);
    g_w32(ctx,obj+PHFRM_ID_E0,0xFFFFFFFF);g_w32(ctx,obj+PHFRM_ID_E4,0xFFFFFFFF);ctx->gpr[3]=obj;
}
/** Collect unique blocking card IDs through a contiguous sequence of move records. */
/* 8021717C PSO3_Card_GetBlockingRecord: 70 original instructions. */
void port_Card_GetBlockingRecord(CPUState* ctx){
    u32 pool=ctx->gpr[3],out=ctx->gpr[4],count=0,index=0;
    /* Walk the pool records; kinds 1/5/6 can block, kind 6 continues to the next record. */
    for(;;){u32 rec=guest_call(ctx,PSO3_ActionPool_GetRecord_802175C8,pool,index);if(!rec)break;index++;
        u32 kind=g_u32(ctx,rec),flags=g_u32(ctx,rec+AREC_FLAGS);int next=kind==6;
        if(kind==1||kind==5||kind==6){
            int blocking=(flags&3)!=0;
            if(!blocking&&(flags&4)){
                s32 condition=(s8)g_u8(ctx,rec+AREC_COND);
                blocking=condition==0x7E||guest_call(ctx,PSO3_Card_HasBlockingCondition,(u32)condition)!=0;
            }
            if(blocking){s32 id=g_s16(ctx,rec+AREC_CARD);int duplicate=0;
                for(u32 i=0;i<count;i++)if(g_s16(ctx,out+i*2)==id){duplicate=1;break;}
                if(!duplicate&&id!=-1&&count<36){g_w16(ctx,out+count*2,(u32)id);count++;}
            }
        }if(!next)break;
    }ctx->gpr[3]=count;
}
/* TCardReadyFrame fields (named in readability round 3). */
enum {
    READYFRM_CHILD_VTABLE = 0x18,   /* u32 vtable pointer of the child widget owner (TObject) */
};

/** Release both ready-frame children and the base frame. */
/* 802211BC PSO3_TCardReadyFrame_Dtor: 43 original instructions. */
void port_TCardReadyFrame_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+READYFRM_VTABLE,VTABLE_READYFRM);
        u32 child=g_u32(ctx,obj+READYFRM_CHILD_A);if(child){guest_call(ctx,g_u32(ctx,g_u32(ctx,child+READYFRM_CHILD_VTABLE)+8),child,1);g_w32(ctx,obj+READYFRM_CHILD_A,0);}
        child=g_u32(ctx,obj+READYFRM_CHILD_B);if(child)guest_call(ctx,g_u32(ctx,g_u32(ctx,child)+8),child,1);
        guest_call(ctx,PSO3_TCAeFrm_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);
    }ctx->gpr[3]=obj;
}
/* 80227958 PSO3_AttackPreview_CollectCardIds_Thunk: 13 original instructions. */
void port_AttackPreview_CollectCardIds_Thunk(CPUState* ctx){
    u32 out=ctx->gpr[3],obj=g_u32(ctx,SD3E(-0x447C));ctx->gpr[4]=out;ctx->gpr[5]=obj;
    if(obj)guest_call(ctx,PSO3_AttackPreview_CollectCardIds,g_u32(ctx,obj+0x20),out,obj);
}
/* BattleEvent fields (named in readability round 3). */
enum {
    PKT_BODY = 0xC,   /* payload after the player/slot bytes (card slot tail, 0x90 bytes) */
};

/** Decode and apply a card slot's tail, then refresh all battle participants. */
/* 8022A828 PSO3_BattleEvent_ApplyCardSlotTailA: 37 original instructions. */
void port_BattleEvent_ApplyCardSlotTailA(CPUState* ctx){
    /* Byte-swap the packet, then validate player (0..3) and slot (0..8). */
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And16Alt47,packet);s32 player=(s8)g_u8(ctx,packet+PKT_PLAYER);
    if(player<0||player>=4)return;
    u32 obj=g_u32(ctx,G_PLAYER_TABLE+(u32)player*4);s32 slot=(s8)g_u8(ctx,packet+9);if(slot<0||slot>=9)return;
    if(obj)guest_call(ctx,SDK_memmove,obj+BPLAYER_CARD_SLOTS+(u32)slot*0x100,packet+PKT_BODY,0x90);
    guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}
/** Send a one-byte battle command with its newly allocated sequence number. */
/* 8022AABC PSO3_Battle_SendWithSeqId: 20 original instructions. */
void port_Battle_SendWithSeqId(CPUState* ctx){
    u32 code=ctx->gpr[3],sp=port_frame_enter(ctx,0x30),seq=guest_call(ctx,PSO3_Battle_AllocSeqId4430);
    guest_call(ctx,PSO3_Packet_Init_Thunk16,sp+STK_PKT);g_w8(ctx,sp+STK_PKT_CODE,code);g_w32(ctx,sp+STK_PKT_SEQ,seq);
    guest_call(ctx,PSO3_Packet_Send_Thunk5,sp+STK_PKT);ctx->gpr[3]=seq;port_frame_leave(ctx,0x30);
}
/** Decode and copy each player's compact stat block. */
/* 8022B610 PSO3_BattleEvent_ApplyPlayerBlocks28: 24 original instructions. */
void port_BattleEvent_ApplyPlayerBlocks28(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And16Alt48,packet);
    for(unsigned i=0;i<4;i++)guest_call(ctx,PSO3_Struct28_Copy,G_RANK_DEFAULTS+i*0x28,packet+8+i*0x28);
    guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}
/** Send one action-calculation request for the pending player. */
/* 8022BA34 PSO3_CardClient_ExecActCalcOne: 21 original instructions. */
void port_CardClient_ExecActCalcOne(CPUState* ctx){
    u32 code=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_Packet_Init_Thunk14,sp+STK_PKT);
    u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqId4430);g_w8(ctx,sp+STK_PKT_CODE2,code);g_w32(ctx,sp+STK_PKT_SEQ,seq);
    g_w8(ctx,sp+STK_PKT_CODE,g_u32(ctx,BATTLE_PENDING_PLAYER));guest_call(ctx,PSO3_Packet_Send_Thunk7,sp+STK_PKT);
    ctx->gpr[3]=seq;port_frame_leave(ctx,0x30);
}
/** Store the decoded pending action and its source player. */
/* 8022BBA8 PSO3_BattleEvent_SetPendingAction: 21 original instructions. */
void port_BattleEvent_SetPendingAction(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And16Thunk3,packet);guest_call(ctx,PSO3_ActionCtx_Copy_801E23B4,G_BATTLE_PENDING_ACTION,packet+PKT_BODY);
    g_w32(ctx,BATTLE_PENDING_FLAG,1);g_w32(ctx,BATTLE_PENDING_PLAYER,(u32)(s8)g_u8(ctx,packet+8));guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}
/* 8022C844 PSO3_CardClient_ExecActionCalc: 21 original instructions. */
void port_CardClient_ExecActionCalc(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_Packet_Init_Thunk11,sp+STK_PKT);
    u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqId4430);g_w32(ctx,sp+STK_PKT_SEQ,seq);g_w16(ctx,sp+STK_PKT_CODE,g_u16(ctx,obj+CLIENT_ID));
    guest_call(ctx,PSO3_Packet_Send_Thunk9,sp+STK_PKT);ctx->gpr[3]=seq;port_frame_leave(ctx,0x30);
}
/** Send a sequence-numbered copy of the action context for this client. */
/* 8022C908 PSO3_Battle_AllocSeqIdAndCopyActionCtx: 27 original instructions. */
void port_Battle_AllocSeqIdAndCopyActionCtx(CPUState* ctx){
    u32 obj=ctx->gpr[3],action=ctx->gpr[4],sp=port_frame_enter(ctx,0x90);guest_call(ctx,PSO3_Packet_InitAndPrepareExec,sp+STK_PKT);
    u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqId4430);g_w32(ctx,sp+STK_PKT_SEQ,seq);g_w16(ctx,sp+STK_PKT_CODE,g_u16(ctx,obj+CLIENT_ID));
    guest_call(ctx,PSO3_ActionCtx_Copy_801E23B4,sp+STK_PKT_DICE,action);g_w16(ctx,sp+STK_PKT_DICE,g_u16(ctx,obj+CLIENT_ID));
    guest_call(ctx,PSO3_ByteSwap16At2And16Alt18_Send,sp+STK_PKT);ctx->gpr[3]=seq;port_frame_leave(ctx,0x90);
}
static void phase3e(CPUState* ctx,u32 phase,u32 frame,int dice){
    u32 obj=ctx->gpr[3],value=ctx->gpr[4],sp=port_frame_enter(ctx,frame);guest_call(ctx,PSO3_Packet_Init_Thunk12,sp+STK_PKT);
    u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqId4430);g_w32(ctx,sp+STK_PKT_SEQ,seq);g_w16(ctx,sp+STK_PKT_CODE,g_u16(ctx,obj+CLIENT_ID));g_w16(ctx,sp+STK_PKT_PHASE,phase);
    if(dice)g_w16(ctx,sp+STK_PKT_DICE,value);guest_call(ctx,PSO3_ByteSwap16At2And16Alt33_Send,sp+STK_PKT);ctx->gpr[3]=seq;port_frame_leave(ctx,frame);
}
/* 8022C974 PSO3_CardClient_EndPhaseMove: 22 original instructions. */
void port_CardClient_EndPhaseMove(CPUState* ctx){phase3e(ctx,3,0x30,0);}
/* 8022CA34 PSO3_CardClient_EndPhaseSet: 22 original instructions. */
void port_CardClient_EndPhaseSet(CPUState* ctx){phase3e(ctx,2,0x30,0);}
/* 8022CBD4 PSO3_CardClient_EndPhaseDraw: 22 original instructions. */
void port_CardClient_EndPhaseDraw(CPUState* ctx){phase3e(ctx,5,0x30,0);}
/* 8022CC88 PSO3_CardClient_EndPhaseDice: 24 original instructions. */
void port_CardClient_EndPhaseDice(CPUState* ctx){phase3e(ctx,1,0x40,1);}
/** Append a decoded action to its player's bounded action-history array. */
/* 8022D044 PSO3_BattleEvent_AppendActionRecord: 32 original instructions. */
void port_BattleEvent_AppendActionRecord(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And16Alt16,packet);s32 player=g_s16(ctx,packet+PKT_PLAYER);
    if(player>=0){u32 obj=g_u32(ctx,G_PLAYER_TABLE+(u32)player*4);
        if(obj&&(s32)g_u32(ctx,obj+BPLAYER_ACTION_COUNT)<32){
            guest_call(ctx,PSO3_ActionCtx_Copy_801E23B4,obj+BPLAYER_ACTION_HISTORY+g_u32(ctx,obj+BPLAYER_ACTION_COUNT)*0x64,packet+PKT_BODY);
            g_w32(ctx,obj+BPLAYER_ACTION_COUNT,g_u32(ctx,obj+BPLAYER_ACTION_COUNT)+1);}}
    guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}
/** Decode and enqueue a card effect when the shared queue has room. */
/* 8022D1A4 PSO3_BattleEvent_QueueCardEffect: 26 original instructions. */
void port_BattleEvent_QueueCardEffect(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_BattlePkt_SwapAndDecodeBody_8022ED54,packet);guest_call(ctx,PSO3_Global_Return1D,(u32)g_s16(ctx,packet+8));
    u32 count=g_u32(ctx,BATTLE_EFFECT_QUEUE_COUNT);if((s32)count<64){guest_call(ctx,PSO3_Struct0c_CopyMixed,G_EFFECT_QUEUE+count*12,packet+8);
        g_w32(ctx,BATTLE_EFFECT_QUEUE_COUNT,g_u32(ctx,BATTLE_EFFECT_QUEUE_COUNT)+1);}guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}
/* BattleEvent fields (named in readability round 3). */
enum {
    PKT_BATTLE_STATE = 0x1B,   /* u8 copied to the battle-state byte at r13-0x4404 */
    PKT_PHASE_NO = 0xA,   /* s8 new phase number */
};

/** Apply phase data and clear per-phase queues before notifying the registered callbacks. */
/* 8022D440 PSO3_BattleEvent_ApplyPhaseChange: 76 original instructions. */
void port_BattleEvent_ApplyPhaseChange(CPUState* ctx){
    /* base = the battle state record; +0x34A holds the previous phase number. */
    u32 packet=ctx->gpr[3],base=G_SESSION_TABLES_BASE;guest_call(ctx,PSO3_ByteSwap16At2And32And16Alt5,packet);
    s32 old=(s8)g_u8(ctx,base+SESSTAB_PHASE_NO);g_w8(ctx,SD3E(-0x4404),g_u8(ctx,packet+PKT_BATTLE_STATE));
    guest_call(ctx,PSO3_Struct18_CopyMixed,base+SESSTAB_BYTE_348,packet+8);
    if(old!=(s8)g_u8(ctx,packet+PKT_PHASE_NO)){
        if(old==1){
            for(unsigned off=0;off<16;off+=4){u32 obj=g_u32(ctx,base+SESSTAB_PLAYER_PTRS+off);if(obj){
                g_w32(ctx,obj+BPLAYER_ACTION_COUNT,0);g_w8(ctx,g_u32(ctx,base+SESSTAB_PLAYER_PTRS+off)+PBLK_FLAG_1B7A,0);g_w16(ctx,g_u32(ctx,base+SESSTAB_PLAYER_PTRS+off)+PBLK_VALUE_1B78,0xFFFF);}}
            guest_call(ctx,PSO3_EffectQueue_Clear);guest_call(ctx,PSO3_Record64_InitMinus1,base+SESSTAB_RECORD_658);
            g_w32(ctx,BATTLE_PENDING_FLAG,0);g_w32(ctx,BATTLE_PENDING_PLAYER,0xFFFFFFFF);g_w32(ctx,BATTLE_PHASE_STATE_B,0);
        }else if(old==4||old==5)g_w32(ctx,BATTLE_PHASE_STATE_B,0);
        /* Notify the null-terminated list of phase-change callbacks. */
        for(unsigned off=0;;off+=4){u32 callback=g_u32(ctx,SD3E(-0x6D30)+off);if(!callback)break;guest_call(ctx,callback);}
    }
    g_w32(ctx,SD3E(-0x4444),1);guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}
/* 8022ED54 PSO3_BattlePkt_SwapAndDecodeBody: 13 original instructions. */
void port_BattlePkt_SwapAndDecodeBody(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16AtPlus2,packet);guest_call(ctx,PSO3_ByteSwap16InPlace_Thunk24,packet+8);
}
/* f32 50.0: height above the camera position where the ground probe starts. */
#define F32_PROBE_UP_50   (GUEST_R2-0x3F78)
/* f32 -50.0: probe depth below the camera position (ray end offset). */
#define F32_PROBE_DOWN_50 (GUEST_R2-0x3F74)
/** Sample a scripted camera path, transform its position/target and apply optional terrain height. */
/* 802522E4 PSO3_TScriptedCamera_Mode3_FollowMotionPath: 144 original instructions. */
void port_TScriptedCamera_Mode3_FollowMotionPath(CPUState* ctx){
    /* Done (return 1) once the playback time has passed the last frame; f64 2^52 is the int->double conversion bias. */
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x80),motion=g_u32(ctx,obj+SCAM_MOTION);
    ctx->fpr[2]=read_f64(ctx,G_F64_INT2F_UNSIGNED_BIAS);g_w32(ctx,sp+STK_SC_CONV_HI,0x43300000);
    u32 header=g_u32(ctx,motion+4);set_fpr_single(ctx,1,g_f32(ctx,obj+SCAM_TIME));g_w32(ctx,sp+STK_SC_CONV_LO,g_u32(ctx,header+4)-1);
    ctx->fpr[0]=read_f64(ctx,sp+STK_SC_CONV_HI);set_fpr_single(ctx,0,ctx->fpr[0]-ctx->fpr[2]);
    if(!(ctx->fpr[1]<=ctx->fpr[0])){ctx->gpr[3]=1;port_frame_leave(ctx,0x80);return;}
    g_w32(ctx,sp+STK_SC_OUTPTRS,sp+STK_SC_POS);g_w32(ctx,sp+STK_SC_OUTPTRS+4,sp+STK_SC_DELTA);g_w32(ctx,sp+STK_SC_OUTPTRS+8,sp+STK_SC_OUT_C);g_w32(ctx,sp+STK_SC_OUTPTRS+12,sp+STK_SC_OUT_D);
    guest_call(ctx,0x80384FEC,motion,sp+STK_SC_OUTPTRS);g_w32(ctx,obj+SCAM_FIELD_54,g_u32(ctx,g_u32(ctx,g_u32(ctx,obj+SCAM_MOTION))+0x1C));
    /* Scale the sampled position and direction per axis. */
    for(unsigned off=0;off<12;off+=4){
        set_fpr_single(ctx,1,g_f32(ctx,obj+SCAM_SCALE+off));set_fpr_single(ctx,0,g_f32(ctx,sp+STK_SC_DELTA+off));
        set_fpr_single(ctx,0,ctx->fpr[0]*ctx->fpr[1]);store_fpr_f32(ctx,sp+STK_SC_DELTA+off,0);
        set_fpr_single(ctx,0,g_f32(ctx,sp+STK_SC_POS+off));set_fpr_single(ctx,0,ctx->fpr[0]*ctx->fpr[1]);store_fpr_f32(ctx,sp+STK_SC_POS+off,0);
    }
    for(unsigned off=0;off<12;off+=4){set_fpr_single(ctx,0,g_f32(ctx,sp+STK_SC_POS+off));store_fpr_f32(ctx,obj+SCAM_POS+off,0);}
    for(unsigned off=0;off<12;off+=4){set_fpr_single(ctx,0,g_f32(ctx,sp+STK_SC_DELTA+off));store_fpr_f32(ctx,sp+STK_SC_DIR+off,0);}
    guest_call(ctx,PSO3_Nj_Vec3_Normalize,sp+STK_SC_DIR);
    for(unsigned off=0;off<12;off+=4){set_fpr_single(ctx,1,g_f32(ctx,obj+SCAM_POS+off));set_fpr_single(ctx,0,g_f32(ctx,sp+STK_SC_DIR+off));
        set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);store_fpr_f32(ctx,obj+SCAM_TARGET+off,0);}
    guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,0);guest_call(ctx,PSO3_Nj_UnitMatrix_80387358,0);guest_call(ctx,PSO3_Nj_MultiMatrix_80387DB4,0,obj+SCAM_MATRIX);
    guest_call(ctx,PSO3_Nj_CalcPoint_80386F90,0,obj+SCAM_POS,sp+STK_SC_TMP);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+SCAM_POS,sp+STK_SC_TMP);
    guest_call(ctx,PSO3_Nj_CalcPoint_80386F90,0,obj+SCAM_TARGET,sp+STK_SC_TMP);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+SCAM_TARGET,sp+STK_SC_TMP);guest_call(ctx,PSO3_Nj_PopMatrixN_80387EE0,1);
    /* A target override replaces the computed look-at point. */
    if(g_u32(ctx,obj+SCAM_OVERRIDE_ON))guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+SCAM_TARGET,obj+SCAM_TARGET_OVERRIDE);
    /* Optionally raise the camera by the terrain height under it (probe from +50 to -50). */
    if(g_u32(ctx,obj+SCAM_FLAGS)&1){
        u32 copied=guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+STK_SC_RAY_START,obj+SCAM_POS);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+STK_SC_RAY_END,copied);
        set_fpr_single(ctx,1,g_f32(ctx,F32_PROBE_UP_50));set_fpr_single(ctx,0,g_f32(ctx,F32_PROBE_DOWN_50));
        store_fpr_f32(ctx,sp+STK_SC_RAY_END_Y,1);store_fpr_f32(ctx,sp+STK_SC_RAY_START_Y,0);u32 hit=guest_call(ctx,PSO3_csnVector,sp+STK_SC_RAY_END,sp+STK_SC_RAY_START,0xFFFFFFFF);
        if(hit){u32 pos=g_u32(ctx,hit+4);set_fpr_single(ctx,1,g_f32(ctx,obj+SCAM_POS+4));set_fpr_single(ctx,0,g_f32(ctx,pos+4));
            set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);store_fpr_f32(ctx,obj+SCAM_POS+4,0);}
    }
    set_fpr_single(ctx,1,g_f32(ctx,obj+SCAM_TIME));set_fpr_single(ctx,0,g_f32(ctx,obj+SCAM_TIME_STEP));set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);
    store_fpr_f32(ctx,obj+SCAM_TIME,0);ctx->gpr[3]=0;port_frame_leave(ctx,0x80);
}
/* TScriptedCamera fields (named in readability round 3). */
enum {
    SCAM_VTABLE = 0x18,   /* u32 vtable pointer (dtor resets it to the base table) */
};

/* 80252CC0 PSO3_TScriptedCamera_Dtor: 22 original instructions. */
void port_TScriptedCamera_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+SCAM_VTABLE,G_CAMVT_UI_SHAKE);
        guest_call(ctx,PSO3_TPositionHolder_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);}ctx->gpr[3]=obj;
}
/** Switch a director to mode4 and copy the requested per-player camera configuration. */
/* 80252FD8 PSO3_TCardCameraDirector_SetCameraMode_Thunk3: 25 original instructions. */
void port_TCardCameraDirector_SetCameraMode_Thunk3(CPUState* ctx){
    u32 player=ctx->gpr[3],src=ctx->gpr[4],director=g_u32(ctx,G_AI_PLAYER_TABLE+player*4);
    if(director)guest_call(ctx,PSO3_TCardCameraDirector_SetCameraMode,director,4);guest_call(ctx,PSO3_Struct2c_Copy,0x804E9BD0+player*0x2C,src);
}
/* 802546FC PSO3_Table_MapFlag: 12 original instructions. */
void port_Table_MapFlag(CPUState* ctx){
    u32 flag=ctx->gpr[4];ctx->gpr[3]=flag==0||flag==5||flag==9||flag==12||flag==13||flag==14;
}
/** Enter the default camera mode when no locked special shot is active. */
/* 802547B0 PSO3_TCardCameraDirector_SetMode_Thunk: 24 original instructions. */
void port_TCardCameraDirector_SetMode_Thunk(CPUState* ctx){
    u32 obj=ctx->gpr[3];if((s32)g_u32(ctx,obj+CAMDIR_FIELD_50)<0||g_u32(ctx,obj+CAMDIR_LOCK))return;
    u32 shot=g_u32(ctx,obj+CAMDIR_SHOT);if(g_u32(ctx,obj+CAMDIR_MODE)==2&&(shot==6||shot-7<=1))return;
    guest_call(ctx,PSO3_TCardCameraDirector_SetCameraMode,obj,1);
}
/** Apply a changed shot, retaining the existing shot when every comparison still matches. */
/* 80254848 PSO3_TCardCameraDirector_ApplyShotChange: 76 original instructions. */
void port_TCardCameraDirector_ApplyShotChange(CPUState* ctx){
    u32 obj=ctx->gpr[3],shot=g_u32(ctx,obj+CAMDIR_NEW_SHOT);
    if(g_s16(ctx,obj+CAMDIR_ID_B)==g_s16(ctx,obj+CAMDIR_ID_A)&&g_u32(ctx,obj+CAMDIR_FIELD_50)==g_u32(ctx,obj+CAMDIR_CUR_CFG)&&
       shot==g_u32(ctx,obj+CAMDIR_CUR_SHOT)&&!g_u32(ctx,obj+CAMDIR_FIELD_90))return;
    /* Dispatch on the new shot: set the matching camera mode (4,5,7 also lock the director). */
    switch(shot){
    case 0:guest_call(ctx,PSO3_Stub_Nop_M,obj);break;
    case 1:guest_call(ctx,PSO3_TCardCameraDirector_SetCameraModeViaThunk,obj);break;
    case 2:guest_call(ctx,PSO3_TCardCameraDirector_SetMode_Thunk,obj);break;
    case 3:guest_call(ctx,PSO3_TCardCameraDirector_SetCameraMode_Thunk,obj);break;
    case 4:case 5:case 7:guest_call(ctx,PSO3_TCardCameraDirector_SetCameraMode,obj,shot==4?6:shot==5?7:8);g_w32(ctx,obj+CAMDIR_LOCK,1);break;
    case 8:g_w32(ctx,obj+CAMDIR_FLAGS,g_u32(ctx,obj+CAMDIR_FLAGS)|1);break;
    }
}
