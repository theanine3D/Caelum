/* Battle batch8b: motion pools, status packets, traces and UI lifecycle.
 * PAL guest-memory code shared by all source-disc regions. */
#include "port.h"
#define SD8B(x) (0x80581F20u+(u32)(s32)(x))
enum { VTABLE8B=0x18, CHILD8B=0x1C, EQUIPMENT_OWNER8B=0xF0 };
/* TCardAeFrameAnim: first of the clip slots cleared by the destructor (same name as sys/obj_enemy_base.c). */
enum { AEANIM_CLIP_A=0x20 };
/* Guest globals addressed relative to SD8B (r13 small-data base 0x80581F20). */
#define G_MOTION_POOL_FIELD   SD8B(-19984)  /* field motion pool (1 MiB) handle */
#define G_MOTION_POOL_BATTLE  SD8B(-15320)  /* battle motion pool (192 KiB) handle */
#define G_PARENT_TASK         SD8B(-0x5054) /* global parent task passed to object constructors */
#define G_DRAW_TASK_B         SD8B(-0x5040) /* second draw-line task (flag 0x10 cleared on dtor) */
#define G_DRAW_TASK_C         SD8B(-0x5068) /* third draw-line task (flag 0x10 cleared on dtor) */
#define G_MCSELECT_ACTIVE     SD8B(-0x3B68) /* memory-card selector global, cleared on dtor */
#define G_FIELDOBJ_COUNT      SD8B(-0x56E0) /* field-object registry entry count */
#define G_SEAT_INDEX          SD8B(-0x5BB8) /* seat whose game data the turn-start packet updates */
/* Field-object registry. */
#define FIELDOBJ_REGISTRY     G_FIELD_REGISTRY   /* 396 u32 slots */
/* Card event record arrays (stride 0x1C). */
enum { EVT_STRIDE=0x1C, EVT_COUNT_THUNK3=30 };
/* Sub0D (status clear) packet layout in the stack frame. */
enum { SUB0D_PLAYER_SLOT=0x12, SUB0D_COND_A=0x14, SUB0D_COND_B=0x18 };
/* TAttackTrace8 object fields. */
enum { TRACE_ENDPOINT_A=0x120, TRACE_ENDPOINT_B=0x124 };
/* Turn-state game data. */
enum { GAMEDATA_TURN_STATE=0x1164, TURNSTATE_NAME=0xD8, TURNSTATE_NAME_LEN=0xC,
       PACKET_NUMBER=4, PACKET_NAME=8 };

static void destroy8b(CPUState* c,u32 obj,u32 flag,u32 base){
    guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,PSO3_Heap_Free,obj);
}

/** 801BBCD8 PSO3_TCardAeFrameAnim_Dtor (33 instructions): clear eight r3 frame-animation slots before base destruction; r4 signed deletion flag; return object. */
void port_TCardAeFrameAnim_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE8B,G_TCARDAEFRAMEANIM_VTABLE);
        for(u32 i=0;i<8;i++)g_w32(ctx,obj+AEANIM_CLIP_A+i*4,0);g_w32(ctx,obj+CHILD8B,0);destroy8b(ctx,obj,flag,PSO3_TObject_Dtor);}
    ctx->gpr[3]=obj;
}

/** 801955EC PSO3_PlyMotionPool_Field_Alloc (10 instructions): allocate the fixed-size motion pool and store global handle; return allocation. */
void port_PlyMotionPool_Field_Alloc(CPUState* ctx){

    u32 pool=guest_call(ctx,PSO3_OperatorNew_800A5494,0x100000);g_w32(ctx,G_MOTION_POOL_FIELD,pool);
}

/** 801955B8 PSO3_PlyMotionPool_Field_Free (13 instructions): free global motion pool if present and clear handle. */
void port_PlyMotionPool_Field_Free(CPUState* ctx){

    u32 pool=g_u32(ctx,G_MOTION_POOL_FIELD);ctx->gpr[3]=pool;
    if(pool){guest_call(ctx,PSO3_OperatorDelete_800A546C,pool);g_w32(ctx,G_MOTION_POOL_FIELD,0);}
}

