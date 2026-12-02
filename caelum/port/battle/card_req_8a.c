/* Battle batch8a: map/card lifecycle, player records and battle requests.
 * PAL guest-memory code shared by all source-disc regions. */
#include "port.h"
#include "leafops.h"
#define SD8A(x) (0x80581F20u+(u32)(s32)(x))
enum { VTABLE8A=0x18, MAP_BASE8A=0x5A18, MAP_PRIMARY_VT8A=0x5A34,
       MAP_SECONDARY_VT8A=0x5A30, LIVE_COUNT8A=0xD34, LIVE_WHEEL_COUNT8A=0xD38,
       LIVE_ENTRIES8A=0x1904, REQUEST_DONE8A=0x14, REQUEST_RESULT8A=0x1C };
/* Field offsets and constants named for readability (values unchanged). */
enum {
    CARDREC_CATEGORY = 0x93,        /* s8 category of a card-table record */
    STAGE_RECORDS = 0x16C,          /* stage: array of per-slot records */
    STAGE_RECORD_SIZE = 0x64,
    STAGE_RECORD_COUNT = 24,
    MAP_CLEAR_SIZE = 0x5A18,        /* bytes cleared before the embedded base/vtables */
    MAP_TAIL_FIRST = 0x5A38,        /* trailing pointer words cleared by the ctor */
    MAP_TAIL_LAST = 0x5A48,
    MAP_PARENT_LINK = 4,            /* set to -1 by the ctor */
    LIVE_MAX_CARDS = 0x2F1,         /* capacity of the live-card list */
    LIVE_LIST_PARENT = 0x40,
    CITY_FIELD_1C = 0x1C,
    MATERIAL_MODEL_DESC = 0xC4,
    AI_PHASE_TIMER = 0x7C0,
    EVENT_PACKET_KIND = 8,          /* s8 sub-kind in a battle event packet */
    EVENT_ENTRY_SIZE = 8,           /* table entry: s16 kind, callback at +4 */
    EVENT_ENTRY_CALLBACK = 4,
    DIRECTOR_CAMERA_PTRS = 0x5A18,  /* camera director: camera pointer per slot */
    DIRECTOR_KINDS = 0x5A98,        /* u16 kind per slot */
    DIRECTOR_POSITIONS = 0x5AA0,    /* vec3 (12 bytes) per slot */
    DIRECTOR_SCALARS = 0x5AD0,      /* f32 per slot */
    CARDTABLE_SLOTS = 32,
    CLIENT_ID = 0x1C,               /* u16 field copied into the start-game packet */
    PLAYER_RECORD_SIZE = 0x14,
    PLAYER_NAME_MAX = 0x10,
    PLAYER_SLOT_BYTE = 0x10,
    PLAYER_PRESENT_BYTE = 0x11,
    PLAYER_COUNT = 4,
    REQ_VTABLE_FIELD = 8,
    REQ_FIELD_18 = 0x18,
    REQ_ALLOC_SIZE = 0x20,
    STACK_ARGS_SMALL = 8,
    STK_PACKET = 8,                 /* packet buffer in the local frame */
    STK_START_SEQ = 0x10,
    STK_START_CLIENT = 0x18,
    STK_STATUS_COPY = 0x18,
    PLAYER_PTR_CLEAR_A8 = 0xA8,
    REPLY_RESULT_FIELD = 0x78,
    RULES_BLOCK_B = 0x100,          /* battle rules: second pair-copied block (2 pairs) */
    RULES_WORD_110 = 0x110,         /* single word between the pair blocks */
    RULES_BLOCK_C = 0x114,          /* third block (8 pairs) */
    RULES_BLOCK_D = 0x154           /* last block (4 pairs), ends at 0x174 */
};
#define MAP_PRIMARY_VT_VALUE G_MAP_PRIMARY_VT_VALUE
#define MAP_SECONDARY_VT_VALUE G_MAP_SECONDARY_VT_VALUE
#define FLOATING_MATERIAL_DESC_VALUE G_FLOATING_MATERIAL_DESC_VALUE
#define CARD_TABLE_ADDR G_CARD_HASH_TABLE
#define REINIT_REQUEST_VT_VALUE G_REINIT_REQUEST_VT_VALUE
static void destroy8a(CPUState* c,u32 obj,u32 flag,u32 base,u32 release){
    guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,release,obj);
}
// Read both words before storing either: preserve the original overlapping-copy behavior.
static void copy_pairs8a(CPUState* c,u32 dst,u32 src,u32 offset,u32 count){
    for(u32 i=0;i<count;i++){u32 at=offset+i*8,a=g_u32(c,src+at),b=g_u32(c,src+at+4);
        g_w32(c,dst+at,a);g_w32(c,dst+at+4,b);}
}

