/* Battle batch6b: battle card records, pre-dice UI, camera and rewards.
 * PAL guest-memory code shared by all source-disc regions. */
#include "port.h"
#define SD6B(x) (0x80581F20u+(u32)(s32)(x))
enum { VTABLE6B=0x18, CARD_RECORD_STRIDE6B=0x20, PLAYER_COUNT6B=4 };
/* Field offsets of the game objects handled here (guest memory). */
enum {
    CLIENT_SEAT = 0x1C,            /* TCardClient: s16 seat index (also the slot in G_PLAYER_TABLE) */
    MAPDATA_BUFFER = 0x5A38,       /* TCardMapData: allocated map buffer */
    MAPDATA_LIST_ENTRY = 0x5A3C,   /* TCardMapData: list entry */
    MAPDATA_LIST_AUX = 0x5A40,     /* TCardMapData: cleared together with the list entry */
    DETAIL_SPRITE = 0x20,          /* TCardDetailPage: card sprite object */
    DETAIL_LAYOUT_REF = 0xE0,      /* TCardDetailPage: linked layout reference */
    DETAIL_LAYOUT_SLOT = 0xE4,     /* TCardDetailPage: layout element slot */
    DETAIL_FLAGS = 0xF0,           /* TCardDetailPage: bit0/1/2 select sprite flag actions */
    SPRITE_ELEM = 0x1C,            /* card sprite object: embedded layout element */
    PLAYER_RANK_KEY = 0x10,        /* player record: value compared between seats */
    BLOCK_READY_FLAG = 7,          /* player block (0x38 bytes): s8 flag tested per seat */
    IDENTITY_RATING = 0x364,       /* current identity: rating field */
    INV_GROUP_COUNTERS = 4,        /* card inventory: first byte counter */
    INV_GROUP_STRIDE = 50,         /* card inventory: bytes per group */
    INV_GROUP_TOTALS = 0x3EC,      /* card inventory: halfword totals per group */
    PREDICE_VTABLE_SUB = 0x88,     /* TCAeLayPreDice: vtable pointer of the layer part */
    PREDICE_RECORD = 0xE4,         /* TCAeLayPreDice: sub-record cleared in ctor / freed in dtor */
    PREDICE_PLAYER = 0x38,         /* TCAeLayPreDice: player/layout argument */
    PREDICE_SCALE_X = 0x40,        /* TCAeLayPreDice: panel x scale (also +0x5C) */
    PREDICE_SCALE_Y = 0x44,        /* TCAeLayPreDice: panel y scale (also +0x60) */
    PREDICE_COLOR_A = 0x54,        /* TCAeLayPreDice: panel color RGB (white) */
    PREDICE_COLOR_B = 0x58,        /* TCAeLayPreDice: panel color RGB (white) */
    PREDICE_SCALE_X2 = 0x5C,
    PREDICE_SCALE_Y2 = 0x60,
    PREDICE_LAYOUT_SCALE = 0xE0,   /* TCAeLayPreDice: copy of the x scale after layout */
    EFFECT_PAYLOAD = 0x24,         /* TCFigureEffect: owned payload block */
    LOGO_OWNER = 0x10,             /* TCardLogo: owner object */
    LOGO_FADE = 0x28,              /* TCardLogo: fade object */
    LOGO_FIELD_1C = 0x1C, LOGO_FIELD_20 = 0x20, LOGO_FIELD_24 = 0x24, /* cleared by the ctor */
    BCAM_VEC_B8 = 0xB8,            /* TBattleCamera: vec3 */
    GAMEDATA_CARD_COLLECTION = 0x44, /* game data: its copy of the collection */
    MAPMSG_RECORDS = 0x28F0,       /* per group (stride 0x1040): 13 records of 0x104 */
    MAPMSG_GROUP_STRIDE = 0x1040, MAPMSG_RECORD_SIZE = 0x104,
    LOGO_TYPE_TABLE = G_LOGO_TYPE_TABLE,  /* table of u32 per logo type (r5) */
};
/* Stack slots of the sequence-ID packet built by AllocSeqId_Thunk4. */
enum { STK_PACKET = 8, STK_PACKET_ID = 0x10, STK_PACKET_SEAT = 0x18, STK_PACKET_PARAM = 0x1A };
/* Stack slots: figure position copy and the CountObtainable out values. */
enum { STK_POS = 8, STK_COUNT_OUT_A = 0x10, STK_COUNT_OUT_B = 0xC, STK_COUNT_OUT_C = 8 };
static void destroy6b(CPUState* c,u32 vt,u32 base){
    u32 obj=c->gpr[3],flag=c->gpr[4];
    if(obj){g_w32(c,obj+VTABLE6B,vt);guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,PSO3_Heap_Free,obj);}
    c->gpr[3]=obj;
}

