/* Battle batch4b: battle state/packets, AI, card presentation and rewards. */
#include "port.h"
#include "leafops.h"
#define SD4B(x) (0x80581F20u+(u32)(s32)(x))
static void set_fpr_single(CPUState* c,unsigned r,f64 v){c->fpr[r]=(f64)(f32)v;c->ps1[r]=c->fpr[r];}
static f64 read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
static void stored4b(CPUState* c,u32 a,unsigned r){u64 v=lf_f64bits(c->fpr[r]);g_w32(c,a,(u32)(v>>32));g_w32(c,a+4,(u32)v);}
static void restore4b(CPUState* c,unsigned r,f64 v,f64 paired){union{f32 f;u32 u;}p={(f32)paired};if(!(p.u&0x7F800000)&&(p.u&0x7FFFFF))p.u=0;c->fpr[r]=v;c->ps1[r]=p.f;}

/* Battle client object (r3 of most functions here). */
enum{
    BCLIENT_FLAGS=0x30,          /* bit 0 = active */
    BCLIENT_OWNER_ID=0x1C,       /* u16 owner / player id sent in packets */
    BCLIENT_SIDE_SLOT=0x188,     /* side/slot index (+0x8000 when alternate) */
    BCLIENT_SIDE_SLOT_COPY=0x190,
    BCLIENT_TEAM_MASK=0x194,     /* team mask or alternate slot-table entry */
    BCLIENT_CARDSTATES=0x1E4,    /* array of BATTLE_CARDS_PER_PLAYER card states */
    BCLIENT_CARDREFS=0xAE4,      /* array of card references */
    BCLIENT_RECORDS=0x8C,        /* array of 16 sentinel records */
    BCLIENT_CARDSTATE_STRIDE=0x100,
    BCLIENT_CARDREF_STRIDE=0x74,
    BCLIENT_RECORD_STRIDE=0x10
};
#define BATTLE_CLIENT_COUNT 4
#define BATTLE_CARDS_PER_PLAYER 9
#define BATTLE_RECORD_COUNT 16
/* Card state (element of BCLIENT_CARDSTATES). */
enum{ CARDSTATE_HANDLE=4 };
/* Card table record (PSO3_CardTable_GetRecordById). */
enum{
    CARDREC_CATEGORY=0x44,       /* u8; 5 = category5 card, 0/1 = story card types */
    CARDREC_RANK=0x45,           /* s8 rank, compared first */
    CARDREC_COST=0x4B,           /* s8 cost, tie-break */
    CARDREC_RANK_KIND=0x98       /* s16: hundreds digit pair = rank, remainder = kind */
};
/* Outgoing packet built on the guest stack: sp + STK_PACKET is the packet. */
enum{ STK_PACKET=8, STK_PKT_SEQ=0x10, STK_PKT_OWNER=0x18 };
/* Card camera director. */
enum{ CAMDIR_MODE_A=0x50, CAMDIR_MODE_B=0x84 };
/* Battle player-slot table (s16 per slot, read after the IsPlayerSlotLive check). */
enum{ SLOTTBL_ENTRIES=0x2C };
enum{ PBLK_FLAG_1B7A=0x1B7A, PBLK_VALUE_1B78=0x1B78, PLAYER_BLOCK_IS_CPU=0x1B7B, PBLK_FIELD_28=0x28, AI_CARD_COUNT=0x6C, AI_CARDS=0x54, CH_CARD_ID=0x6 };
/* TCardAIAnalysis object. */
enum{
    AIA_CLEAR_AREA=0xC08,        /* cleared at the start of each analysis */
    AIA_CTX=0xC18,               /* AI context block (AICtx_InitFields) */
    AIA_FIELD_CARD_COUNT=0xC90,  /* s32 number of classified field cards */
    AIA_PHASE_TIMER=0x7C0        /* phase timer sub-object */
};
/* Turn flag bits (flags word at +0x3C of the analysis object). */
enum{ AIFLAG_1=1, AIFLAG_2=2, AIFLAG_4=4, AIFLAG_8=8 };
/* Floating card material object. */
enum{
    FLOATMAT_MODEL=0xB8,         /* resolved model entry */
    FLOATMAT_MOTION=0xBC,        /* resolved motion entry */
    FLOATMAT_ROWS=0xC4,          /* table of (model, motion) rows, 8 bytes per side, 0x10 per step */
    FLOATMAT_STEP=0xC8           /* current step, reset to 0 when a row is negative */
};
#define BINMODEL_TABLE_PTR SD4B(-0x5680) /* guest global holding the BinModel table pointer */
/* Auction UI object. */
enum{ AUCTIONUI_ACTIVE_CHILD=0x24C8 };
/* Deck slot widget. */
enum{ STK_SLOT_ENABLED=8 };
#define DECK_EDITOR_SLOT_STATE 0x5A10 /* s8 per slot (stride 2) in the deck editor; 3..4 = locked */
/* Card detail page. */
enum{ CARDDETAIL_FADE=0xCC };
/* TObjCardSetColi registry: global table of up to 64 object pointers plus a reference count. */
#define COLI_TABLE SD4B(-0x4118)
#define COLI_REFCOUNT SD4B(-0x4114)
/* Item shuffle / seed request globals. */
enum{ SHUF_COUNT=0x3C };
/* Random-seed request state (guest globals) and its packet. */
#define SEED_NET_HANDLE SD4B(-0x59B0)   /* network handle used to send the request, 0 = offline */
#define SEED_SEQUENCE SD4B(-0x3984)     /* sequence number of the latest seed request */
#define SEED_PENDING SD4B(-0x3980)      /* 1 once a request has been sent */
#define SEED_VALUE SD4B(-0x3988)        /* seed generated for the latest request */
#define SEED_CLEAR_A SD4B(-0x3990)      /* reply bookkeeping, cleared on a new request */
#define SEED_CLEAR_B SD4B(-0x398C)
#define SEED_STATE SD4B(-0x6470)        /* 3 = request sent, 0 = idle */
enum{ STK_SEED_PKT=8, STK_SEED_FLAG=9, STK_SEED_SEQ=0xC, STK_SEED_ZERO=0x10, STK_SEED_VALUE=0x14,
      STK_SEED_DBL_HI=0x18, STK_SEED_DBL_LO=0x1C };