/** 802A1C68 PSO3_IsKeyCard (25 instructions): return whether card ID r3 has key-card category3,4,11 or13. */
void port_IsKeyCard(CPUState* ctx){

    /* Look up the card record; unknown ID -> not a key card. Key categories: 3, 4, 11, 13. */
    u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_Thunk_8022C7C0);if(!record){ctx->gpr[3]=0;return;}
    s32 category=g_s8(ctx,record+CARDREC_CATEGORY);ctx->gpr[3]=category==3||category==4||category==11||category==13;
}

/** 8028B8FC PSO3_Stage_SetRecordField (19 instructions): apply r6 to r3 stage record indexed by signed r5; invalid index returns1; r4 ignored. */
void port_Stage_SetRecordField(CPUState* ctx){

    /* Valid slot indices are 0..23; anything else returns 1 and touches nothing. */
    u32 stage=ctx->gpr[3],value=ctx->gpr[6];s32 index=(s32)ctx->gpr[5];
    if(index<0||index>=STAGE_RECORD_COUNT)ctx->gpr[3]=1;else guest_call(ctx,PSO3_Record_GetField8,stage+STAGE_RECORDS+(u32)index*STAGE_RECORD_SIZE,value);
}

/** 80285B30 PSO3_TCardMapData_Ctor (32 instructions): construct r3 map data with parent r4; initialize embedded base before clearing map data; return object. */
void port_TCardMapData_Ctor(CPUState* ctx){

    /* Construct the embedded base first, install vtables, then clear the map data. */
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60,obj+MAP_BASE8A,ctx->gpr[4]);
    g_w32(ctx,obj+MAP_PRIMARY_VT8A,MAP_PRIMARY_VT_VALUE);g_w32(ctx,obj+MAP_SECONDARY_VT8A,MAP_SECONDARY_VT_VALUE);
    g_w32(ctx,obj+MAP_BASE8A,g_u32(ctx,SD8A(-0x6B2C)));
    for(u32 off=MAP_TAIL_FIRST;off<=MAP_TAIL_LAST;off+=4)g_w32(ctx,obj+off,0);
    guest_call(ctx,SDK_memset,obj,0,MAP_CLEAR_SIZE);g_w32(ctx,obj+MAP_PARENT_LINK,0xFFFFFFFF);ctx->gpr[3]=obj;
}

/** 80285AC8 PSO3_TCardMapData_Dtor (26 instructions): release r3 map buffers and embedded base; r4 signed deletion flag; return object. */
void port_TCardMapData_Dtor(CPUState* ctx){
    /* Reinstall map vtables, release buffers, destroy the embedded base, free if the delete flag is positive. */
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){
        g_w32(ctx,obj+MAP_PRIMARY_VT8A,MAP_PRIMARY_VT_VALUE);g_w32(ctx,obj+MAP_SECONDARY_VT8A,MAP_SECONDARY_VT_VALUE);
        guest_call(ctx,PSO3_TCardMapData_ReleaseBuffers,obj);guest_call(ctx,PSO3_TObject_Dtor,obj+MAP_BASE8A,0);
        if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);
    }ctx->gpr[3]=obj;
}

/** 80281384 PSO3_LiveCardList_CreateAndAdd (36 instructions): create and append live card to r3 list from r4..r7 and inherited r9; r8 marks flag49; return success. */
void port_LiveCardList_CreateAndAdd(CPUState* ctx){
    /* Refuse when the live list is full; else create the card, optionally flag it, and append it. */
    u32 list=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],c=ctx->gpr[6],d=ctx->gpr[7],mark=ctx->gpr[8];
    if(g_s32(ctx,list+LIVE_COUNT8A)>=LIVE_MAX_CARDS){ctx->gpr[3]=0;return;}
    ctx->gpr[10]=d;ctx->gpr[11]=c;ctx->gpr[12]=b;
    u32 card=guest_call(ctx,PSO3_LiveCard_CreateAction,list,g_u32(ctx,list+LIVE_LIST_PARENT),a,b,c,d);
    if(!card){ctx->gpr[3]=0;return;}if(mark)guest_call(ctx,PSO3_Object_SetFlag49,card);
    guest_call(ctx,PSO3_LiveCardList_AddAndCount,list,card);
}