/** 8022CC2C PSO3_Battle_AllocSeqId_Thunk4 (23): allocate and send a sequence ID for r3 field object and signed r4 parameter; return ID. */
void port_Battle_AllocSeqId_Thunk4(CPUState* ctx){

    u32 obj=ctx->gpr[3],param=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    /* Build the packet, take a new sequence ID, fill id/seat/param and send. */
    guest_call(ctx,PSO3_Packet_Init_Thunk9,sp+STK_PACKET);u32 id=guest_call(ctx,PSO3_Battle_AllocSeqId4430);
    g_w32(ctx,sp+STK_PACKET_ID,id);g_w16(ctx,sp+STK_PACKET_SEAT,g_u16(ctx,obj+CLIENT_SEAT));g_w16(ctx,sp+STK_PACKET_PARAM,param);
    guest_call(ctx,PSO3_ByteSwap16At2And16Alt17_Send,sp+STK_PACKET);ctx->gpr[3]=id;port_frame_leave(ctx,0x30);
}

/** 8022DA24 PSO3_TCardClient_Dtor (28): destroy r3 card client and clear its signed-seat registry slot; r4 deletion flag. */
void port_TCardClient_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+VTABLE6B,VTABLE_TCardClient);g_w32(ctx,G_PLAYER_TABLE+(u32)g_s16(ctx,obj+CLIENT_SEAT)*4,0); /* clear this seat's registry slot */
        guest_call(ctx,PSO3_TObject_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);
    }ctx->gpr[3]=obj;
}

/** 80255508 PSO3_TCardCameraDirector_Dtor (22): destroy r3 card camera director; r4 signed deletion flag; return original object. */
void port_TCardCameraDirector_Dtor(CPUState* ctx){

    destroy6b(ctx,G_TCARDCAMERADIRECTOR_VTABLE,PSO3_TObject_Dtor);
}

/** 8025FA1C PSO3_TCardAIAnalysis_SetFlags3C_Thunk (9): set flag1 on r3 AI analysis record. */
void port_TCardAIAnalysis_SetFlags3C_Thunk(CPUState* ctx){

    guest_call(ctx,PSO3_TCardAIAnalysis_SetFlags3C,ctx->gpr[3],1);
}

/** 8026C004 PSO3_TFieldOccupancy_Dtor (22): destroy r3 field occupancy camera; r4 signed deletion flag. */
void port_TFieldOccupancy_Dtor(CPUState* ctx){

    destroy6b(ctx,G_TBATTLECAMERA_VTABLE,PSO3_TBattleCamera_Dtor);
}

/** 8026C0DC PSO3_TBattleCamera_CreateWithPos (29): initialize r3 battle camera position, unset target IDs and update its orbit. */
void port_TBattleCamera_CreateWithPos(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TBattleCamera_Create,obj);g_w32(ctx,obj+VTABLE6B,G_TBATTLECAMERA_VTABLE);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+BCAM_VEC_B8,G_BATTLE_CAMERA_INIT_VEC3);
    g_w32(ctx,obj+0xC4,0xFFFFFFFF);g_w32(ctx,obj+0xC8,0xFFFFFFFF);g_w32(ctx,obj+0xD4,0xFFFFFFFF);g_w32(ctx,obj+0xD8,0xFFFFFFFF);
    g_w32(ctx,obj+0xCC,0);g_w32(ctx,obj+0xD0,0);guest_call(ctx,PSO3_TBattleCamera_UpdateOrbitCamera,obj);ctx->gpr[3]=obj;
}

