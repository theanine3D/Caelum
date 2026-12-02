/* Battle batch7a: player battle records, targeting and object lifecycles.
 * PAL guest-memory implementation shared by all source-disc regions. */
#include "port.h"
#include "leafops.h"
#define SD7A(x) (0x80581F20u+(u32)(s32)(x))
enum { VTABLE7A=0x18, BCTX_PLAYER7A=4, BCTX_STATE7A=8, BCTX_NAME7A=0xC,
       BCTX_RATING7A=0x24, BCTX_CLASS7A=0x28, BCTX_EXTRA7A=0x2C,
       BCTX_NAME_END7A=0x23 /* last byte of the 0x17-char name field: forced to 0 */ };
/* Offsets inside a player identity record (source of name/rating/class). */
enum { IDENT_RATING=0x364, IDENT_NAME=0x370, IDENT_CLASS=0x388, IDENT_EXTRA=0x3A4 };
/* Object fields (same names as other port files). */
enum { PLAYER_EQUIP_SLOTS=0xD04, NET_OWN_ID_RECORD=0x3900 /* 8-byte id record */,
       ADSCROLL_CHILD=0x40, ADSCROLL_TEXT_MODE=0x44, GAMEDATA_SUBOBJ=0x4B0 };
enum { BCTX_NAME_MAX=0x17 /* strncpy length for the record name */ };
static void set_fpr(CPUState* c,unsigned r,float v){c->fpr[r]=v;c->ps1[r]=v;}
static double read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
static void destroy_base7a(CPUState* c,u32 obj,u32 flag,u32 base,u32 freefn){
    guest_call(c,base,obj,0);
    if((s16)flag>0)guest_call(c,freefn,obj);
}

/* TLockOnCursor fields (named in readability round 3). */
enum {
    TINFO_REC_C = 0xC,   /* sub-record (card id list), constructed with TMainCursor_Color_Ctor */
    TINFO_REC_14 = 0x14,   /* sub-record (card id list), constructed with TMainCursor_Color_Ctor */
};

/** 8009D7CC PSO3_TLockOnCursor_TargetInfo_Ctor (19 instructions): construct r3 target info and its reference/colors, then initialize; return object. */
void port_TLockOnCursor_TargetInfo_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3];
    guest_call(ctx,PSO3_Object_ProcessD,obj+8);guest_call(ctx,PSO3_TMainCursor_Color_Ctor,obj+TINFO_REC_C);
    guest_call(ctx,PSO3_TMainCursor_Color_Ctor,obj+TINFO_REC_14);guest_call(ctx,PSO3_TLockOnCursor_TargetInfo_Init,obj);ctx->gpr[3]=obj;
}

/** 8009D79C PSO3_TLockOnCursor_TargetRef_Ctor (12 instructions): initialize r3 target reference; return object. */
void port_TLockOnCursor_TargetRef_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TLockOnCursor_TargetRef_Init,obj);ctx->gpr[3]=obj;
}

/** 8009D5A4 PSO3_TLockOnCursor_TargetInfo_Dtor (26 instructions): destroy r3 target info members in reverse order; r4 signed deletion flag; return object. */
void port_TLockOnCursor_TargetInfo_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){guest_call(ctx,PSO3_TMainCursor_List_Dtor,obj+TINFO_REC_14,-1);guest_call(ctx,PSO3_TMainCursor_List_Dtor,obj+TINFO_REC_C,-1);
        guest_call(ctx,PSO3_SysFree_ThunkAC,obj+8,-1);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}
    ctx->gpr[3]=obj;
}

/** 80072500 PSO3_TItemAddTPEffect_Dtor (22 instructions): destroy r3 item effect via item base; r4 signed deletion flag; return object. */
void port_TItemAddTPEffect_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+VTABLE7A,G_VTABLE_TITEMADDTPEFFECT);destroy_base7a(ctx,obj,flag,PSO3_TItemObject_Dtor,PSO3_Heap58B0_Free);}
    ctx->gpr[3]=obj;
}

/** 80071848 PSO3_TItemHealEffect_Dtor (22 instructions): destroy r3 item effect via item base; r4 signed deletion flag; return object. */
void port_TItemHealEffect_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+VTABLE7A,G_VTABLE_TITEMHEALEFFECT);destroy_base7a(ctx,obj,flag,PSO3_TItemObject_Dtor,PSO3_Heap58B0_Free);}
    ctx->gpr[3]=obj;
}