/** 80281310 PSO3_LiveCardList_AddAndCount (29 instructions): append card r4 to r3 list, increment total and optional wheel count; return1 or capacity failure0. */
void port_LiveCardList_AddAndCount(CPUState* ctx){
    /* Append the card, bump the total, and bump the wheel count when it sits on the wheel. */
    u32 list=ctx->gpr[3],card=ctx->gpr[4],count=g_u32(ctx,list+LIVE_COUNT8A);
    if((s32)count>=LIVE_MAX_CARDS){ctx->gpr[3]=0;return;}
    g_w32(ctx,list+LIVE_ENTRIES8A+count*4,card);g_w32(ctx,list+LIVE_COUNT8A,g_u32(ctx,list+LIVE_COUNT8A)+1);
    if((s32)guest_call(ctx,PSO3_LiveCard_GetWheelPosition,card)>0)g_w32(ctx,list+LIVE_WHEEL_COUNT8A,g_u32(ctx,list+LIVE_WHEEL_COUNT8A)+1);
    ctx->gpr[3]=1;
}

/** 8027129C PSO3_TObj_FloatingCardMaterial_Hero_Dtor (22 instructions): destroy r3 floating-card material through its base; r4 signed deletion flag; return object. */
void port_TObj_FloatingCardMaterial_Hero_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE8A,VTABLE_TObj_FloatingCardMaterial_Hero);destroy8a(ctx,obj,flag,PSO3_TObj_FloatingCardMaterial_Dtor,PSO3_Heap_Free);}ctx->gpr[3]=obj;
}

/** 80271138 PSO3_TObj_FloatingCardMaterial_Dtor (22 instructions): destroy r3 floating-card material through its base; r4 signed deletion flag; return object. */
void port_TObj_FloatingCardMaterial_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE8A,VTABLE_TObj_FloatingCardMaterial);destroy8a(ctx,obj,flag,PSO3_TObjRootBase_Dtor,PSO3_Heap_Free);}ctx->gpr[3]=obj;
}

/** 80270A04 PSO3_TObj_FloatingCardMaterial_Hero_Ctor (23 instructions): construct r3 hero floating material, install model descriptor and select variant0; return object. */
void port_TObj_FloatingCardMaterial_Hero_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObj_FloatingCardMaterial_Ctor);
    g_w32(ctx,obj+VTABLE8A,VTABLE_TObj_FloatingCardMaterial_Hero);g_w32(ctx,obj,g_u32(ctx,SD8A(-0x6BC8)));g_w32(ctx,obj+MATERIAL_MODEL_DESC,FLOATING_MATERIAL_DESC_VALUE);
    guest_call(ctx,PSO3_TObj_FloatingCardMaterial_SelectModelAndMotion,obj,0);ctx->gpr[3]=obj;
}

/** 802709B0 PSO3_TCardCityCtrl_Ctor (21 instructions): construct r3 city controller with parent r4, create map data and reset static state; return object. */
void port_TCardCityCtrl_Ctor(CPUState* ctx){
    /* Base construct, install vtable, clear field, create map data and reset static state. */
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+VTABLE8A,VTABLE_TCardCityCtrl);
    g_w32(ctx,obj,g_u32(ctx,SD8A(-0x6BF8)));g_w32(ctx,obj+CITY_FIELD_1C,0);
    guest_call(ctx,PSO3_TCardMapData_Create);guest_call(ctx,PSO3_StaticInit_Clear4B);ctx->gpr[3]=obj;
}