/** 80285828 PSO3_TCardMapData_ReleaseBuffers (28): release r3 map buffers/list entry and clear global active-map pointer when it matches. */
void port_TCardMapData_ReleaseBuffers(CPUState* ctx){

    u32 obj=ctx->gpr[3],p=g_u32(ctx,obj+MAPDATA_BUFFER);ctx->gpr[3]=p; /* free the map buffer */
    if(p){guest_call(ctx,PSO3_SysFreeIfNotNull_8002C674,p);g_w32(ctx,obj+MAPDATA_BUFFER,0);}
    p=g_u32(ctx,obj+MAPDATA_LIST_ENTRY);ctx->gpr[3]=p; /* release the list entry */
    if(p){guest_call(ctx,PSO3_List_MarkByKey_8004D720,p);g_w32(ctx,obj+MAPDATA_LIST_ENTRY,0);g_w32(ctx,obj+MAPDATA_LIST_AUX,0);}
    if(g_u32(ctx,SD6B(-0x4280))==obj)g_w32(ctx,SD6B(-0x4280),0);
}

/** 80289ECC PSO3_Battle_ValidateDeckEntry (33): validate all four deck counts against the remaining seat allowance; return comparison result. */
void port_Battle_ValidateDeckEntry(CPUState* ctx){

    u32 remaining=4-guest_call(ctx,PSO3_NameString_GetIfCardBattle),used=0;
    for(u32 seat=0;seat<PLAYER_COUNT6B;seat++){
        u32 count=guest_call(ctx,PSO3_Battle_ValidateDeckWithTable110,seat,1);
        if((s32)count>0)used+=count-1;
    }
    u32 total=used+guest_call(ctx,PSO3_Table110_Get_Thunk,2)+1;
    ctx->gpr[3]=(s32)total<=(s32)remaining;
}

/** 8029092C PSO3_TCardDetailPage_ApplyCardSpriteFlags (52): apply r3 card-page flags to card sprite and optional linked layout element. */
void port_TCardDetailPage_ApplyCardSpriteFlags(CPUState* ctx){

    u32 page=ctx->gpr[3],card=g_u32(ctx,page+DETAIL_SPRITE);ctx->gpr[3]=card;if(!card)return;
    guest_call(ctx,(g_u32(ctx,page+DETAIL_FLAGS)&1)?PSO3_CardObjFlags_Set20_8024F244:PSO3_AeFlags4_ClearE0,card+SPRITE_ELEM);
    card=g_u32(ctx,page+DETAIL_SPRITE);guest_call(ctx,(g_u32(ctx,page+DETAIL_FLAGS)&2)?PSO3_CardObjFlags_Set80:PSO3_Object_Clear4Bits678,card+SPRITE_ELEM);
    u32 ref=g_u32(ctx,page+DETAIL_LAYOUT_REF);ctx->gpr[3]=ref;if(!ref)return;
    u32 layer=g_u32(ctx,ref);ctx->gpr[3]=layer;if(!layer)return;
    if(g_u32(ctx,page+DETAIL_FLAGS)&4){card=g_u32(ctx,page+DETAIL_SPRITE);guest_call(ctx,PSO3_LayoutElem_SetAeSprite,layer+SPRITE_ELEM,g_u32(ctx,page+DETAIL_LAYOUT_SLOT),card?card+SPRITE_ELEM:0,0);}
    else guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,layer+SPRITE_ELEM,g_u32(ctx,page+DETAIL_LAYOUT_SLOT));
}

/** 80296CF0 PSO3_CardFlag_TestOrOwned (26): read r4 card flag from global flags when r3 is0 or from current game ownership otherwise. */
void port_CardFlag_TestOrOwned(CPUState* ctx){

    u32 mode=ctx->gpr[3],flag=ctx->gpr[4];
    if(!mode){guest_call(ctx,PSO3_GlobalFlag_TestBool,flag);return;}
    u32 data=guest_call(ctx,PSO3_GetCurrentGameData);if(!data){ctx->gpr[3]=0;return;}
    u32 value=guest_call(ctx,PSO3_CardBit_Read,data+GAMEDATA_CARD_COLLECTION,flag);ctx->gpr[3]=(s32)value<0?0:value;
}

/** 802A0BF0 PSO3_CardClient_GetRankForPlayer (38): check r3 signed player slot eligibility against other populated slots and player flags. */
void port_CardClient_GetRankForPlayer(CPUState* ctx){

    u32 index=ctx->gpr[3],player=guest_call(ctx,PSO3_CardClient_GetField18C,index);if(!player){ctx->gpr[3]=0;return;}
    s32 saved=g_s32(ctx,player+PLAYER_RANK_KEY),wanted=(s16)index;
    for(s32 i=0;i<PLAYER_COUNT6B;i++)if(i!=wanted){
        u32 other=guest_call(ctx,PSO3_CardClient_GetField18C,(u32)(s32)(s16)i);
        // The retail routine reloads the original player's field, not other's.
        if(other&&saved!=g_s32(ctx,player+PLAYER_RANK_KEY)){
            u32 block=guest_call(ctx,PSO3_Battle_GetPlayerBlock38_8022C75C,(u32)(s32)(s16)i);
            if(!g_s8(ctx,block+BLOCK_READY_FLAG)){ctx->gpr[3]=0;return;}
        }
    }ctx->gpr[3]=1;
}