/** 8005FD9C PSO3_TObjFieldBase_GetItemSlot1 (10 instructions): return item slot1 of r3 field object. */
void port_TObjFieldBase_GetItemSlot1(CPUState* ctx){

    guest_call(ctx,PSO3_ItemSlots_Get,ctx->gpr[3]+PLAYER_EQUIP_SLOTS,1);
}

/** 80053B30 PSO3_FieldObj_GetPosById (35 instructions): fill r3 output pair from each registry object matching r4 ID; last match wins; no output on miss. */
void port_FieldObj_GetPosById(CPUState* ctx){

    u32 out=ctx->gpr[3],id=ctx->gpr[4];s32 count=(s32)guest_call(ctx,PSO3_FieldObjRegistry_CountLow);
    for(s32 i=0;i<count;i++){
        u32 obj=guest_call(ctx,PSO3_FieldObjRegistry_At,(u32)i);if(!obj)continue;
        if((guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,obj)&0xFFFF)!=id)continue;
        u32 callback=g_u32(ctx,g_u32(ctx,obj+VTABLE7A)+0x40);ctx->gpr[12]=callback;
        g_w32(ctx,out,guest_call(ctx,callback,obj));g_w32(ctx,out+4,guest_call(ctx,PSO3_Object_GetSigned88c,obj));
    }
}

/** 80029988 PSO3_GameData_CopyCharacterName (21 instructions): copy identity r3 into current game character record and track that record globally. */
void port_GameData_CopyCharacterName(CPUState* ctx){

    u32 identity=ctx->gpr[3];g_w32(ctx,SD7A(-0x5D40),0);
    u32 data=guest_call(ctx,PSO3_GetCurrentGameData);
    if(data){u32 name=data+GAMEDATA_SUBOBJ;if(name){guest_call(ctx,PSO3_CopyCharacterName,name,identity);g_w32(ctx,SD7A(-0x5D40),name);}}
}

/* CopyCharacterName fields (named in readability round 3). */
enum {
    IDENT_NAME_SECTION = 0x31,   /* u8 section id, relative to the name (identity+0x3A1) */
    IDENT_NAME_CLASS = 0x30,   /* u8 character class, relative to the name (identity+0x3A0) */
};

/** 800298C4 PSO3_CopyCharacterName (40 instructions): copy identity r4 name/class/language into r3 character record; copy online identity bytes when present. */
void port_CopyCharacterName(CPUState* ctx){

    enum { NAME=8, NAME_END=0x1F, FLAGS=0x8C, LANGUAGE=0x8D, CLASS=0x8E, SECTION=0x8F };
    u32 record=ctx->gpr[3],identity=guest_call(ctx,PSO3_GetCurrentIdentity_8011B56C,ctx->gpr[4]);
    if(!identity||!(identity+IDENT_NAME))return;
    u32 name=identity+IDENT_NAME;
    g_w8(ctx,record+FLAGS,g_u8(ctx,record+FLAGS)|1);guest_call(ctx,SDK_strncpy,record+NAME,name,0x17);
    g_w8(ctx,record+NAME_END,0);g_w8(ctx,record+SECTION,g_u8(ctx,name+IDENT_NAME_SECTION));
    g_w8(ctx,record+CLASS,g_u8(ctx,name+IDENT_NAME_CLASS));g_w8(ctx,record+LANGUAGE,g_u32(ctx,SD7A(-0x5A04)));
    u32 online=g_u32(ctx,SD7A(-0x59B0));if(online&&g_u32(ctx,online+0x3904))guest_call(ctx,PSO3_Copy8Bytes,record,online+NET_OWN_ID_RECORD);
}

/** 800ED038 PSO3_TObjPlayer_Return3E6_Thunk2 (19 instructions): clamp signed r4 action count to zero unless in r3 player range, then store at+14. */
void port_TObjPlayer_Return3E6_Thunk2(CPUState* ctx){

    u32 obj=ctx->gpr[3],count=ctx->gpr[4];
    if((s16)count<0)count=0;
    else if((s32)(s16)count>(s32)guest_call(ctx,PSO3_TObjPlayer_Return3E6,obj))count=0;
    g_w16(ctx,obj+0x14,count);
}