/** 8027094C PSO3_TCardCityCtrl_Dtor (25 instructions): release global city map and static state before destroying r3 controller; r4 delete flag; return object. */
void port_TCardCityCtrl_Dtor(CPUState* ctx){
    /* Reset vtable, release the global city map and static state, then destroy base and free. */
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE8A,VTABLE_TCardCityCtrl);
        guest_call(ctx,PSO3_Object_MarkForDelete_Thunk18);guest_call(ctx,PSO3_StaticInit_Clear8);destroy8a(ctx,obj,flag,PSO3_TObject_Dtor,PSO3_Heap_Free);}
    ctx->gpr[3]=obj;
}

/** 8025FB58 PSO3_TCardAIAnalysis_ResetTurnState (14 instructions): reset r3 AI analysis phase timer and turn flags in original order. */
void port_TCardAIAnalysis_ResetTurnState(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCardRuler_PhaseTimerReset_Thunk3,obj+AI_PHASE_TIMER);guest_call(ctx,PSO3_TCardAIAnalysis_ResetFlags3C,obj);
}

/** 80258A70 PSO3_BattleEvent_DispatchBySubKind (29 instructions): dispatch packet r4 through signed-kind/sentinel table r3; callback receives packet, entry and subkind. */
void port_BattleEvent_DispatchBySubKind(CPUState* ctx){

    u32 table=ctx->gpr[3],packet=ctx->gpr[4];guest_call(ctx,PSO3_Stub_Nop_R,packet);
    s32 kind=g_s8(ctx,packet+EVENT_PACKET_KIND);u32 offset=0;
    for(;;offset+=EVENT_ENTRY_SIZE){s32 entryKind=g_s16(ctx,table+offset);if(entryKind<0){ctx->gpr[3]=offset;break;}
        if(entryKind==kind){u32 entry=table+offset,callback=g_u32(ctx,entry+EVENT_ENTRY_CALLBACK);ctx->gpr[12]=callback;
            guest_call(ctx,callback,packet,entry,(u32)kind);break;}}

}

/** 80252EBC PSO3_TCardCameraDirector_SetModeAndPos (34 instructions): set camera slot r3 mode9, copy position r4, store kind r5 and f1 scalar; no return value. */
void port_TCardCameraDirector_SetModeAndPos(CPUState* ctx){
    /* Switch the slot's camera to mode 9 if present, then store position, scalar and kind for the slot. */
    const u32 cameras=G_DIRECTOR_BASE;u32 slot=ctx->gpr[3],position=ctx->gpr[4],kind=ctx->gpr[5];double value=ctx->fpr[1];
    u32 camera=g_u32(ctx,cameras+DIRECTOR_CAMERA_PTRS+slot*4);if(camera)guest_call(ctx,PSO3_TCardCameraDirector_SetCameraMode,camera,9);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,cameras+DIRECTOR_POSITIONS+slot*12,position);
    g_w32(ctx,cameras+DIRECTOR_SCALARS+slot*4,lf_f32bits((float)value));g_w16(ctx,cameras+DIRECTOR_KINDS+slot*2,kind);
}

/** 8023D640 PSO3_CardTable_Clear (28 instructions): virtually destroy and clear32 global card-table objects in increasing slot order. */
void port_CardTable_Clear(CPUState* ctx){
    /* For each of the 32 slots: virtual-destroy the object (delete flag 1) and null the entry. */
    const u32 table=CARD_TABLE_ADDR;for(u32 i=0;i<CARDTABLE_SLOTS;i++){u32 obj=g_u32(ctx,table+i*4);if(!obj)continue;
        u32 callback=g_u32(ctx,g_u32(ctx,obj+VTABLE8A)+8);ctx->gpr[12]=callback;guest_call(ctx,callback,obj,1);g_w32(ctx,table+i*4,0);}

}

/** 80232D84 PSO3_BattleRules_Copy (39 instructions): copy0x174 bytes of battle rules from r4 to r3 with original pair-load/store ordering; return destination. */
void port_BattleRules_Copy(CPUState* ctx){

    /* Copy the rules block in 8-byte pair chunks, in the original order. */
    u32 dst=ctx->gpr[3],src=ctx->gpr[4];copy_pairs8a(ctx,dst,src,0,32);copy_pairs8a(ctx,dst,src,RULES_BLOCK_B,2);
    g_w32(ctx,dst+RULES_WORD_110,g_u32(ctx,src+RULES_WORD_110));copy_pairs8a(ctx,dst,src,RULES_BLOCK_C,8);copy_pairs8a(ctx,dst,src,RULES_BLOCK_D,4);ctx->gpr[3]=dst;
}