/** 802ED4E0 PSO3_PlyMotionPool_Battle_Alloc (10 instructions): allocate the fixed-size motion pool and store global handle; return allocation. */
void port_PlyMotionPool_Battle_Alloc(CPUState* ctx){

    u32 pool=guest_call(ctx,PSO3_OperatorNew_800A5494,0x30000);g_w32(ctx,G_MOTION_POOL_BATTLE,pool);
}

/** 802ED4AC PSO3_PlyMotionPool_Battle_Free (13 instructions): free global motion pool if present and clear handle. */
void port_PlyMotionPool_Battle_Free(CPUState* ctx){

    u32 pool=g_u32(ctx,G_MOTION_POOL_BATTLE);ctx->gpr[3]=pool;
    if(pool){guest_call(ctx,PSO3_OperatorDelete_800A546C,pool);g_w32(ctx,G_MOTION_POOL_BATTLE,0);}
}

/** 80193714 PSO3_ClearCardEventData_Thunk3 (19 instructions): clear30 event records starting at r3+4, stride1C, in original order. */
void port_ClearCardEventData_Thunk3(CPUState* ctx){

    u32 base=ctx->gpr[3];for(u32 i=0;i<EVT_COUNT_THUNK3;i++)guest_call(ctx,PSO3_ClearCardEventData_Thunk,base+4+i*EVT_STRIDE);
}

/** 8010C1A4 PSO3_AddCard (11 instructions): add card bit r3 to the global card-bit array; return helper result. */
void port_AddCard(CPUState* ctx){

    guest_call(ctx,PSO3_CardBit_Set,G_CARD_COLL_BUFFER,ctx->gpr[3]);
}

/** 800F9798 PSO3_Card_FreeBlocks (30 instructions): query free-card outputs for signed slot r3; return second SDK output on success,0 on error,-251 for slot>=2. */
void port_Card_FreeBlocks(CPUState* ctx){

    s32 slot=(s32)ctx->gpr[3];u32 sp=port_frame_enter(ctx,0x10);
    if(slot>=2)ctx->gpr[3]=(u32)-251;
    else{u32 status=guest_call(ctx,SDK_CARDFreeBlocks,(u32)slot,sp+0xC,sp+8);ctx->gpr[3]=status==0?g_u32(ctx,sp+8):0;}
    port_frame_leave(ctx,0x10);
}

/** 800EEB28 PSO3_ClearCardEventData_Thunk4 (19 instructions): clear two consecutive r3 event records of stride1C; return original base. */
void port_ClearCardEventData_Thunk4(CPUState* ctx){

    u32 base=ctx->gpr[3];for(u32 i=0;i<2;i++)guest_call(ctx,PSO3_ClearCardEventData_Thunk,base+i*EVT_STRIDE);ctx->gpr[3]=base;
}

/** 800EEAD0 PSO3_ClearCardEventData_Thunk5 (17 instructions): initialize r3 two event records and floating-vector fields; return object. */
void port_ClearCardEventData_Thunk5(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_ClearCardEventData_Thunk4,obj+0x50);guest_call(ctx,PSO3_Struct_ClearAndInitFloats,obj+0xAC);
    guest_call(ctx,PSO3_Struct_Init1Float,obj+0xC0);ctx->gpr[3]=obj;
}

/** 800CF2C8 PSO3_TObjPlayer_SendSub0D_StatusClear (21 instructions): send status-clear subcommand0D for player r3 using condition pair r4. */
void port_TObjPlayer_SendSub0D_StatusClear(CPUState* ctx){

    u32 player=ctx->gpr[3],pair=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_TObjPlayer_InitSub0D,sp+8);
    g_w16(ctx,sp+0xA,guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,player));guest_call(ctx,PSO3_TObjPlayer_CopyPair,sp+0xC,pair);
    guest_call(ctx,PSO3_TObjPlayer_SendSub0D_Inner,sp+8);port_frame_leave(ctx,0x20);
}