/** 802F1510 PSO3_Object_ComputeScaledCount (22 instructions): return f1 scaled virtual count from r3 child+90; preserve original conversion stack words. */
void port_Object_ComputeScaledCount(CPUState* ctx){

    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x10),child=g_u32(ctx,obj+0x90);
    u32 callback=g_u32(ctx,g_u32(ctx,child)+0x14);ctx->gpr[12]=callback;
    u32 count=guest_call(ctx,callback,child)&0xFFFFFFF0u;
    g_w32(ctx,sp+8,0x43300000);g_w32(ctx,sp+0xC,count);
    float converted=(float)(read_f64(ctx,sp+8)-read_f64(ctx,G_F64_U32_BIAS_BFD0));
    set_fpr(ctx,1,(float)(converted/g_f32(ctx,GUEST_R2-0x3080)));
    port_frame_leave(ctx,0x10);
}

/** 802EA948 PSO3_PlayerBattleCtx_Init (24 instructions): initialize r3 player battle record for slot r4; return object. */
void port_PlayerBattleCtx_Init(CPUState* ctx){

    u32 obj=ctx->gpr[3],slot=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    g_w32(ctx,obj,0);g_w32(ctx,obj+BCTX_PLAYER7A,slot);g_w32(ctx,sp+8,0xFFFFFFFF);
    guest_call(ctx,PSO3_PlayerBattleCtx_Set,obj,0,0,0,0,0,0,0xFFFFFFFF);port_frame_leave(ctx,0x20);ctx->gpr[3]=obj;
}

/** 802EA5C4 PSO3_PlayerBattleCtx_Set (28 instructions): set r3 record name r4/rating r5/state r6/class stack arg9; clear extra field. */
void port_PlayerBattleCtx_Set(CPUState* ctx){

    u32 obj=ctx->gpr[3],name=ctx->gpr[4],rating=ctx->gpr[5],state=ctx->gpr[6];
    u32 classId=g_u32(ctx,ctx->gpr[1]+8);
    if(name){guest_call(ctx,SDK_strncpy,obj+BCTX_NAME7A,name,BCTX_NAME_MAX);g_w8(ctx,obj+BCTX_NAME_END7A,0);}
    else g_w8(ctx,obj+BCTX_NAME7A,0);
    g_w32(ctx,obj+BCTX_RATING7A,rating);g_w32(ctx,obj+BCTX_STATE7A,state);
    g_w32(ctx,obj+BCTX_CLASS7A,classId);g_w32(ctx,obj+BCTX_EXTRA7A,0);
}

/** 802EA540 PSO3_PlayerBattleCtx_FillFromIdentity (33 instructions): fill r3 record from optional identity r4 and state r5; null identity clears fields. */
void port_PlayerBattleCtx_FillFromIdentity(CPUState* ctx){

    u32 obj=ctx->gpr[3],identity=ctx->gpr[4],state=ctx->gpr[5];
    if(identity){
        guest_call(ctx,SDK_strncpy,obj+BCTX_NAME7A,identity+IDENT_NAME,BCTX_NAME_MAX);g_w8(ctx,obj+BCTX_NAME_END7A,0);
        g_w32(ctx,obj+BCTX_RATING7A,g_u32(ctx,identity+IDENT_RATING));g_w32(ctx,obj+BCTX_STATE7A,state);
        g_w32(ctx,obj+BCTX_CLASS7A,g_u32(ctx,identity+IDENT_CLASS));g_w32(ctx,obj+BCTX_EXTRA7A,g_u32(ctx,identity+IDENT_EXTRA));
    }else{
        g_w8(ctx,obj+BCTX_NAME7A,0);g_w32(ctx,obj+BCTX_RATING7A,0);g_w32(ctx,obj+BCTX_STATE7A,0);
        g_w32(ctx,obj+BCTX_CLASS7A,0);g_w32(ctx,obj+BCTX_EXTRA7A,0);
    }
}

/** 802EA340 PSO3_PlayerBattleCtx_Create (25 instructions): get or allocate the battle record for player slot r3; return record or null. */
void port_PlayerBattleCtx_Create(CPUState* ctx){

    const u32 table=G_PLAYER_BATTLE_CTX_ARRAY;u32 slot=ctx->gpr[3],obj=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle);
    if(!obj){obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0x30);if(obj)obj=guest_call(ctx,PSO3_PlayerBattleCtx_Init,obj,slot);g_w32(ctx,table+slot*4,obj);}
    ctx->gpr[3]=obj;
}