/** 8023046C PSO3_CardMode_Change (19 instructions): save outgoing card mode, select next mode r3 and update area reference. */
void port_CardMode_Change(CPUState* ctx){
    /* Save the outgoing mode byte (0x1C default when no sub-scene), select the next mode, refresh the area. */
    u32 mode=ctx->gpr[3],sub=guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);g_w8(ctx,SD8A(-0x43E6),sub?g_u8(ctx,SD8A(-0x43E7)):0x1C);
    guest_call(ctx,PSO3_CardMode_SetNext,mode);guest_call(ctx,PSO3_AreaRef_SetArea_Thunk);
}

/** 80230408 PSO3_Object_ProcessCard (12 instructions): call the original no-op card hook only when global signed flag is nonzero. */
void port_Object_ProcessCard(CPUState* ctx){

    if(g_s16(ctx,SD8A(-0x55F0)))guest_call(ctx,PSO3_Stub_Nop_W);
}

/** 8022CCE8 PSO3_CardClient_StartGame (21 instructions): send start-game packet for r3 client with allocated sequence ID; return sequence ID. */
void port_CardClient_StartGame(CPUState* ctx){
    /* Build a start-game packet with a fresh sequence ID and the client ID, then send it. */
    u32 client=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_Packet_StartGame_Init,sp+STK_PACKET);
    u32 sequence=guest_call(ctx,PSO3_Battle_AllocSeqId4430);g_w32(ctx,sp+STK_START_SEQ,sequence);g_w16(ctx,sp+STK_START_CLIENT,g_u16(ctx,client+CLIENT_ID));
    guest_call(ctx,PSO3_Packet_Finalize_And_Send,sp+STK_PACKET);port_frame_leave(ctx,0x30);ctx->gpr[3]=sequence;
}

/** 8022C16C PSO3_Battle_SetPlayerName (40 instructions): copy name r3 into valid signed player slot r4, mark present and send its status record. */
void port_Battle_SetPlayerName(CPUState* ctx){

    /* Slots 0..3 only: fill the record, mark present, then send its status packet. */
    u32 name=ctx->gpr[3],rawSlot=ctx->gpr[4];s32 slot=(s16)rawSlot;u32 sp=port_frame_enter(ctx,0x40);
    if(slot>=0&&slot<PLAYER_COUNT){u32 record=G_PLAYER_VALID+(u32)slot*PLAYER_RECORD_SIZE;
        guest_call(ctx,PSO3_Struct_InitStatus,record);guest_call(ctx,SDK_strncpy,record,name,PLAYER_NAME_MAX);
        g_w8(ctx,record+PLAYER_SLOT_BYTE,rawSlot);g_w8(ctx,record+PLAYER_PRESENT_BYTE,1);guest_call(ctx,PSO3_Packet_Init_Thunk13,sp+STK_PACKET);
        guest_call(ctx,PSO3_Record24_Copy,sp+STK_STATUS_COPY,record);guest_call(ctx,PSO3_Packet_Send_Thunk8,sp+STK_PACKET);}
    port_frame_leave(ctx,0x40);
}

/** 8022B900 PSO3_Battle_GetStageFlag4418 (16 instructions): return global stage flag only when in card-battle scene and battle stage; otherwise0. */
void port_Battle_GetStageFlag4418(CPUState* ctx){

    u32 flag=0;if(guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)&&guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4))flag=g_u8(ctx,SD8A(-0x4418));ctx->gpr[3]=flag;
}

/** 8022A5BC PSO3_BattleTable_CopyRecord_Thunk (13 instructions): byte-swap packet r3 then copy its embedded battle-table record. */
void port_BattleTable_CopyRecord_Thunk(CPUState* ctx){

    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And16Alt39,packet);guest_call(ctx,PSO3_BattleTable_CopyRecord,packet+8);
}