/** 800CF18C PSO3_TObjPlayer_Sub6x0D_RemoveCondition (31 instructions): copy/decode/validate subcommand0D packet r3 and clear the addressed player buff group when found. */
void port_TObjPlayer_Sub6x0D_RemoveCondition(CPUState* ctx){

    u32 packet=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_TObjPlayer_InitSub0D,sp+0x10);
    guest_call(ctx,PSO3_TObjPlayer_Sub0D_Copy,sp+0x10,packet);guest_call(ctx,PSO3_TObjPlayer_ByteSwapSub0D,sp+0x10);
    if(guest_call(ctx,PSO3_FieldObjTargetCheck_02,sp+0x10)){
        u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u16(ctx,sp+SUB0D_PLAYER_SLOT));if(player){
            u32 first=g_u32(ctx,sp+SUB0D_COND_A),second=g_u32(ctx,sp+SUB0D_COND_B);g_w32(ctx,sp+8,first);g_w32(ctx,sp+0xC,second);
            guest_call(ctx,PSO3_TObjPlayer_ClearBuffGroup,player,sp+8,first);}}
    port_frame_leave(ctx,0x30);
}

/** 800C63C0 PSO3_TObj_FloatingCardMaterial_Hero_Create (19 instructions): create hero floating-card material from descriptor r3 under global parent; return object. */
void port_TObj_FloatingCardMaterial_Hero_Create(CPUState* ctx){

    u32 descriptor=ctx->gpr[3],obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xD4);
    if(obj)obj=guest_call(ctx,PSO3_TObj_FloatingCardMaterial_Hero_Ctor,obj,g_u32(ctx,G_PARENT_TASK),descriptor);ctx->gpr[3]=obj;
}

/** 800BDC6C PSO3_TObjMapCsn_Dtor (29 instructions): remove r3 map object from global owner registry then destroy base; r4 deletion flag; return object. */
void port_TObjMapCsn_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE8B,VTABLE_TObjMapCsn);
        if(guest_call(ctx,PSO3_GetGlobal58B8)){u32 registry=guest_call(ctx,PSO3_GetGlobal58B8);guest_call(ctx,PSO3_Array200_RemoveByLookup,registry,obj);}
        destroy8b(ctx,obj,flag,PSO3_TObjFieldBase_Dtor);}
    ctx->gpr[3]=obj;
}

/** 800BDC18 PSO3_TObjMapCsn_Create (21 instructions): allocate map object using descriptor r3 and current owner registry; return object. */
void port_TObjMapCsn_Create(CPUState* ctx){

    u32 descriptor=ctx->gpr[3],obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x254);
    if(obj){u32 owner=guest_call(ctx,PSO3_GetGlobal58B8);obj=guest_call(ctx,PSO3_TObjMapCsn_Ctor,obj,owner,descriptor);}ctx->gpr[3]=obj;
}

/** 800B996C PSO3_TObjCardCityMapWarp_CreateVariant0 (20 instructions): create city warp from descriptor r3 using fixed variant and global parent; return object. */
void port_TObjCardCityMapWarp_CreateVariant0(CPUState* ctx){

    u32 descriptor=ctx->gpr[3],obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xB4);
    if(obj)obj=guest_call(ctx,PSO3_TObjCardCityMapWarp_Ctor,obj,g_u32(ctx,G_PARENT_TASK),descriptor,0);ctx->gpr[3]=obj;
}

/** 800B98CC PSO3_TObjCardCityMapWarp_CreateVariant2 (20 instructions): create city warp from descriptor r3 using fixed variant and global parent; return object. */
void port_TObjCardCityMapWarp_CreateVariant2(CPUState* ctx){

    u32 descriptor=ctx->gpr[3],obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xB4);
    if(obj)obj=guest_call(ctx,PSO3_TObjCardCityMapWarp_Ctor,obj,g_u32(ctx,G_PARENT_TASK),descriptor,2);ctx->gpr[3]=obj;
}

/** 800B0A4C PSO3_FieldObjRegistry_Clear (12 instructions): clear396 field-object registry slots and count; original r3 return is byte span630. */
void port_FieldObjRegistry_Clear(CPUState* ctx){

    for(u32 i=0;i<0x18C;i++)g_w32(ctx,FIELDOBJ_REGISTRY+i*4,0);g_w32(ctx,G_FIELDOBJ_COUNT,0);ctx->gpr[3]=0x630;
}

/** 8008DB00 PSO3_State_MapResultCode (32 instructions): map queried low-byte state0/1/2/3 to1/2/3/4; other states map1. */
void port_State_MapResultCode(CPUState* ctx){

    u32 state=guest_call(ctx,0x8031D070)&0xFF;ctx->gpr[3]=state<4?state+1:1;
}