/** 802C50F8 PSO3_BattlePrep_CheckTeamBalanceThunk (21 instructions): return true only when enabled deck check and global flag require failed team balance. */
void port_BattlePrep_CheckTeamBalanceThunk(CPUState* ctx){

    u32 blocked=0;if(guest_call(ctx,PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled)&&guest_call(ctx,PSO3_Global_Get4080Bit0)&&!guest_call(ctx,PSO3_BattlePrep_CheckTeamBalance))blocked=1;
    ctx->gpr[3]=blocked;
}

/** 802AAE68 PSO3_RuleFlags_Test_Thunk (22 instructions): return whether player r3 has rule flag4 or8; preserve short circuit. */
void port_RuleFlags_Test_Thunk(CPUState* ctx){

    u32 player=ctx->gpr[3];u32 yes=guest_call(ctx,PSO3_RuleFlags_Test,player,4)!=0;
    if(!yes)yes=guest_call(ctx,PSO3_RuleFlags_Test,player,8)!=0;ctx->gpr[3]=yes;
}

/** 8025C800 PSO3_Rand_ShuffledIndices_Thunk (8 instructions): forward original arguments to shuffled-index RNG helper; return result. */
void port_Rand_ShuffledIndices_Thunk(CPUState* ctx){

    guest_call(ctx,PSO3_Rand_ShuffledIndices);
}

/** 8022AB88 PSO3_Battle_SendLocalRating (26 instructions): send local rating packet when in card battle with valid slot and battle stats. */
void port_Battle_SendLocalRating(CPUState* ctx){

    u32 sp=port_frame_enter(ctx,0x20);
    if(guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)&&!guest_call(ctx,PSO3_IsSlotIndexInvalid)){
        u32 stats=guest_call(ctx,PSO3_GetBattleStats,0);
        if(stats){guest_call(ctx,PSO3_GetGlobalByte6CC8_ThunkH,sp+8);g_w32(ctx,sp+0x10,guest_call(ctx,PSO3_WinRating_Get_Thunk,stats));guest_call(ctx,PSO3_Net_SendPacketTraced_Thunk5,sp+8);}
    }
    port_frame_leave(ctx,0x20);
}

/** 8022AB40 PSO3_PlayerBattleCtx_GetIfNotInBattle_ThunkA (18 instructions): decode rating packet r3, find its signed player slot and update the record if available. */
void port_PlayerBattleCtx_GetIfNotInBattle_ThunkA(CPUState* ctx){

    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And32Alt44,packet);
    u32 obj=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,(u32)g_s8(ctx,packet+5));
    if(obj)guest_call(ctx,PSO3_Object_Set24,obj,g_u32(ctx,packet+8));
}

/** 8022A630 PSO3_Battle_ResetPlayerData (31 instructions): reset four card-state records, global battle data and optional local rating. */
void port_Battle_ResetPlayerData(CPUState* ctx){

    const u32 players=G_PLAYER_TABLE;
    for(u32 i=0;i<4;i++){u32 obj=g_u32(ctx,players+i*4);if(obj)guest_call(ctx,PSO3_CardState_ResetAndZeroAlt,obj);}
    guest_call(ctx,PSO3_Mem_ZeroThunkN,G_MAP_SPOT_COORDS);guest_call(ctx,PSO3_Global_Set4418_40);g_w32(ctx,SD7A(-0x43FC),0);
    if(guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C))guest_call(ctx,PSO3_Identity_UpdateRatingField);
}

/** 802271D8 PSO3_CardModule_ModTexVariant1_Start (27 instructions): start variant1 card texture module and its text manager only when not already active. */
void port_CardModule_ModTexVariant1_Start(CPUState* ctx){

    if(g_u32(ctx,SD7A(-0x4488)))return;
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x15C);
    if(obj)obj=guest_call(ctx,PSO3_TCardModTex_Ctor,obj,g_u32(ctx,SD7A(-0x5044)),1);
    if(obj){float value=g_f32(ctx,GUEST_R2-0x4208);for(unsigned i=1;i<=4;i++)set_fpr(ctx,i,value);guest_call(ctx,PSO3_Object_Store4Floats,obj);}
    guest_call(ctx,PSO3_TCardTextMan_Create);
}

/* TCardAeLayer fields (named in readability round 3). */
enum {
    TCARDAE_CLIP_PLAYER = 0x1C,   /* embedded TAeAnimClipPlayer (its vtable is the word at +0x1C) */
};