/** 801F2ACC PSO3_CardReq_ReInitCard_Dtor (21 instructions): construct r3 reinit request under r4 parent (historical symbol says Dtor); clear completion/result state; return object. */
void port_CardReq_ReInitCard_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Ctor);g_w32(ctx,obj+REQ_VTABLE_FIELD,REINIT_REQUEST_VT_VALUE);
    g_w32(ctx,obj+REQUEST_DONE8A,0);g_w32(ctx,obj+REQUEST_RESULT8A,0);g_w32(ctx,obj+REQ_FIELD_18,0);ctx->gpr[3]=obj;
}

/** 801F2A74 PSO3_CardReq_ReInitCard_Ctor (22 instructions): destroy r3 reinit request (historical symbol says Ctor); r4 signed deletion flag; return object. */
void port_CardReq_ReInitCard_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+REQ_VTABLE_FIELD,REINIT_REQUEST_VT_VALUE);destroy8a(ctx,obj,flag,PSO3_TCardRequestBase2_Dtor,PSO3_SysFree_8002C634);}ctx->gpr[3]=obj;
}

/** 801F2900 PSO3_CardReq_ReInitCard_SetEventCode (19 instructions): set reinit action kind5 while r3 request is pending, then forward event to owned task. */
void port_CardReq_ReInitCard_SetEventCode(CPUState* ctx){

    u32 obj=ctx->gpr[3];if(!g_u32(ctx,obj+REQUEST_DONE8A))g_w32(ctx,guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,obj),5);
    guest_call(ctx,PSO3_CardReq_Req8046dc68_SetEventCode,obj);
}

/** 801F2880 PSO3_CardReq_ReInitCard_OnReplyAdvanceStep (32 instructions): complete matching pending r3 reinit request and retain nonzero reply result; always forward to child. */
void port_CardReq_ReInitCard_OnReplyAdvanceStep(CPUState* ctx){

    u32 obj=ctx->gpr[3],kind=g_u32(ctx,guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,obj));u32 reply=guest_call(ctx,PSO3_ActionList_GetActiveField194_801E5E20,obj);
    if(g_u32(ctx,reply)==kind&&!g_u32(ctx,obj+REQUEST_DONE8A)){
        reply=guest_call(ctx,PSO3_ActionList_GetActiveField194_801E5E20,obj);if(g_u32(ctx,reply+REPLY_RESULT_FIELD))g_w32(ctx,obj+REQUEST_RESULT8A,1);
        g_w32(ctx,obj+REQUEST_DONE8A,1);}
    guest_call(ctx,PSO3_TCardRequestBase_ForwardSlot3ToChild,obj);
}

/** 801F27D8 PSO3_CardReq_ReInitCard_Create (19 instructions): allocate reinit request under parent r3; constructor retains original reversed symbol; return object. */
void port_CardReq_ReInitCard_Create(CPUState* ctx){

    u32 parent=ctx->gpr[3],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,REQ_ALLOC_SIZE);if(obj)obj=guest_call(ctx,PSO3_CardReq_ReInitCard_Dtor,obj,parent);ctx->gpr[3]=obj;
}

/** 801DF334 PSO3_Battle_GetPlayerObj_Thunk (24 instructions): detach optional r4 object from four player records and clear r3 field A8. */
void port_Battle_GetPlayerObj_Thunk(CPUState* ctx){
    /* Detach the given object from each of the 4 players, then clear this object's player pointer. */
    u32 obj=ctx->gpr[3],match=ctx->gpr[4];if(match)for(u32 i=0;i<PLAYER_COUNT;i++){
        u32 player=guest_call(ctx,PSO3_Battle_GetPlayerObj_801EC080,i);if(player)guest_call(ctx,PSO3_Object_Clear61a0IfMatch,player,match);}
    g_w32(ctx,obj+PLAYER_PTR_CLEAR_A8,0);
}

/** 801DB07C PSO3_FieldObjTargetCheck_27 (10 instructions): return boolean validity of original field-target packet arguments. */
void port_FieldObjTargetCheck_27(CPUState* ctx){

    ctx->gpr[3]=guest_call(ctx,PSO3_SubCmd_ValidateFieldObjTarget)!=0;
}

/** 801D9E14 PSO3_FieldObjTargetCheck_02 (10 instructions): return boolean validity of original field-target packet arguments. */
void port_FieldObjTargetCheck_02(CPUState* ctx){

    ctx->gpr[3]=guest_call(ctx,PSO3_SubCmd_ValidateFieldObjTarget)!=0;
}