/* TObjPlayer fields (named in readability round 3). */
enum {
    PLAYER_STATUS_STRUCT = 0x7CC,   /* status struct of the player object (SetU16 target) */
};

/** 80079074 PSO3_TItemEffCane_SetPlayerU16IfFlag (21 instructions): consume r3 cane effect flag04000000, setting owner player U16 field to2 when flag was present. */
void port_TItemEffCane_SetPlayerU16IfFlag(CPUState* ctx){

    u32 obj=ctx->gpr[3];if(guest_call(ctx,PSO3_TItemEffCane_TestFlags1C0_80063BCC,obj,0x04000000)){
        guest_call(ctx,PSO3_TObjPlayer_SetU16,g_u32(ctx,obj+EQUIPMENT_OWNER8B)+PLAYER_STATUS_STRUCT,2);guest_call(ctx,PSO3_Object_Clear1c0,obj,0x04000000);}

}

/** 8003E054 PSO3_TAttackTrace8_New (21 instructions): allocate eight-entry attack trace using r3/r4 endpoint data and global parent; return object. */
void port_TAttackTrace8_New(CPUState* ctx){

    u32 a=ctx->gpr[3],b=ctx->gpr[4],obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x128);
    if(obj)obj=guest_call(ctx,PSO3_TAttackTrace8_Ctor,obj,g_u32(ctx,G_PARENT_TASK),a,b);ctx->gpr[3]=obj;
}

/** 8003D724 PSO3_TAttackTrace_Ctor (19 instructions): construct r3 attack trace under parent r4 and clear child state; return object. */
void port_TAttackTrace_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+VTABLE8B,VTABLE_TAttackTrace);
    g_w32(ctx,obj,g_u32(ctx,SD8B(-0x7F10)));g_w32(ctx,obj+CHILD8B,0);ctx->gpr[3]=obj;
}

/** 8003D6CC PSO3_TAttackTrace_Dtor (22 instructions): destroy r3 attack-trace base; r4 signed deletion flag; return object. */
void port_TAttackTrace_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE8B,VTABLE_TAttackTrace);destroy8b(ctx,obj,flag,PSO3_TObject_Dtor);}ctx->gpr[3]=obj;
}

/* TAttackTrace8 fields (named in readability round 3). */
enum {
    TRACE_ENTRY_ENDPOINT_A = 0xC,   /* u32 copy of the trace's endpoint A (obj+0x120) */
    TRACE_ENTRY_ENDPOINT_B = 0x1C,   /* u32 copy of the trace's endpoint B (obj+0x124) */
};

/** 8003D648 PSO3_TAttackTrace8_Ctor (30 instructions): construct r3 eight-entry trace, set endpoint data r5/r6 and copy it into all trail entries; return object. */
void port_TAttackTrace8_Ctor(CPUState* ctx){

    enum { TRAIL=0x20, STRIDE=0x20, FIRST=TRACE_ENDPOINT_A, SECOND=TRACE_ENDPOINT_B };
    u32 obj=ctx->gpr[3],a=ctx->gpr[5],b=ctx->gpr[6];guest_call(ctx,PSO3_TAttackTrace_Ctor);
    g_w32(ctx,obj+VTABLE8B,G_TRECORDBUFFER_VTABLE);guest_call(ctx,PSO3_Object_Set120,obj,a,b);
    for(u32 i=0;i<8;i++){u32 entry=obj+TRAIL+i*STRIDE;g_w32(ctx,entry+TRACE_ENTRY_ENDPOINT_A,g_u32(ctx,obj+FIRST));g_w32(ctx,entry+TRACE_ENTRY_ENDPOINT_B,g_u32(ctx,obj+SECOND));}
    ctx->gpr[3]=obj;
}

/** 8030C4A0 PSO3_TAeAnimClipPlayer_CreateForCardBattleAlt (20 instructions): allocate card-battle AE clip player using original r3/r4 constructor arguments; return object. */
void port_TAeAnimClipPlayer_CreateForCardBattleAlt(CPUState* ctx){

    u32 a=ctx->gpr[3],b=ctx->gpr[4],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0x100);
    if(obj)obj=guest_call(ctx,PSO3_TAeAnimClipPlayer_CreateForCardBattle,obj,a,b);ctx->gpr[3]=obj;
}