/** 802A0DA0 PSO3_RankTable_LookupByScore (21): look up signed r3 score in nine rank threshold pairs, or return the default rank. */
void port_RankTable_LookupByScore(CPUState* ctx){

    s32 score=(s32)ctx->gpr[3];
    for(u32 i=0;i<9;i++){u32 at=G_RANK_TABLE+i*4;s32 threshold=g_s16(ctx,at);if(threshold<999&&score>=threshold){ctx->gpr[3]=(u32)g_s16(ctx,at+2);return;}}
    ctx->gpr[3]=(u32)g_s16(ctx,G_RANK_TABLE_DEFAULT);
}

/** 802A13EC PSO3_Identity_UpdateRatingField (21): update current identity rating from battle stats when both records exist. */
void port_Identity_UpdateRatingField(CPUState* ctx){

    u32 identity=guest_call(ctx,PSO3_GetCurrentIdentity_8011B56C,0xFFFF),stats=guest_call(ctx,PSO3_GetBattleStats,0);
    if(identity&&stats)g_w32(ctx,identity+IDENTITY_RATING,guest_call(ctx,PSO3_WinRating_Get_Thunk,stats));
}

/** 802A2098 PSO3_CardInventory_RecomputeGroupTotals (18): sum twenty byte counters for each of fifty inventory groups into its halfword total. */
void port_CardInventory_RecomputeGroupTotals(CPUState* ctx){

    u32 data=ctx->gpr[3];
    for(u32 group=0;group<50;group++){u32 sum=0;for(u32 i=0;i<20;i++)sum+=g_u8(ctx,data+INV_GROUP_COUNTERS+group*INV_GROUP_STRIDE+i);g_w16(ctx,data+INV_GROUP_TOTALS+group*2,sum);}
}

/** 802A9C70 PSO3_NameString_GetIfCardBattle (33): count populated player name strings, or return1 in special session mode2. */
void port_NameString_GetIfCardBattle(CPUState* ctx){

    if(g_u32(ctx,SD6B(-0x440C))==2){ctx->gpr[3]=1;return;}
    u32 count=0;for(u32 seat=0;seat<PLAYER_COUNT6B;seat++){
        u32 battle=guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C);if(guest_call(ctx,PSO3_NameString_Get,battle?0:1,seat))count++;
    }ctx->gpr[3]=count;
}

/** 802AB2B4 PSO3_TCAeLayPreDice_Create (20): allocate a pre-dice layer using r3/r4 constructor arguments; return layer or0. */
void port_TCAeLayPreDice_Create(CPUState* ctx){

    u32 parent=ctx->gpr[3],player=ctx->gpr[4],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0xF4); /* 0xF4 = sizeof(TCAeLayPreDice) */
    if(obj)obj=guest_call(ctx,PSO3_TCAeLayPreDice_Ctor,obj,parent,player);ctx->gpr[3]=obj;
}

/** 802AB7A8 PSO3_TCAeLayPreDice_Dtor (26): destroy r3 pre-dice layer subrecord and base; r4 is signed deletion flag. */
void port_TCAeLayPreDice_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){
        g_w32(ctx,obj+PREDICE_VTABLE_SUB,G_VT_TCAELAYPREDICE_SUB);guest_call(ctx,PSO3_SysFree_Thunk23_80214764,obj+PREDICE_RECORD,0xFFFFFFFF);
        guest_call(ctx,PSO3_TCAeFrm_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);
    }ctx->gpr[3]=obj;
}