/** 80221644 PSO3_TCardAeLayer_Ctor (28 instructions): construct r3 card AE layer with parent r4 and clip arguments r5/r6/r7; return object. */
void port_TCardAeLayer_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3],clip=ctx->gpr[5],a=ctx->gpr[6],b=ctx->gpr[7];
    guest_call(ctx,PSO3_TObject_Ctor_80134A60);guest_call(ctx,PSO3_TAeAnimClipPlayer_Ctor2_8024F838,obj+TCARDAE_CLIP_PLAYER,clip,a,b,0);
    g_w32(ctx,obj+VTABLE7A,VTABLE_TCardAeLayer);g_w32(ctx,obj+TCARDAE_CLIP_PLAYER,0x8047832C);g_w32(ctx,obj,g_u32(ctx,SD7A(-0x6D84)));
    ctx->gpr[3]=obj;
}

/** 802215D4 PSO3_TCardAeLayer_Dtor (28 instructions): destroy r3 card AE clip then base; r4 signed deletion flag; return object. */
void port_TCardAeLayer_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+VTABLE7A,VTABLE_TCardAeLayer);g_w32(ctx,obj+TCARDAE_CLIP_PLAYER,0x8047832C);
        guest_call(ctx,PSO3_TAeAnimClipPlayer_Dtor,obj+TCARDAE_CLIP_PLAYER,0);destroy_base7a(ctx,obj,flag,PSO3_TObject_Dtor,PSO3_Heap_Free);}
    ctx->gpr[3]=obj;
}

/* TEnvMapOverlay fields (named in readability round 3). */
enum {
    ENVMAPOVERLAY_VTABLE = 0x24,   /* vtable pointer reset by the destructor */
};

/** 801DEEB4 PSO3_TEnvMapOverlay_Dtor (18 instructions): reset r3 overlay vtable and optionally free it under signed r4 flag; return object. */
void port_TEnvMapOverlay_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+ENVMAPOVERLAY_VTABLE,G_TENVMAPOVERLAY_VTABLE);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}ctx->gpr[3]=obj;
}

/** 801DB054 PSO3_FieldObjTargetCheck_26 (10 instructions): return boolean validity of original field-target arguments. */
void port_FieldObjTargetCheck_26(CPUState* ctx){

    ctx->gpr[3]=guest_call(ctx,PSO3_SubCmd_ValidateFieldObjTarget)!=0;
}

/** 801DA9FC PSO3_FieldObjTargetCheck_15 (10 instructions): return boolean validity of original field-target arguments. */
void port_FieldObjTargetCheck_15(CPUState* ctx){

    ctx->gpr[3]=guest_call(ctx,PSO3_SubCmd_ValidateFieldObjTarget)!=0;
}

/** 801B3308 PSO3_TAdScrollWinGC_Dtor (29 instructions): mark r3 advertisement child for deletion and destroy base; r4 signed deletion flag; return object. */
void port_TAdScrollWinGC_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+VTABLE7A,VTABLE_TAdScrollWinGC);u32 child=g_u32(ctx,obj+ADSCROLL_CHILD);
        if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,obj+ADSCROLL_CHILD,0);}destroy_base7a(ctx,obj,flag,PSO3_TObject_Dtor,PSO3_Heap_Free);}
    ctx->gpr[3]=obj;
}

/** 801B30C0 PSO3_TAdScrollWinGC_GetResultCode (32 instructions): return advertisement state result; state0 still queries link status before returning zero. */
void port_TAdScrollWinGC_GetResultCode(CPUState* ctx){

    s32 state=g_s32(ctx,ctx->gpr[3]+ADSCROLL_TEXT_MODE);u32 result=0;
    if(state==0)guest_call(ctx,PSO3_Net_IsLinkStateUsable,4);
    else if(state==1)result=0xA;else if(state==2)result=0xFFFFFFFF;else if(state==4)result=0x21;
    ctx->gpr[3]=result;
}

/* SysState fields (named in readability round 3). */
enum {
    TIMESET_WIN_STATE = 0x64,   /* s32 countdown/state; set to 7 when a sub-window closes, <=0 = idle */
};

/** 801A68EC PSO3_SysState_ApplyAndRequestScene (20 instructions): when r3 system state is ready, apply settings for mode0 or request scene for other modes. */
void port_SysState_ApplyAndRequestScene(CPUState* ctx){

    u32 obj=ctx->gpr[3];if(g_s32(ctx,obj+TIMESET_WIN_STATE)<=0){
        if(g_s32(ctx,obj+0x60)==0)guest_call(ctx,PSO3_SysState_ApplyLanguageAndAudio,obj);else guest_call(ctx,PSO3_Scene_Request_Thunk6,obj);
    }
}