/** 80309444 PSO3_TDeckNonselWarnMsgScrollWin_Ctor (19 instructions): construct r3 deck warning window owner under parent r4; clear child; return object. */
void port_TDeckNonselWarnMsgScrollWin_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+VTABLE8B,VTABLE_TDeckNonselWarnMsgScrollWin);
    g_w32(ctx,obj,g_u32(ctx,SD8B(-0x6550)));g_w32(ctx,obj+CHILD8B,0);ctx->gpr[3]=obj;
}

/** 803093D0 PSO3_TDeckNonselWarnMsgScrollWin_Dtor (29 instructions): mark r3 warning child window for deletion before base destruction; r4 deletion flag; return object. */
void port_TDeckNonselWarnMsgScrollWin_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE8B,VTABLE_TDeckNonselWarnMsgScrollWin);u32 child=g_u32(ctx,obj+CHILD8B);
        if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,obj+CHILD8B,0);}destroy8b(ctx,obj,flag,PSO3_TObject_Dtor);}
    ctx->gpr[3]=obj;
}

/** 802F80D0 PSO3_TAdMcSelectMcCard_Dtor (31 instructions): clear three draw-layer flags and memory-card selector global, then destroy r3; r4 delete flag; return object. */
void port_TAdMcSelectMcCard_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE8B,VTABLE_TAdMcSelectMcCard);
        guest_call(ctx,PSO3_TAdDrawLineTask_ClearFlag10_80018220,g_u32(ctx,G_PARENT_TASK));guest_call(ctx,PSO3_TAdDrawLineTask_ClearFlag10_80018220,g_u32(ctx,G_DRAW_TASK_B));
        guest_call(ctx,PSO3_TAdDrawLineTask_ClearFlag10_80018220,g_u32(ctx,G_DRAW_TASK_C));g_w32(ctx,G_MCSELECT_ACTIVE,0);destroy8b(ctx,obj,flag,PSO3_TObject_Dtor);}
    ctx->gpr[3]=obj;
}

/** 802F7D8C PSO3_TAdMcSelectMcCard_Create (29 instructions): construct r3 memory-card selector task and allocate its save/result children; return original object. */
void port_TAdMcSelectMcCard_Create(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+VTABLE8B,G_VT_TADMCSELECTMCCARD);
    u32 child=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x34);if(child)guest_call(ctx,PSO3_CardTrade_SaveResult,child,obj,0,5);
    child=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x44);if(child)guest_call(ctx,PSO3_TAdMcSelectMcCard_Ctor,child,obj);ctx->gpr[3]=obj;
}

/** 802EA260 PSO3_TurnStart_ProcessPacket (37 instructions): update turn-state name/code from packet r3 using original string-buffer and codec calls. */
void port_TurnStart_ProcessPacket(CPUState* ctx){

    u32 packet=ctx->gpr[3],data=guest_call(ctx,PSO3_GetCurrentGameData,g_u32(ctx,G_SEAT_INDEX));if(!data)return;
    u32 state=data+GAMEDATA_TURN_STATE;guest_call(ctx,SDK_strncpy,state+TURNSTATE_NAME,packet+PACKET_NAME,TURNSTATE_NAME_LEN);guest_call(ctx,PSO3_StrBuf_Reset);
    u32 number=g_u32(ctx,packet+PACKET_NUMBER);if(number){guest_call(ctx,PSO3_StrBuf_AppendInt,number);guest_call(ctx,PSO3_StrBuf_Append,GUEST_R2-0x3130);}
    u32 text=guest_call(ctx,PSO3_GetTurnStatePtr,state);guest_call(ctx,PSO3_StrBuf_Append,text);text=guest_call(ctx,PSO3_StrBuf_GetBase);
    guest_call(ctx,PSO3_Codec_EncodeXor7fDelta,state+TURNSTATE_NAME,text,TURNSTATE_NAME_LEN);g_w16(ctx,state,guest_call(ctx,PSO3_Pack15bit_5x3,0xFFFFFFFF));
}