/** 802ABA78 PSO3_TCAeLayPreDice_Ctor (46): construct r3 pre-dice layer with inherited r4/r5, initialize panel colors and player layout. */
void port_TCAeLayPreDice_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor);g_w32(ctx,obj+PREDICE_VTABLE_SUB,G_VT_TCAELAYPREDICE_SUB);
    guest_call(ctx,PSO3_Record_Clear10,obj+PREDICE_RECORD);guest_call(ctx,PSO3_TCFrameItem_SetClassName,obj,obj,G_STR_TCAE_LAY_PRE_DICE);guest_call(ctx,PSO3_TCAeFrm_SetHighlight,obj,0,0);
    u32 x=g_u32(ctx,GUEST_R2-0x3920),y=g_u32(ctx,GUEST_R2-0x391C);
    g_w32(ctx,obj+PREDICE_SCALE_X,x);g_w32(ctx,obj+PREDICE_SCALE_X2,x);g_w32(ctx,obj+PREDICE_SCALE_Y,y);g_w32(ctx,obj+PREDICE_SCALE_Y2,y);
    g_w32(ctx,obj+PREDICE_COLOR_B,0xFFFFFF);g_w32(ctx,obj+PREDICE_COLOR_A,0xFFFFFF);
    // lfs values remain live in f1/f0 across the layout helper call.
    ctx->fpr[1]=g_f32(ctx,GUEST_R2-0x3920);ctx->ps1[1]=ctx->fpr[1];ctx->fpr[0]=g_f32(ctx,GUEST_R2-0x391C);ctx->ps1[0]=ctx->fpr[0];
    guest_call(ctx,PSO3_TCAeLayPreDice_LayoutPanelForPlayer_802AB810,obj,g_u32(ctx,obj+PREDICE_PLAYER));g_w32(ctx,obj+PREDICE_LAYOUT_SCALE,g_u32(ctx,GUEST_R2-0x3920));
    guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+PREDICE_VTABLE_SUB)+0x2C),obj);ctx->gpr[3]=obj;
}

/** 802CB32C PSO3_CardFlag_TestOrOwned_Thunk (15): test r4 card category0..4 through ownership/global flag selector r3. */
void port_CardFlag_TestOrOwned_Thunk(CPUState* ctx){

    s32 category=(s32)ctx->gpr[4];if(category<0||category>=5){ctx->gpr[3]=0;return;}
    guest_call(ctx,PSO3_CardFlag_TestOrOwned,ctx->gpr[3],(u32)category+0x1B59);
}

/** 802CF9A4 PSO3_Battle_GetCardIdFromPlayerSub8C (36): find the first current player card in r3 sentinel-terminated descriptor list; return record pointer. */
void port_Battle_GetCardIdFromPlayerSub8C(CPUState* ctx){

    u32 list=ctx->gpr[3],found=0;
    for(u32 seat=0;seat<PLAYER_COUNT6B&&!found;seat++){
        u32 sub=guest_call(ctx,PSO3_Battle_GetPlayerSub8C,seat);if(!sub)continue;
        s32 id=(s16)guest_call(ctx,PSO3_CardRef_ToCardId_801E9C00,(u32)g_s16(ctx,sub));
        for(u32 at=list;g_s16(ctx,at)!=-1;at+=CARD_RECORD_STRIDE6B)if(g_s16(ctx,at)==id){found=at;break;}
    }ctx->gpr[3]=found;
}

/** 802D0E80 PSO3_TEnvMapModelRenderer_Dtor (22): destroy r3 environment-map model renderer with r4 signed deletion flag. */
void port_TEnvMapModelRenderer_Dtor(CPUState* ctx){

    destroy6b(ctx,G_OBJ22_VTABLE_ADDR,PSO3_TObject_Dtor);
}

/** 802D1F7C PSO3_TCFigureEffect_CreateFromCardSlot (26): create effect r4 at r3 figure position when its card-slot model exists. */
void port_TCFigureEffect_CreateFromCardSlot(CPUState* ctx){

    u32 figure=ctx->gpr[3],kind=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    u32 slot=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,figure,0xFFFFFFFF);u32 item=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,slot),model=guest_call(ctx,PSO3_Object_Get66e0,item);
    if(model){guest_call(ctx,PSO3_Vec3_Copy_ThunkB,figure,sp+STK_POS);guest_call(ctx,PSO3_TCFigureEffect_Create,model,kind,sp+STK_POS);}else ctx->gpr[3]=0;
    port_frame_leave(ctx,0x30);
}

/** 802D1FE4 PSO3_TCFigureEffect_Create (22): allocate a figure effect using r3 model, r4 kind and r5 position; return effect or0. */
void port_TCFigureEffect_Create(CPUState* ctx){

    u32 model=ctx->gpr[3],kind=ctx->gpr[4],pos=ctx->gpr[5],obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x3C);
    if(obj)obj=guest_call(ctx,PSO3_TCFigureEffect_Ctor,obj,model,kind,pos);ctx->gpr[3]=obj;
}