/* Shuffle stack slots: two int-to-double conversion pairs and the fctiw result. */
enum{ STK_SHUF_RAND_HI=8, STK_SHUF_RAND_LO=0xC, STK_SHUF_COUNT_HI=0x10, STK_SHUF_COUNT_LO=0x14,
      STK_SHUF_INDEX_HI=0x18, STK_SHUF_INDEX_LO=0x1C };
#define F64_INT_BIAS G_F64_INT_BIAS_8042D608      /* f64 4503601774854144.0 = 2^52+2^31: int-to-double conversion bias */
#define F64_INT_BIAS_SEED G_F64_INT_BIAS_SEED /* same constant, copy used by the seed request */
#define F32_RAND_SCALE_SHUF GUEST_R2-0x2C44 /* f32 2^-15 (3.0517578125e-05): scales a 15-bit rand() to 0..1 */
#define F32_RAND_SCALE_SEED GUEST_R2-0x2ACC /* f32 2^-15: same scale for the seed */
#define F32_2_POW_32 GUEST_R2-0x2AD0        /* f32 4294967296.0: seed range */
#define CONV_EXP_HI 0x43300000              /* high word of the int-to-double magic double (exponent 2^52) */
#define SIGN_FLIP 0x80000000                /* xor to turn a signed int into the biased magic-double low word */
/* AI context block (AICtx_InitFields): two 4-word arrays and some scalars; meanings not yet identified. */
enum{ AICTX_ARR_A=0x60, AICTX_F70=0x70, AICTX_F74=0x74, AICTX_F78=0x78, AICTX_F7C=0x7C,
      AICTX_ARR_B=0x80, AICTX_F90=0x90, AICTX_F94=0x94, AICTX_F98=0x98, AICTX_F9C=0x9C, AICTX_FA0=0xA0 };
/* Card deck lists for GetBattleStats: decks below USER_DECK_FIRST come from the stats object, the rest from a static table. */
enum{ USER_DECK_FIRST=0x19, DECKLIST_CARDS=0x14, USERDECK_CARDS=0xC, USERDECK_STRIDE=0x70, USERDECK_CARD_COUNT=0x1F };
#define USERDECK_TABLE G_USERDECK_TABLE
/* Battle result table (0x8C per slot, in guest bss). */
#define RESULT_TABLE G_RESULT_TABLE
enum{ RESULT_STRIDE=0x8C, RESULT_FILLED=0x66 /* s8, nonzero = slot has a player */ };
/* ADX file object / stream table. */
enum{ ADXOBJ_STREAM=0x1C, ADXOBJ_ACTIVE=0x20, ADXOBJ_STREAM_INDEX=0x24,
      ADXTBL_STRIDE=0x48, ADXTBL_SIZE_BYTES=0x44, ADX_SECTOR_SIZE=2048 };
#define ADXTBL G_ADXTBL
/* Hero scientist NPC model table (guest global). */
#define HERO_MODEL_TABLE SD4B(-0x3D58)
enum{ HERO_VARIANT_COUNT=4 };

/** 8020D5B0 PSO3_TeamMask_ToBattleSlot (35): set r3 figure's side/slot from r4 mask and r5 alternate flag. */
void port_TeamMask_ToBattleSlot(CPUState* ctx){
    /* Index from the team mask; for the alternate side add 0x8000 and pick the slot-table entry of (index+2) mod 4, else store the mask itself. */
    u32 obj=ctx->gpr[3],mask=ctx->gpr[4],alternate=ctx->gpr[5],index=guest_call(ctx,PSO3_TeamMask_ToIndex_Thunk,mask);g_w32(ctx,obj+BCLIENT_SIDE_SLOT,index);
    if(alternate){g_w32(ctx,obj+BCLIENT_SIDE_SLOT,g_u32(ctx,obj+BCLIENT_SIDE_SLOT)+0x8000);u32 raw=guest_call(ctx,PSO3_TeamMask_ToIndex,mask)+2;/* PPC signed remainder by4, including wraparound. */
        s32 value=(s32)raw;s32 remainder=value-port_div(value,4)*4;g_w32(ctx,obj+BCLIENT_TEAM_MASK,guest_call(ctx,PSO3_BattleSlotTable_Get_801E51F8,(u32)remainder));}
    else g_w32(ctx,obj+BCLIENT_TEAM_MASK,mask);g_w32(ctx,obj+BCLIENT_SIDE_SLOT_COPY,g_u32(ctx,obj+BCLIENT_SIDE_SLOT));
}
/* CardState fields (named in readability round 3). */
enum {
    CL_PREV_FLAGS = 0x34,   /* the phase flags +0x40 last seen */
};