/** 802D2788 PSO3_TCFigureEffect_Dtor (27): release r3 figure effect payload before base destruction; r4 signed deletion flag. */
void port_TCFigureEffect_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE6B,VTABLE_TCFigureEffect);
        u32 payload=g_u32(ctx,obj+EFFECT_PAYLOAD);ctx->gpr[3]=payload;if(payload)guest_call(ctx,PSO3_OperatorDelete_800A546C,payload);
        guest_call(ctx,PSO3_TObject_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);
    }ctx->gpr[3]=obj;
}

/** 802F14BC PSO3_MapMsg_HasAnyDialogue (21): return whether any of three map dialogue sets contains a nonnegative message ID. */
void port_MapMsg_HasAnyDialogue(CPUState* ctx){

    for(u32 group=0;group<3;group++)for(u32 i=0;i<13;i++)if(g_s16(ctx,G_GAME_STATE+MAPMSG_RECORDS+group*MAPMSG_GROUP_STRIDE+i*MAPMSG_RECORD_SIZE)>=0){ctx->gpr[3]=1;return;}
    ctx->gpr[3]=0;
}

/** 8030A290 PSO3_CardCollection_CountObtainable_Thunk (21): count obtainable cards for r3 collection and r4 selector; return whether counts match. */
void port_CardCollection_CountObtainable_Thunk(CPUState* ctx){

    u32 data=ctx->gpr[3],selector=ctx->gpr[4];if(!data){ctx->gpr[3]=0;return;}
    u32 sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_CardCollection_CountObtainable,data,sp+STK_COUNT_OUT_A,sp+STK_COUNT_OUT_B,sp+STK_COUNT_OUT_C,selector);
    ctx->gpr[3]=g_u32(ctx,sp+STK_COUNT_OUT_B)==g_u32(ctx,sp+STK_COUNT_OUT_C);port_frame_leave(ctx,0x20);
}

/** 8030D25C PSO3_CardReward_ShuffleResult_Thunk (18): shuffle r3 reward result r4 signed times, preserving random draw order. */
void port_CardReward_ShuffleResult_Thunk(CPUState* ctx){

    u32 result=ctx->gpr[3];s32 times=(s32)ctx->gpr[4];for(s32 i=0;i<times;i++)guest_call(ctx,PSO3_CardReward_ShuffleResult,result);
}

/** 8030DC04 PSO3_CardReward_ClearResult (10): clear the sixty-byte reward result at r3 using original memset. */
void port_CardReward_ClearResult(CPUState* ctx){

    guest_call(ctx,SDK_memset,ctx->gpr[3],0,0x3C);
}

/** 803152C4 PSO3_TCardLogo_Dtor (22): destroy r3 card logo with r4 signed deletion flag. */
void port_TCardLogo_Dtor(CPUState* ctx){

    destroy6b(ctx,VTABLE_TCardLogo,PSO3_TObject_Dtor);
}

/** 80315414 PSO3_TCardLogo_Ctor (54): construct r3 card logo with parent r4 and type r5, attach AE layer and start fade. */
void port_TCardLogo_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3],type=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60);
    g_w32(ctx,obj+VTABLE6B,VTABLE_TCardLogo);g_w32(ctx,obj,g_u32(ctx,SD6B(-0x6488)));
    g_w32(ctx,obj+LOGO_FIELD_20,0);g_w32(ctx,obj+LOGO_FIELD_1C,0);g_w32(ctx,obj+LOGO_FIELD_24,0);guest_call(ctx,PSO3_Scene_InitGlobals,1);
    u32 owner=g_u32(ctx,obj+LOGO_OWNER),layer=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xA4);
    if(layer){u32 resource=guest_call(ctx,PSO3_Object_Get38C,owner);guest_call(ctx,PSO3_TAeLayer_Ctor,layer,obj,resource,g_u32(ctx,LOGO_TYPE_TABLE+type*4),0x40);}
    u32 fade=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x4C);if(fade)fade=guest_call(ctx,PSO3_TObj8047f230_Ctor,fade,obj);
    g_w32(ctx,obj+LOGO_FADE,fade);guest_call(ctx,PSO3_UiFade_Start,fade,1,0x14);g_w32(ctx,obj+LOGO_FIELD_1C,0);ctx->gpr[3]=obj;
}