/** 8022A6AC PSO3_CardState_ResetAndZeroAlt (50): reset nine cards/references, sixteen records and AI tables. */
void port_CardState_ResetAndZeroAlt(CPUState* ctx){
    /* Zero header fields, reset every card state/ref and record, clear the scratch block and the AI tables. */
    u32 obj=ctx->gpr[3];g_w32(ctx,obj+PBLK_FIELD_28,0);g_w32(ctx,SD4B(-0x4440),0);g_w32(ctx,SD4B(-0x443C),0);g_w32(ctx,obj+CL_PREV_FLAGS,0);g_w32(ctx,obj+BCLIENT_FLAGS,0);g_w32(ctx,SD4B(-0x4410),0);g_w32(ctx,SD4B(-0x4448),0);
    for(u32 i=0;i<BATTLE_CARDS_PER_PLAYER;i++){guest_call(ctx,PSO3_CardState_ResetAndZero,obj+BCLIENT_CARDSTATES+i*BCLIENT_CARDSTATE_STRIDE);guest_call(ctx,PSO3_CardRef_ResetAndZero,obj+BCLIENT_CARDREFS+i*BCLIENT_CARDREF_STRIDE);}
    for(u32 i=0;i<BATTLE_RECORD_COUNT;i++)guest_call(ctx,PSO3_Record_InitSentinels_8022EEF8,obj+BCLIENT_RECORDS+i*BCLIENT_RECORD_STRIDE);
    guest_call(ctx,SDK_memset,obj+0x38,0,0x54);g_w8(ctx,obj+PBLK_FLAG_1B7A,0);g_w16(ctx,obj+PBLK_VALUE_1B78,0xFFFF);g_w8(ctx,obj+PLAYER_BLOCK_IS_CPU,0);guest_call(ctx,PSO3_AI_StaticResetTables,0);
}
/** 8022BB20 PSO3_Battle_ClearActiveBit (14): clear active bit on all four existing battle clients. */
void port_Battle_ClearActiveBit(CPUState* ctx){for(u32 i=0;i<BATTLE_CLIENT_COUNT;i++){u32 obj=g_u32(ctx,G_PLAYER_TABLE+i*4);if(obj)g_w32(ctx,obj+BCLIENT_FLAGS,g_u32(ctx,obj+BCLIENT_FLAGS)&~1u);}ctx->gpr[3]=16;}
/** 8022BB58 PSO3_Battle_SetActiveBit (20): set active bit on all four existing battle clients. */
void port_Battle_SetActiveBit(CPUState* ctx){for(u32 i=0;i<BATTLE_CLIENT_COUNT;i++){u32 obj=g_u32(ctx,G_PLAYER_TABLE+i*4);if(obj)g_w32(ctx,obj+BCLIENT_FLAGS,g_u32(ctx,obj+BCLIENT_FLAGS)|1);}ctx->gpr[3]=16;}
/** 8022BE54 PSO3_CardHandle_GetPlayerIndex_b_Thunk (38): resolve r3 handle to one of its owner's nine card states. */
void port_CardHandle_GetPlayerIndex_b_Thunk(CPUState* ctx){
    u32 handle=ctx->gpr[3];s32 player=(s16)guest_call(ctx,PSO3_CardHandle_GetPlayerIndex_b,handle);if(player==-1){ctx->gpr[3]=0;return;}u32 owner=g_u32(ctx,G_PLAYER_TABLE+(u32)player*4);if(!owner){ctx->gpr[3]=0;return;}
    for(u32 i=0;i<BATTLE_CARDS_PER_PLAYER;i++){u32 card=g_u32(ctx,G_PLAYER_TABLE+(u32)player*4)+BCLIENT_CARDSTATES+i*BCLIENT_CARDSTATE_STRIDE;if(g_s16(ctx,card+CARDSTATE_HANDLE)==(s16)handle){ctx->gpr[3]=card;return;}}ctx->gpr[3]=0;
}
/** 8022C898 PSO3_Battle_PreparePacketWithSeqId (28): send prepared execution record and return its sequence ID. */
void port_Battle_PreparePacketWithSeqId(CPUState* ctx){
    u32 obj=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],c=ctx->gpr[6],sp=port_frame_enter(ctx,0xA0);guest_call(ctx,PSO3_Packet_InitAndPrepareExec,sp+STK_PACKET);u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqId4430);g_w32(ctx,sp+STK_PKT_SEQ,seq);u32 owner=g_u16(ctx,obj+BCLIENT_OWNER_ID);g_w16(ctx,sp+STK_PKT_OWNER,owner);g_w16(ctx,sp+0x1C,owner);g_w16(ctx,sp+0x22,b);g_w16(ctx,sp+0x24,a);g_w16(ctx,sp+0x7E,c);guest_call(ctx,PSO3_ByteSwap16At2And16Alt18_Send,sp+STK_PACKET);ctx->gpr[3]=seq;port_frame_leave(ctx,0xA0);
}
/** 8022C9CC PSO3_Battle_AllocSeqIdAndCopy2 (26): send owner, r4 value and four-byte r5 payload; return sequence. */
void port_Battle_AllocSeqIdAndCopy2(CPUState* ctx){
    u32 obj=ctx->gpr[3],value=ctx->gpr[4],payload=ctx->gpr[5],sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_Packet_Init_Thunk10,sp+STK_PACKET);u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqId4430);g_w32(ctx,sp+STK_PKT_SEQ,seq);g_w16(ctx,sp+STK_PKT_OWNER,g_u16(ctx,obj+BCLIENT_OWNER_ID));g_w16(ctx,sp+0x1A,value);guest_call(ctx,PSO3_Copy4Bytes_8022F170,sp+0x1C,payload);guest_call(ctx,PSO3_ByteSwap16At2And16Alt36_Send,sp+STK_PACKET);ctx->gpr[3]=seq;port_frame_leave(ctx,0x30);
}
/** 8022CB6C PSO3_Battle_AllocSeqIdAndInitPacket (26): send owner/r4/value(r5+7), returning sequence ID. */
void port_Battle_AllocSeqIdAndInitPacket(CPUState* ctx){
    u32 obj=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],sp=port_frame_enter(ctx,0x40);guest_call(ctx,PSO3_Stub_Nop_AC,obj);guest_call(ctx,PSO3_Packet_Init_Thunk,sp+STK_PACKET);u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqId4430);g_w32(ctx,sp+STK_PKT_SEQ,seq);g_w16(ctx,sp+STK_PKT_OWNER,g_u16(ctx,obj+BCLIENT_OWNER_ID));g_w16(ctx,sp+0x1A,a);g_w16(ctx,sp+0x1C,b+7);guest_call(ctx,PSO3_ByteSwap16At2And16Alt11_Send,sp+STK_PACKET);ctx->gpr[3]=seq;port_frame_leave(ctx,0x40);
}
/** 80254810 PSO3_TCardCameraDirector_SetCameraModeViaThunk (13): switch r3 director to mode3 when indices agree. */
void port_TCardCameraDirector_SetCameraModeViaThunk(CPUState* ctx){u32 obj=ctx->gpr[3];if(g_u32(ctx,obj+CAMDIR_MODE_A)==g_u32(ctx,obj+CAMDIR_MODE_B))guest_call(ctx,PSO3_TCardCameraDirector_SetCameraMode,obj,3);}
/** 80257150 PSO3_Battle_IsPlayerSlotLive_ThunkD (21): return live r4 slot's first signed short, otherwise-1. */
void port_Battle_IsPlayerSlotLive_ThunkD(CPUState* ctx){u32 obj=ctx->gpr[3],slot=ctx->gpr[4];if(guest_call(ctx,PSO3_Battle_IsPlayerSlotLive,obj,slot))ctx->gpr[3]=g_s16(ctx,g_u32(ctx,obj+SLOTTBL_ENTRIES+(u32)(s32)(s16)slot*4));else ctx->gpr[3]=0xFFFFFFFF;}
/** 8025C694 PSO3_TCardAIAnalysis_AnalyzeField (23): reset analysis, classify cards and score available targets. */
void port_TCardAIAnalysis_AnalyzeField(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_Object_ClearC,obj+AIA_CLEAR_AREA);guest_call(ctx,PSO3_AICtx_InitFields,obj+AIA_CTX);guest_call(ctx,PSO3_AI_ClassifyFieldCards,obj);if(g_s32(ctx,obj+AIA_FIELD_CARD_COUNT)>0){guest_call(ctx,PSO3_AI_ScoreWeighted_FGH,obj);guest_call(ctx,PSO3_AI_PickTargetsByRarityClassThunk,obj);}}
/** 8025C820 PSO3_AICtx_InitFields (29): reset analysis counters/options at r3+60..A0. */
void port_AICtx_InitFields(CPUState* ctx){
    u32 obj=ctx->gpr[3];
    /* Clear the first four-word array. */
    for(u32 i=0;i<4;i++)g_w32(ctx,obj+AICTX_ARR_A+i*4,0);
    /* Scalars: +0x74 starts at 4, the rest at 0. */
    g_w32(ctx,obj+AICTX_F70,0);g_w32(ctx,obj+AICTX_F74,4);g_w32(ctx,obj+AICTX_F78,0);g_w32(ctx,obj+AICTX_F7C,0);
    /* Clear the second four-word array. */
    for(u32 i=0;i<4;i++)g_w32(ctx,obj+AICTX_ARR_B+i*4,0);
    /* More scalars: +0x98 starts at 1, the rest at 0. */
    g_w32(ctx,obj+AICTX_F90,0);g_w32(ctx,obj+AICTX_F94,0);g_w32(ctx,obj+AICTX_F98,1);g_w32(ctx,obj+AICTX_F9C,0);g_w32(ctx,obj+AICTX_FA0,0);
}
/** 8025FB90 PSO3_TCardAIAnalysis_ShiftTurnFlags (39): advance current flags to previous flags and reset timer. */
void port_TCardAIAnalysis_ShiftTurnFlags(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCardAIAnalysis_ClearFlags3C,obj,AIFLAG_2);if(guest_call(ctx,PSO3_AI_Ctx_HasFlag,obj,AIFLAG_1))guest_call(ctx,PSO3_TCardAIAnalysis_SetFlags3C,obj,AIFLAG_2);guest_call(ctx,PSO3_TCardAIAnalysis_ClearFlags3C,obj,AIFLAG_1);guest_call(ctx,PSO3_TCardAIAnalysis_ClearFlags3C,obj,AIFLAG_8);if(guest_call(ctx,PSO3_AI_Ctx_HasFlag,obj,AIFLAG_4))guest_call(ctx,PSO3_TCardAIAnalysis_SetFlags3C,obj,AIFLAG_8);guest_call(ctx,PSO3_TCardAIAnalysis_ClearFlags3C,obj,AIFLAG_4);guest_call(ctx,PSO3_TCardRuler_PhaseTimerReset_Thunk3,obj+AIA_PHASE_TIMER);}
/** 8026D6C0 PSO3_CardRef_ToDeckCardIdFromTable (41): compare r4/r5 refs descending by signed rank then cost. */
void port_CardRef_ToDeckCardIdFromTable(CPUState* ctx){u32 right=ctx->gpr[5],id=guest_call(ctx,PSO3_CardRef_ToDeckCardId,ctx->gpr[4]);u32 a=guest_call(ctx,PSO3_CardTable_GetRecordById_Thunk_8022C7C0,id);id=guest_call(ctx,PSO3_CardRef_ToDeckCardId,right);u32 b=guest_call(ctx,PSO3_CardTable_GetRecordById_Thunk_8022C7C0,id);s32 av=g_s8(ctx,a+CARDREC_RANK),bv=g_s8(ctx,b+CARDREC_RANK);if(av==bv){av=g_s8(ctx,a+CARDREC_COST);bv=g_s8(ctx,b+CARDREC_COST);}ctx->gpr[3]=av>bv?0xFFFFFFFF:av<bv?1:0;}
/** 80271094 PSO3_TObj_FloatingCardMaterial_SelectModelAndMotion (41): advance model cycle for r4 side0, wrap sentinels. */
void port_TObj_FloatingCardMaterial_SelectModelAndMotion(CPUState* ctx){
    u32 obj=ctx->gpr[3],side=ctx->gpr[4];if(!side)g_w32(ctx,obj+FLOATMAT_STEP,g_u32(ctx,obj+FLOATMAT_STEP)+1);u32 row=g_u32(ctx,obj+FLOATMAT_ROWS)+(g_u32(ctx,obj+FLOATMAT_STEP)<<4)+(side<<3);u32 model=g_u32(ctx,row),motion=g_u32(ctx,row+4);
    if((s32)model<0||(s32)motion<0){g_w32(ctx,obj+FLOATMAT_STEP,0);row=g_u32(ctx,obj+FLOATMAT_ROWS)+(side<<3);model=g_u32(ctx,row);motion=g_u32(ctx,row+4);}
    g_w32(ctx,obj+FLOATMAT_MODEL,guest_call(ctx,PSO3_BinModel_GetEntry_8001B6B0,g_u32(ctx,BINMODEL_TABLE_PTR),model));g_w32(ctx,obj+FLOATMAT_MOTION,guest_call(ctx,PSO3_BinModel_GetMotion,g_u32(ctx,BINMODEL_TABLE_PTR),motion));
}
/** 802810A4 PSO3_AuctionUi_EnsureLayersIfField28 (21): return whether the active child can create auction layers. */
void port_AuctionUi_EnsureLayersIfField28(CPUState* ctx){u32 child=g_u32(ctx,ctx->gpr[3]+AUCTIONUI_ACTIVE_CHILD);ctx->gpr[3]=child&&guest_call(ctx,PSO3_Field28_Bit1_8024F884,child)&&guest_call(ctx,PSO3_AuctionUi_EnsureLayers)?1:0;}
/** 802878C8 PSO3_CardWheel_FindRank (16): return first r3 signed rank index among r4 table entries, otherwise-1. */
/* Linear search of the card list for the wanted rank; -1 when absent. */
void port_CardWheel_FindRank(CPUState* ctx){s32 rank=(s16)ctx->gpr[3],count=(s32)ctx->gpr[4];for(s32 i=0;i<count;i++)if((s16)sc_list_card(ctx,(u32)i)==rank){ctx->gpr[3]=(u32)i;return;}ctx->gpr[3]=0xFFFFFFFF;}
/* BattlePrep fields (named in readability round 3). */
enum {
    ENTRY_LINES = 0x80,   /* first of four 0x21-byte text lines */
    ENTRY_LINE1 = 0xA1,   /* second 0x21-byte text line of the entry slot */
    ENTRY_LINE2 = 0xC2,   /* third 0x21-byte text line of the entry slot */
    ENTRY_LINE3 = 0xE3,   /* fourth 0x21-byte text line of the entry slot */
    ENTRY_ID_A = 0x104,   /* s32 id (-1 = none) passed to BuildSlotText */
    ENTRY_ID_B = 0x108,   /* s32 id (-1 = none) passed to BuildSlotText */
    ENTRYROW_SELECT_FLAG = 0x10C,   /* u32 nonzero: slot is selectable */
};

/** 8028A3C0 PSO3_DeckSlotWidget_Setup (61): build r4 slot's four text fields and apply selectable state. */
void port_DeckSlotWidget_Setup(CPUState* ctx){
    u32 obj=ctx->gpr[3],slot=ctx->gpr[4],enabled=1,sp=port_frame_enter(ctx,0x30),editor=guest_call(ctx,PSO3_GetGlobal4150,obj);
    if(editor&&guest_call(ctx,PSO3_TCDeckEdit_Get5A44,editor)){s32 state=g_s8(ctx,editor+DECK_EDITOR_SLOT_STATE+(slot<<1));if(state>=3&&state<5)enabled=0;}
    u32 record=G_ENTRY_ROW_TABLE+slot*0x110;g_w32(ctx,sp+STK_SLOT_ENABLED,enabled);
    guest_call(ctx,PSO3_Auction_BuildSlotText,obj,record+ENTRY_LINES,record+ENTRY_LINE1,record+ENTRY_LINE2,record+ENTRY_LINE3,g_u32(ctx,record+ENTRY_ID_A),g_u32(ctx,record+ENTRY_ID_B),g_u32(ctx,G_ENTRY_ID_TABLE+(slot<<2)));
    u32 entry=(u32)g_s16(ctx,0x8041E162u+(slot<<2));if(g_u32(ctx,record+ENTRYROW_SELECT_FLAG))guest_call(ctx,PSO3_TWindow_Entry_IsSelectableA,obj,entry,0xFFFFFFFF);else guest_call(ctx,PSO3_TWindow_Entry_IsSelectableB,obj,entry);port_frame_leave(ctx,0x30);
}
/** 8028C8C0 PSO3_GetBattleStats_Thunk4 (47): expose r4/r5 deck card list and count via optional r6/r7 outputs. */
void port_GetBattleStats_Thunk4(CPUState* ctx){
    u32 player=ctx->gpr[4],deck=ctx->gpr[5],out=ctx->gpr[6],count=ctx->gpr[7];if(out)g_w32(ctx,out,0);if(count)g_w32(ctx,count,0);
    /* Player decks come from the battle stats object; higher indices are fixed decks in a static table with 31 cards. */
    if((s32)deck<USER_DECK_FIRST){u32 data=guest_call(ctx,PSO3_GetBattleStats_Thunk3,player,deck);if(data){if(out)g_w32(ctx,out,data+DECKLIST_CARDS);if(count)g_w32(ctx,count,guest_call(ctx,PSO3_List_CountValidCards,data));}}
    else {u32 data=USERDECK_TABLE+(deck-USER_DECK_FIRST)*USERDECK_STRIDE;if(out)g_w32(ctx,out,data+USERDECK_CARDS);if(count)g_w32(ctx,count,USERDECK_CARD_COUNT);ctx->gpr[3]=data;}
}
/** 80290E84 PSO3_TCardDetailPage_State3_FadeInFirstPage (18): advance fade, clamp and enter state1 when exceeded. */
void port_TCardDetailPage_State3_FadeInFirstPage(CPUState* ctx){u32 obj=ctx->gpr[3];set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-0x3B30));set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x3B3C));set_fpr_single(ctx,2,g_f32(ctx,obj+CARDDETAIL_FADE));set_fpr_single(ctx,1,ctx->fpr[2]+ctx->fpr[1]);g_w32(ctx,obj+CARDDETAIL_FADE,lf_f32bits((f32)ctx->fpr[1]));set_fpr_single(ctx,1,g_f32(ctx,obj+CARDDETAIL_FADE));if(!(ctx->fpr[1]<=ctx->fpr[0])){g_w32(ctx,obj+CARDDETAIL_FADE,lf_f32bits((f32)ctx->fpr[0]));guest_call(ctx,PSO3_TCardDetailPage_Set_EC,obj,1);}}
/** 802A17B4 PSO3_CardTable_GetRecordByIdViaThunk4 (9): classify the signed card ID at r3+14. */
void port_CardTable_GetRecordByIdViaThunk4(CPUState* ctx){guest_call(ctx,PSO3_CardTable_GetRecordById_Thunk4,(u32)g_s16(ctx,ctx->gpr[3]+0x14));}
/** 802AC6C4 PSO3_Card_LookupRecordThunk (65): choose highest category5 card, preferring matching active r4 entries. */
void port_Card_LookupRecordThunk(CPUState* ctx){
    u32 obj=ctx->gpr[3],criteria=ctx->gpr[4],best=0,fallback=0;s32 best_rank=-1,fallback_rank=-1;
    for(s32 i=0;i<g_s32(ctx,obj+AI_CARD_COUNT);i++){u32 card=g_u32(ctx,obj+AI_CARDS+(u32)i*4),record=guest_call(ctx,PSO3_CardTable_GetRecordById_Thunk_8022C7C0,(u32)g_s16(ctx,card+CH_CARD_ID));if(g_u8(ctx,record+CARDREC_CATEGORY)!=5)continue;
        s32 value=g_s16(ctx,record+CARDREC_RANK_KIND),hundreds=port_div(value,100),rank=hundreds-port_div(hundreds,10)*10,kind=value-hundreds*100;
        if(rank>fallback_rank){fallback_rank=rank;fallback=card;}
        for(u32 j=0;j<4;j++){u32 entry=criteria+j*0x20;if(g_u32(ctx,entry)&&g_u32(ctx,entry+4)&&g_s32(ctx,entry+0x1C)==kind&&rank>best_rank){best=card;best_rank=rank;}}
    }ctx->gpr[3]=best?best:fallback;
}
/** 802BB6E0 PSO3_CardList_GetEntry88_Thunk9 (13): return entry's signed field4 or-1 for missing entry. */
void port_CardList_GetEntry88_Thunk9(CPUState* ctx){u32 entry=guest_call(ctx,PSO3_CardList_GetEntry88_Thunk);ctx->gpr[3]=entry?(u32)g_s16(ctx,entry+4):0xFFFFFFFF;}
/* TObjCardSetColi fields (named in readability round 3). */
enum {
    CARDSETCOLI_VTABLE = 0x18,   /* vtable pointer reset by the destructor */
};

/** 802BD760 PSO3_TObjCardSetColi_Dtor (47): unregister collision object, release last shared table and destroy base. */
void port_TObjCardSetColi_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+CARDSETCOLI_VTABLE,VTABLE_TObjCardSetColi);if(g_u32(ctx,COLI_TABLE))for(u32 i=0;i<64;i++){u32 table=g_u32(ctx,COLI_TABLE);if(g_u32(ctx,table+i*4)==obj)g_w32(ctx,table+i*4,0);}
        u32 refs=g_u32(ctx,COLI_REFCOUNT)-1;g_w32(ctx,COLI_REFCOUNT,refs);if(!refs&&g_u32(ctx,COLI_TABLE)){guest_call(ctx,PSO3_SysFreeIfNotNull_8002C674,g_u32(ctx,COLI_TABLE));g_w32(ctx,COLI_TABLE,0);}guest_call(ctx,PSO3_TObjFieldBase_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);
    }ctx->gpr[3]=obj;
}
/** 802C587C PSO3_BattleResult_IsPlayerSlotFilled (34): return whether r3 result slot has a player. */
void port_BattleResult_IsPlayerSlotFilled(CPUState* ctx){
    u32 slot=ctx->gpr[3];
    /* With the deck check enabled the result table says; otherwise the client's name must be non-empty (compared with the empty string at r2-0x3630). */
    if(guest_call(ctx,PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled,slot))ctx->gpr[3]=g_s8(ctx,RESULT_TABLE+slot*RESULT_STRIDE+RESULT_FILLED)!=0;
    else {u32 name=guest_call(ctx,PSO3_CardClient_GetField18C,(u32)(s32)(s16)slot);ctx->gpr[3]=name&&guest_call(ctx,SDK_strcmp,name,GUEST_R2-0x3630)?1:0;}
}
/** 802CA3E4 PSO3_ADXF_GetFsizeSct_Thunk (27): return active stream's2048-byte sector count. */
void port_ADXF_GetFsizeSct_Thunk(CPUState* ctx){
    u32 obj=ctx->gpr[3];
    /* Inactive object: 0 sectors. */
    if(!g_u32(ctx,obj+ADXOBJ_ACTIVE)){ctx->gpr[3]=0;return;}
    u32 stream=g_u32(ctx,obj+ADXOBJ_STREAM);
    /* With an open stream the SDK reports the size; otherwise round the table's byte size up to whole sectors. */
    if(stream)guest_call(ctx,SDK_ADXF_GetFsizeSct,stream);else {s32 rounded=(s32)(g_u32(ctx,ADXTBL+g_u32(ctx,obj+ADXOBJ_STREAM_INDEX)*ADXTBL_STRIDE+ADXTBL_SIZE_BYTES)+0x7FF);ctx->gpr[3]=(u32)(rounded/ADX_SECTOR_SIZE);}
}
/** 802E09AC PSO3_TObjNpcHeroScientist_GetModelAux (15): return model auxiliary data for r4 variant0..3. */
void port_TObjNpcHeroScientist_GetModelAux(CPUState* ctx){
    s32 variant=(s32)ctx->gpr[4];
    /* Out-of-range variants fall back to variant 0. */
    if(variant<0||variant>=HERO_VARIANT_COUNT)variant=0;
    guest_call(ctx,PSO3_BinModel_GetEntryAux0C_8001B69C,g_u32(ctx,HERO_MODEL_TABLE),(u32)variant);
}
/** 80306834 PSO3_CardTable_GetRecordById_Thunk4 (25): classify r3 ID as story card type0/1, otherwise-1. */
void port_CardTable_GetRecordById_Thunk4(CPUState* ctx){u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8);s32 kind=record?g_s8(ctx,record+CARDREC_CATEGORY):-1;ctx->gpr[3]=(kind==0||kind==1)?(u32)kind:0xFFFFFFFF;}
/** 8030D2A4 PSO3_CardReward_ShuffleResult (52): swap each signed card ID with a random position in r3 result. */
void port_CardReward_ShuffleResult(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x50);f64 saved30=ctx->fpr[30],saved31=ctx->fpr[31],paired30=ctx->ps1[30],paired31=ctx->ps1[31];set_fpr_single(ctx,31,g_f32(ctx,F32_RAND_SCALE_SHUF));ctx->fpr[30]=read_f64(ctx,F64_INT_BIAS);
    /* For every position pick random index = rand * 2^-15 * count (via int-to-double tricks) and swap the two u16 card IDs. */
    for(s32 i=0;i<g_s32(ctx,obj+SHUF_COUNT);i++){u32 random=guest_call(ctx,SDK_rand),count=g_u32(ctx,obj+SHUF_COUNT);g_w32(ctx,sp+STK_SHUF_RAND_LO,random^SIGN_FLIP);u32 value=g_u16(ctx,obj+(u32)i*2);g_w32(ctx,sp+STK_SHUF_RAND_HI,CONV_EXP_HI);ctx->fpr[0]=read_f64(ctx,sp+STK_SHUF_RAND_HI);g_w32(ctx,sp+STK_SHUF_COUNT_LO,count^SIGN_FLIP);set_fpr_single(ctx,1,ctx->fpr[0]-ctx->fpr[30]);g_w32(ctx,sp+STK_SHUF_COUNT_HI,CONV_EXP_HI);ctx->fpr[0]=read_f64(ctx,sp+STK_SHUF_COUNT_HI);set_fpr_single(ctx,1,ctx->fpr[31]*ctx->fpr[1]);set_fpr_single(ctx,0,ctx->fpr[0]-ctx->fpr[30]);set_fpr_single(ctx,0,ctx->fpr[0]*ctx->fpr[1]);lf_fctiw(ctx,0,0,1);stored4b(ctx,sp+STK_SHUF_INDEX_HI,0);u32 index=g_u32(ctx,sp+STK_SHUF_INDEX_LO)<<1;g_w16(ctx,obj+(u32)i*2,g_u16(ctx,obj+index));g_w16(ctx,obj+index,value);ctx->gpr[3]=index;}
    restore4b(ctx,31,saved31,paired31);restore4b(ctx,30,saved30,paired30);port_frame_leave(ctx,0x50);
}
/** 80316238 PSO3_Battle_RequestTurnSeed (54): return current seed sequence, sending one new request when needed. */
void port_Battle_RequestTurnSeed(CPUState* ctx){
    /* Offline: just return the current sequence. Request already sent: return it and reset the state. */
    u32 sp=port_frame_enter(ctx,0x20);if(!g_u32(ctx,SEED_NET_HANDLE)){ctx->gpr[3]=g_u32(ctx,SEED_SEQUENCE);port_frame_leave(ctx,0x20);return;}
    if(g_u32(ctx,SEED_PENDING)){ctx->gpr[3]=g_u32(ctx,SEED_SEQUENCE);g_w32(ctx,SEED_STATE,0);port_frame_leave(ctx,0x20);return;}
    /* New request: mark state 3, clear reply bookkeeping and build a random 32-bit seed from rand() * 2^-15 * 2^32. */
    g_w32(ctx,SEED_STATE,3);g_w32(ctx,SEED_CLEAR_A,0);g_w32(ctx,SEED_CLEAR_B,0);u32 random=guest_call(ctx,SDK_rand);g_w32(ctx,sp+STK_SEED_DBL_LO,random^SIGN_FLIP);ctx->fpr[3]=read_f64(ctx,F64_INT_BIAS_SEED);g_w32(ctx,sp+STK_SEED_DBL_HI,CONV_EXP_HI);set_fpr_single(ctx,1,g_f32(ctx,F32_RAND_SCALE_SEED));ctx->fpr[2]=read_f64(ctx,sp+STK_SEED_DBL_HI);set_fpr_single(ctx,0,g_f32(ctx,F32_2_POW_32));set_fpr_single(ctx,2,ctx->fpr[2]-ctx->fpr[3]);set_fpr_single(ctx,1,ctx->fpr[1]*ctx->fpr[2]);set_fpr_single(ctx,1,ctx->fpr[0]*ctx->fpr[1]);u32 seed=guest_call(ctx,SDK___cvt_fp2unsigned);
    /* Bump the sequence, store the seed and send {flag 1, sequence, 0, seed}; remember a request is pending. */
    u32 sequence=g_u32(ctx,SEED_SEQUENCE)+1;g_w32(ctx,SEED_VALUE,seed);g_w32(ctx,sp+STK_SEED_VALUE,seed);g_w32(ctx,SEED_SEQUENCE,sequence);g_w8(ctx,sp+STK_SEED_FLAG,1);g_w32(ctx,sp+STK_SEED_SEQ,sequence);g_w32(ctx,sp+STK_SEED_ZERO,0);guest_call(ctx,PSO3_ByteSwap16At2And32Alt35,g_u32(ctx,SEED_NET_HANDLE),sp+STK_SEED_PKT);ctx->gpr[3]=g_u32(ctx,SEED_SEQUENCE);g_w32(ctx,SEED_PENDING,1);port_frame_leave(ctx,0x20);
}
