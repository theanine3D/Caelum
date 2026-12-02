/* Battle batch9: shared PAL battle lifecycle, map/card records and requests.
 * All source-disc regions use these guest-memory functions. */
#include "port.h"
#include "leafops.h"
enum { OBJECT_VTABLE9=0x18, REQUEST_VTABLE9=8, REQUEST_FINISHED9=0x14,
       REQUEST_RESULT9=0x1C, REQUEST_VALUE9=0x20 };
/* Field offsets of the objects handled in this file. */
enum {
    REQUEST_STATE9=0x14,        /* generic request: 1 = waiting, 2 = reply accepted */
    REQUEST_FIELD18_9=0x18,     /* request field, cleared by the constructors */
    SCENARIO_VALUE_ALT2=0x78,   /* current-scenario field read by Alt2 */
    SCENARIO_VALUE_ALT3=0x7C,   /* current-scenario field read by Alt3 */
    AEPKG_OWNER_HANDLE=0x64,    /* map-selector owner: AE package handle */
    TURNLAYER_VTABLE=0x88,      /* TCAeLayTurn: class table written by ctor/dtor */
    TURNLAYER_FLOAT_A=0x64,     /* TCAeLayTurn: float set from the pool (opacity) */
    TURNLAYER_FLOAT_B=0x48,     /* TCAeLayTurn: same float as FLOAT_A */
    TURNLAYER_COUNT=0xEC,       /* TCAeLayTurn: initial 100 */
    TURNLAYER_FLAGS_F0=0xF0,    /* TCAeLayTurn: initial 0 */
    OUTCOME_CHILD_A=0x88,       /* TPostBattleOutcome: child deleted via MarkForDelete */
    OUTCOME_WINDOW=0x90,        /* TPostBattleOutcome: child window closed */
    DETAILPAGE_CHILD_FIRST=0x24,/* TCardDetailPage: first child slot */
    DETAILPAGE_CHILD_LAST=0x28, /* TCardDetailPage: last child slot */
    DETAILPAGE_SPRITE_FLAGS=0xF0, /* TCardDetailPage: sprite flags (bit1 set, bit0 cleared) */
    MAPDATA_HEADER_BYTE_A=8,    /* map header: signed byte copied to output+0 */
    MAPDATA_HEADER_BYTE_B=9,    /* map header: signed byte copied to output+2 */
    CARDMAP_PENDING_HANDLE=0x5A44, /* TCardMapData: pending map handle */
    PACKET_SIZE_BYTE=1,         /* packet header: size byte */
    PACKET_COMMAND=4,           /* packet header: command byte */
    SEQ_PACKET_SEQ_ID=8,        /* AllocSeqId packet: sequence id (sp+0x10 = sp+8+8) */
    SEQ_PACKET_INDEX=0x10,      /* AllocSeqId packet: object index halfword (sp+0x18) */
    SEQ_OBJECT_INDEX=0x1C,      /* object: index halfword sent in the packet */
    GAME_CARDMODULE_STATUS=0x16C, /* TCGame: card-module init status */
    ACTPOOL_VTABLE=0x2C,        /* TActionPool: class table */
    ACTPOOL_BUFFER=0x24,        /* TActionPool: buffer freed on destroy */
    OBJECT_LINK_A8=0xA8,        /* object: link to player object / owner */
    ACTREC_PLAYER=0x50,         /* action record: player byte (record sp+8 -> sp+0x58) */
    ACTREC_FIELD_7C=0x7C,       /* active record: event subcode */
    REPLY_RESULT_6C=0x6C,       /* reply record: result value */
    MAPDATA_NAME_BLOCK=0xC,     /* map header: 0x100-byte block copied to output+4 */
    MAPDATA_TAIL_BLOCK=0x10C,   /* map header: 0xC-byte block copied to output+0x104 */
    MAPDATA_OUT_NAME_BLOCK=4,   /* map header copy: 0x100-byte block */
    MAPDATA_OUT_TAIL_BLOCK=0x104, /* map header copy: 0xC-byte block */
    DEMO_PACKET_RECORD=0x134,   /* replay record packet: embedded record (see AREC_FIELD_134 in battle/action_pool.c) */
    PKT_PLAYER_BYTE=0x10,       /* packet: signed player-slot byte */
    PKT_COUNT_S16=0xC,          /* buffer packet: signed data count */
    PKT_BUFFER_DATA=0x10,       /* buffer packet: data pointer slot */
    BUILDSTAMP_TERMINATOR=0x3F  /* build-stamp string slot: last byte, forced to 0 */
};
enum { STK_TURN_PACKET=8, STK_ACTION_RECORD=8 };
static void destroy9(CPUState* ctx,u32 object,u32 flag,u32 base,u32 release){
    guest_call(ctx,base,object,0);
    if((s16)flag>0)guest_call(ctx,release,object);
}
static u32 create9(CPUState* ctx,u32 allocator,u32 size,u32 ctor,u32 parent){
    u32 object=guest_call(ctx,allocator,size);
    return object?guest_call(ctx,ctor,object,parent):0;
}

/** 802CBF20 PSO3_Battle_PlayerHasFlagIfMode2 (14 instructions): return player0 flag4 in battle mode2, otherwise true; no input arguments. */
void port_Battle_PlayerHasFlagIfMode2(CPUState* ctx){
    if(guest_call(ctx,PSO3_Battle_Is440cEq2))guest_call(ctx,PSO3_Battle_PlayerHasFlag4_801EA788,0);
    else ctx->gpr[3]=1;
}

/** 802CBD1C PSO3_Scenario_GetCurrentIfBattleMode2Alt2 (14 instructions): return current-scenario field in battle mode2, otherwise0; no input arguments. */
void port_Scenario_GetCurrentIfBattleMode2Alt2(CPUState* ctx){
    if(!guest_call(ctx,PSO3_Battle_Is440cEq2)){ctx->gpr[3]=0;return;}
    u32 scenario=guest_call(ctx,PSO3_Scenario_GetCurrent);
    ctx->gpr[3]=g_u32(ctx,scenario+SCENARIO_VALUE_ALT2);
}

/** 802CBCE4 PSO3_Scenario_GetCurrentIfBattleMode2Alt3 (14 instructions): return current-scenario field in battle mode2, otherwise0; no input arguments. */
void port_Scenario_GetCurrentIfBattleMode2Alt3(CPUState* ctx){
    if(!guest_call(ctx,PSO3_Battle_Is440cEq2)){ctx->gpr[3]=0;return;}
    u32 scenario=guest_call(ctx,PSO3_Scenario_GetCurrent);
    ctx->gpr[3]=g_u32(ctx,scenario+SCENARIO_VALUE_ALT3);
}

/** 802CB640 PSO3_GlobalFlag_TestIfBattleMode2 (22 instructions): test side-specific scenario flag only in battle mode2; Arkz side1 bypasses the test. */
void port_GlobalFlag_TestIfBattleMode2(CPUState* ctx){
    if(!guest_call(ctx,PSO3_Battle_Is440cEq2)){ctx->gpr[3]=1;return;}
    s32 side=g_s32(ctx,G_STORY_SIDE_WORD);
    if(side==1)ctx->gpr[3]=1;
    else guest_call(ctx,PSO3_GlobalFlag_TestBool,side==0?0x1388:0x1389);
}

/** 802B9678 PSO3_AePackage_CreateForCbMapSel (21 instructions): allocate the map-selector AE package owned by r3; store handle at owner+64. */
void port_AePackage_CreateForCbMapSel(CPUState* ctx){
    u32 owner=ctx->gpr[3],package=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x5C);
    if(package)package=guest_call(ctx,PSO3_AePackage_Ctor,package,owner,G_STR_CBMAPSEL,0);
    g_w32(ctx,owner+AEPKG_OWNER_HANDLE,package);
}

/** 802B5DD0 PSO3_TCAeLayTurn_Ctor (30 instructions): construct turn UI layer r3 with inherited r4/r5; return the layer. */
void port_TCAeLayTurn_Ctor(CPUState* ctx){
    u32 layer=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor);
    g_w32(ctx,layer+TURNLAYER_VTABLE,G_VT_TCAELAYTURN);
    guest_call(ctx,PSO3_TCFrameItem_SetClassName,layer,layer,G_STR_TCAE_LAY_TURN);
    float opacity=g_f32(ctx,GUEST_R2-0x3820);
    g_w32(ctx,layer+TURNLAYER_FLOAT_A,lf_f32bits(opacity));g_w32(ctx,layer+TURNLAYER_FLOAT_B,lf_f32bits(opacity));
    guest_call(ctx,PSO3_TCAeFrm_SetSecondaryOwner_80212A30,layer,1);
    g_w32(ctx,layer+TURNLAYER_COUNT,100);g_w32(ctx,layer+TURNLAYER_FLAGS_F0,0);ctx->gpr[3]=layer;
}

/** 802B5D78 PSO3_TCAeLayTurn_Dtor (22 instructions): destroy turn layer r3; r4 signed deletion flag; return original object. */
void port_TCAeLayTurn_Dtor(CPUState* ctx){
    u32 layer=ctx->gpr[3],flag=ctx->gpr[4];
    if(layer){g_w32(ctx,layer+TURNLAYER_VTABLE,G_VT_TCAELAYTURN);destroy9(ctx,layer,flag,PSO3_TCAeFrm_Dtor,PSO3_SysFree_8002C634);}
    ctx->gpr[3]=layer;
}

/** 802B5910 PSO3_TCAeLayTurn_Create (20 instructions): allocate a turn layer using parent r3 and layer parameter r4; return object or0. */
void port_TCAeLayTurn_Create(CPUState* ctx){
    u32 parent=ctx->gpr[3],parameter=ctx->gpr[4],layer=guest_call(ctx,PSO3_SysAlloc_8002C654,0xF4);
    ctx->gpr[3]=layer?guest_call(ctx,PSO3_TCAeLayTurn_Ctor,layer,parent,parameter):0;
}

/** 802AA200 PSO3_RuleFlags_TestViaThunk (25 instructions): return false if any of four players has required rule1 but fails the second rule check. */
void port_RuleFlags_TestViaThunk(CPUState* ctx){
    for(u32 player=0;player<4;player++){
        if(guest_call(ctx,PSO3_RuleFlags_Test,player,1)&&!guest_call(ctx,PSO3_RuleFlags_Test_Thunk,player)){
            ctx->gpr[3]=0;return;
        }
    }
    ctx->gpr[3]=1;
}

/** 802AA18C PSO3_Battle_TestRuleFlagsForLocalPlayer (29 instructions): same rule check for nonlocal players; re-query the local player each iteration. */
void port_Battle_TestRuleFlagsForLocalPlayer(CPUState* ctx){
    for(u32 player=0;player<4;player++){
        s32 local=(s16)guest_call(ctx,PSO3_Battle_GetLocalPlayerIndex);
        if((s32)player!=local&&guest_call(ctx,PSO3_RuleFlags_Test,player,1)&&!guest_call(ctx,PSO3_RuleFlags_Test_Thunk,player)){
            ctx->gpr[3]=0;return;
        }
    }
    ctx->gpr[3]=1;
}

/** 802A7544 PSO3_TPostBattleOutcome_Dtor (37 instructions): close post-battle outcome children, clear flag4 and destroy r3; r4 deletion flag. */
void port_TPostBattleOutcome_Dtor(CPUState* ctx){
    u32 object=ctx->gpr[3],flag=ctx->gpr[4];
    if(object){
        g_w32(ctx,object+OBJECT_VTABLE9,G_RATING_END_VTABLE);
        u32 child=g_u32(ctx,object+OUTCOME_CHILD_A);
        if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,object+OUTCOME_CHILD_A,0);}
        child=g_u32(ctx,object+OUTCOME_WINDOW);
        if(child){guest_call(ctx,PSO3_Window_Close,child);g_w32(ctx,object+OUTCOME_WINDOW,0);}
        guest_call(ctx,PSO3_Global_ClearBits2,4);destroy9(ctx,object,flag,PSO3_TCCMenuSeqBase_Dtor,PSO3_Heap_Free);
    }
    ctx->gpr[3]=object;
}

/** 802A74EC PSO3_CardModule_GetCardUi_Start (22 instructions): start reward-card UI, reset four globals; no input arguments; final r3 is16. */
void port_CardModule_GetCardUi_Start(CPUState* ctx){
    s32 player=(s16)guest_call(ctx,PSO3_Battle_GetLocalPlayerIndex);
    guest_call(ctx,PSO3_Window_ApplyDefaultPreset,(u32)player);guest_call(ctx,PSO3_Object_SetStateBit2);
    guest_call(ctx,PSO3_TCCGetCardCtrl_DrawNoOp2);guest_call(ctx,PSO3_OperatorNew_Thunk4);
    for(u32 i=0;i<4;i++)g_w32(ctx,G_RATING_DISPLAY_TABLE+i*4,0);
    ctx->gpr[3]=16;
}

/** 802A74C8 PSO3_CardModule_GetCardUi_End (9 instructions): shut down reward-card UI in original callback order; no input arguments. */
void port_CardModule_GetCardUi_End(CPUState* ctx){
    guest_call(ctx,PSO3_TCCGetCardCtrl_DrawNoOp);guest_call(ctx,PSO3_OperatorDelete_Thunk4);
}

/** 802A7480 PSO3_Battle_ApplyEndRatingsWithAlloc (18 instructions): allocate end-ratings controller with parent r3; return controller or0. */
void port_Battle_ApplyEndRatingsWithAlloc(CPUState* ctx){
    u32 parent=ctx->gpr[3];ctx->gpr[3]=create9(ctx,PSO3_Heap_Alloc_80134514,0xBC,PSO3_Battle_ApplyEndRatings,parent);
}

/** 802A23BC PSO3_CardCount_DumpAll (36 instructions): dump all753 card counts for player r3 into r4, unscrambling and re-scrambling the stats. */
void port_CardCount_DumpAll(CPUState* ctx){
    u32 player=ctx->gpr[3],output=ctx->gpr[4];
    for(u32 i=0;i<0x2F1;i++)g_w32(ctx,output+i*4,0);
    u32 stats=guest_call(ctx,PSO3_GetBattleStats,player);
    if(!stats){ctx->gpr[3]=0;return;}
    guest_call(ctx,PSO3_BattleStats_Unscramble,stats);
    for(u32 card=0;card<=0x2F0;card++){
        u32 count=guest_call(ctx,PSO3_CardCount_Get,stats,card);g_w32(ctx,output+card*4,count);
    }
    guest_call(ctx,PSO3_BattleStats_Scramble,stats);ctx->gpr[3]=1;
}

/** 80296E38 PSO3_CardMode16_Result_End (16 instructions): end result mode: shortcuts, window/audio cleanup, then reverse initialization table. */
void port_CardMode16_Result_End(CPUState* ctx){
    guest_call(ctx,PSO3_ShortCut_Call15481cIfActive);guest_call(ctx,PSO3_Object_ClearStateBitsC);
    guest_call(ctx,PSO3_Window_ApplyPreset_ThunkA,g_u32(ctx,G_GAME_HUD_SEAT));guest_call(ctx,PSO3_Adx_StopAll);
    guest_call(ctx,PSO3_InitTable_RunReverse,G_PTR_CARD_MODULE_MOD_TEX_VARIANT1_START,0x28);
}

/** 80291228 PSO3_TCardDetailPage_Dtor (35 instructions): delete two card-detail children and destroy r3; r4 signed deletion flag. */
void port_TCardDetailPage_Dtor(CPUState* ctx){
    u32 object=ctx->gpr[3],flag=ctx->gpr[4];
    if(object){
        g_w32(ctx,object+OBJECT_VTABLE9,G_DECKCARDVIEW_VTABLE);
        for(u32 at=DETAILPAGE_CHILD_FIRST;at<=DETAILPAGE_CHILD_LAST;at+=4){
            u32 child=g_u32(ctx,object+at);
            if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,object+at,0);}
        }
        destroy9(ctx,object,flag,PSO3_TObject_Dtor,PSO3_Heap_Free);
    }
    ctx->gpr[3]=object;
}

/** 8028F5BC PSO3_BattleEntry_BuildSlotTable_Thunk (11 instructions): build the global battle-entry slot table, then enable bit2. */
void port_BattleEntry_BuildSlotTable_Thunk(CPUState* ctx){
    guest_call(ctx,PSO3_BattleEntry_BuildSlotTable,G_RESULT_TABLE);guest_call(ctx,PSO3_Global_Set4080Bit2);
}

/** 80285D28 PSO3_MapData_ExtractHeader (25 instructions): copy map header r3 to r4, sign-extending two bytes and preserving memcpy calls. */
void port_MapData_ExtractHeader(CPUState* ctx){
    u32 source=ctx->gpr[3],output=ctx->gpr[4];
    g_w16(ctx,output,(u32)g_s8(ctx,source+MAPDATA_HEADER_BYTE_A));g_w16(ctx,output+2,(u32)g_s8(ctx,source+MAPDATA_HEADER_BYTE_B));
    guest_call(ctx,PSO3_Nj_MemCopy_8038CED4,output+MAPDATA_OUT_NAME_BLOCK,source+MAPDATA_NAME_BLOCK,0x100);
    guest_call(ctx,PSO3_Nj_MemCopy_8038CED4,output+MAPDATA_OUT_TAIL_BLOCK,source+MAPDATA_TAIL_BLOCK,0xC);
}

/** 80285C30 PSO3_MapData_BuildFilename (27 instructions): build localized map filename in r4 for signed r6 index; r3/r5 ignored; return success. */
void port_MapData_BuildFilename(CPUState* ctx){
    u32 output=ctx->gpr[4];s32 index=(s32)ctx->gpr[6];g_w8(ctx,output,0);
    if(index<=0){ctx->gpr[3]=0;return;}
    u32 suffix=guest_call(ctx,PSO3_Lang_GetFileSuffix,5);
    ctx->cr&=~0x02000000u;
    guest_call(ctx,SDK_sprintf,output,G_STR_PCT_S_M_PCT_06DP_PCT_S_BIN,g_u32(ctx,G_MAP_FILENAME_PREFIX),(u32)index,suffix);
    ctx->gpr[3]=1;
}

/** 802857F4 PSO3_TCardMapData_ReleaseBuffers_Thunk (13 instructions): release map buffers for r3, then clear its pending map handle at5A44. */
void port_TCardMapData_ReleaseBuffers_Thunk(CPUState* ctx){
    u32 map=ctx->gpr[3];guest_call(ctx,PSO3_TCardMapData_ReleaseBuffers,map);g_w32(ctx,map+CARDMAP_PENDING_HANDLE,0);
}

/** 802853E0 PSO3_TCardDetailPage_ApplyCardSpriteFlags_Thunk (14 instructions): set card-detail sprite flag2, clear flag1, then apply sprite flags for r3. */
void port_TCardDetailPage_ApplyCardSpriteFlags_Thunk(CPUState* ctx){
    u32 object=ctx->gpr[3];g_w32(ctx,object+DETAILPAGE_SPRITE_FLAGS,g_u32(ctx,object+DETAILPAGE_SPRITE_FLAGS)|2);
    g_w32(ctx,object+DETAILPAGE_SPRITE_FLAGS,g_u32(ctx,object+DETAILPAGE_SPRITE_FLAGS)&~1u);guest_call(ctx,PSO3_TCardDetailPage_ApplyCardSpriteFlags,object);
}

/** 8027A684 PSO3_TAeScrollBar_Dtor (22 instructions): destroy r3 with r4 signed deletion flag; reset derived vtable first and return original object. */
void port_TAeScrollBar_Dtor(CPUState* ctx){
    u32 object=ctx->gpr[3],flag=ctx->gpr[4];
    if(object){g_w32(ctx,object+OBJECT_VTABLE9,VTABLE_TAeScrollBar);destroy9(ctx,object,flag,PSO3_TObject_Dtor,PSO3_Heap_Free);}
    ctx->gpr[3]=object;
}

/** 8026CDE0 PSO3_TObjKazariCard_Dtor (22 instructions): destroy r3 with r4 signed deletion flag; reset derived vtable first and return original object. */
void port_TObjKazariCard_Dtor(CPUState* ctx){
    u32 object=ctx->gpr[3],flag=ctx->gpr[4];
    if(object){g_w32(ctx,object+OBJECT_VTABLE9,VTABLE_TObjKazariCard);destroy9(ctx,object,flag,PSO3_TObjFieldBase_Dtor,PSO3_Heap_Free);}
    ctx->gpr[3]=object;
}

/** 801F06FC PSO3_TCardRequestIdle_Dtor (22 instructions): destroy r3 with r4 signed deletion flag; reset derived vtable first and return original object. */
void port_TCardRequestIdle_Dtor(CPUState* ctx){
    u32 object=ctx->gpr[3],flag=ctx->gpr[4];
    if(object){g_w32(ctx,object+REQUEST_VTABLE9,G_TCARDREQUESTIDLE_VTABLE);destroy9(ctx,object,flag,PSO3_TCardRequestBase_Dtor,PSO3_SysFree_8002C634);}
    ctx->gpr[3]=object;
}

/** 801DF0D8 PSO3_TCMapFolder_ManageAfterDisp_Dtor (22 instructions): destroy r3 with r4 signed deletion flag; reset derived vtable first and return original object. */
void port_TCMapFolder_ManageAfterDisp_Dtor(CPUState* ctx){
    u32 object=ctx->gpr[3],flag=ctx->gpr[4];
    if(object){g_w32(ctx,object+OBJECT_VTABLE9,VTABLE_TCMapFolder_ManageAfterDisp);destroy9(ctx,object,flag,PSO3_TObject_Dtor,PSO3_Heap_Free);}
    ctx->gpr[3]=object;
}

/** 80255338 PSO3_BattleHud_Destroy (30 instructions): delete four battle HUD children, apply four window presets, then release HUD allocation. */
void port_BattleHud_Destroy(CPUState* ctx){
    for(u32 player=0;player<4;player++){
        u32 slot=G_AI_PLAYER_TABLE+player*4,child=g_u32(ctx,slot);
        if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,slot,0);}
    }
    for(u32 player=0;player<4;player++)guest_call(ctx,PSO3_Window_ApplyPreset_b,player);
    guest_call(ctx,PSO3_SysFreeIfNotNullViaThunk5);
}

/** 80252F44 PSO3_TCardCameraDirector_SetModeAndPos2 (37 instructions): set camera r3 to modeA/B from r4; copy r5 position, f1 distance and r6 halfword parameter. */
void port_TCardCameraDirector_SetModeAndPos2(CPUState* ctx){
    u32 camera=ctx->gpr[3],alternate=ctx->gpr[4],position=ctx->gpr[5],parameter=ctx->gpr[6];
    float distance=(float)ctx->fpr[1];u32 object=g_u32(ctx,G_AI_PLAYER_TABLE+camera*4);
    if(object)guest_call(ctx,PSO3_TCardCameraDirector_SetCameraMode,object,alternate?0xA:0xB);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,G_CARD_CAMERA_POSITIONS+camera*12,position);
    g_w32(ctx,G_CARD_CAMERA_DISTANCES+camera*4,lf_f32bits(distance));g_w16(ctx,G_CARD_CAMERA_PARAMS+camera*2,parameter);
}

/** 8023D6B0 PSO3_CardTable_Init (39 instructions): recreate32 card-table roots, clear the database handle, then load the card database. */
void port_CardTable_Init(CPUState* ctx){
    for(u32 i=0;i<32;i++){
        u32 slot=G_CARD_HASH_TABLE+i*4,object=g_u32(ctx,slot);
        if(object){guest_call(ctx,g_u32(ctx,g_u32(ctx,object+OBJECT_VTABLE9)+8),object,1);g_w32(ctx,slot,0);}
        object=create9(ctx,PSO3_Heap_Alloc_80134514,0x1C,PSO3_TObject_Ctor_80134A60,0);g_w32(ctx,slot,object);
    }
    g_w32(ctx,G_CARD_TABLE_COUNT,0);guest_call(ctx,PSO3_CardDB_LoadFromPRS);
}

/** 80232E34 PSO3_CardMode00_UnguisLapis_End (16 instructions): end initial battle mode in original order: audio, textures, HUD, scene and reverse table. */
void port_CardMode00_UnguisLapis_End(CPUState* ctx){
    guest_call(ctx,PSO3_Adx_StopAll);guest_call(ctx,PSO3_Tex_ReleaseInfoDsp);guest_call(ctx,PSO3_Tex_ReleaseCardWindow);
    guest_call(ctx,PSO3_BattleHud_Destroy);guest_call(ctx,PSO3_Scene_CurrentSub_Call4adbc);guest_call(ctx,PSO3_InitTable_RunReverse,G_PTR_CARD_MODULE_WEAPON_RANDOM_START_A9B0,0x48);
}

/** 80231388 PSO3_TCardDemo_RecordPacketCtor (18 instructions): initialize replay record packet r3, then clear its embedded record; return packet. */
void port_TCardDemo_RecordPacketCtor(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_Packet_Init,packet);
    g_w8(ctx,packet+PACKET_COMMAND,0x13);g_w8(ctx,packet+PACKET_SIZE_BYTE,0xAF);
    guest_call(ctx,PSO3_Record0d_Clear,packet+DEMO_PACKET_RECORD);ctx->gpr[3]=packet;
}

/** 80231318 PSO3_TCardDemo_SendRecord (13 instructions): byte-swap replay packet r3 then send it; network side effect. */
void port_TCardDemo_SendRecord(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2_Thunk9,packet);guest_call(ctx,PSO3_Packet_Send,packet);
}

/** 80230380 PSO3_CardMode_ExitCardGame (33 instructions): exit card game: delete12 player objects and reset area/session state. */
void port_CardMode_ExitCardGame(CPUState* ctx){
    g_w8(ctx,G_SPAWN_PENDING,1);
    for(u32 slot=0;slot<12;slot++){
        u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,slot);
        if(player)guest_call(ctx,g_u32(ctx,g_u32(ctx,player+OBJECT_VTABLE9)+8),player,1);
    }
    g_w8(ctx,G_CARDMODE_LAST_SCENE,g_u8(ctx,G_SCENE_ID_BYTE));
    guest_call(ctx,PSO3_AreaRef_SetArea,G_AREA_REF,0,0);guest_call(ctx,PSO3_Global_Set5ec8One);
}

/** 8022E404 PSO3_BattlePkt_Init1D (16 instructions): initialize battle packet r3 as command1D,size4; return packet. */
void port_BattlePkt_Init1D(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_Packet_Init,packet);
    g_w8(ctx,packet+PACKET_COMMAND,0x1D);g_w8(ctx,packet+PACKET_SIZE_BYTE,4);ctx->gpr[3]=packet;
}

/** 8022CE90 PSO3_Battle_RefreshPlayersWithSwapped (20 instructions): swap packet r3, copy its8-byte entry into signed player slot, then refresh players. */
void port_Battle_RefreshPlayersWithSwapped(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And32Alt32,packet);
    s32 player=g_s8(ctx,packet+PKT_PLAYER_BYTE);
    guest_call(ctx,PSO3_Copy8Bytes,G_BATTLE_PLAYER_PACKET8_TABLE+(u32)player*8,packet+8);guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}

/** 8022CD3C PSO3_Battle_AllocSeqId_Thunk2 (21 instructions): allocate sequence ID and send stack packet carrying r3 object index1C; return ID. */
void port_Battle_AllocSeqId_Thunk2(CPUState* ctx){
    u32 object=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    guest_call(ctx,PSO3_Packet_Init_Thunk8,sp+STK_TURN_PACKET);u32 sequence=guest_call(ctx,PSO3_Battle_AllocSeqId4430);
    g_w32(ctx,sp+STK_TURN_PACKET+SEQ_PACKET_SEQ_ID,sequence);g_w16(ctx,sp+STK_TURN_PACKET+SEQ_PACKET_INDEX,(u32)g_s16(ctx,object+SEQ_OBJECT_INDEX));
    guest_call(ctx,PSO3_Packet_Send_Thunk10,sp+STK_TURN_PACKET);ctx->gpr[3]=sequence;port_frame_leave(ctx,0x30);
}

/** 8022C3C8 PSO3_Battle_IsPlayerEntryValid_Thunk (33 instructions): return whether valid player entries meet the signed required count; false for nonpositive count. */
void port_Battle_IsPlayerEntryValid_Thunk(CPUState* ctx){
    if(g_s8(ctx,G_GAME_DICE_CHARGE_LIMITS)<=0){ctx->gpr[3]=0;return;}
    s32 valid=0;for(u32 player=0;player<4;player++)if(guest_call(ctx,PSO3_Battle_IsPlayerEntryValid,player))++valid;
    ctx->gpr[3]=valid>=g_s8(ctx,G_GAME_DICE_CHARGE_LIMITS);
}

/** 8022B778 PSO3_BattleEvent_QueueTurnRecord (30 instructions): swap and queue incoming turn record r3, push type3 action and refresh; preserves callback order. */
void port_BattleEvent_QueueTurnRecord(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2_Thunk33,packet);
    s32 count=g_s32(ctx,G_ASSIST_TURN_RECORD_COUNT);
    if(count<64){
        guest_call(ctx,PSO3_Struct14_CopyMixed,G_ASSIST_TABLE+(u32)count*0x14,packet+8);
        g_w32(ctx,G_ASSIST_TURN_RECORD_COUNT,g_u32(ctx,G_ASSIST_TURN_RECORD_COUNT)+1);
    }
    if(g_u8(ctx,packet+8)==3)guest_call(ctx,PSO3_ActionRecordQueue_PushFromObj,(u32)g_s8(ctx,packet+9));
    guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}

/** 8022B714 PSO3_CardMode_ChangeAndExit (23 instructions): swap mode packet r3; code0 selects mode16, code1 exits card game. */
void port_CardMode_ChangeAndExit(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2_Thunk37,packet);
    s32 code=g_s8(ctx,packet+8);
    if(code==0)guest_call(ctx,PSO3_CardMode_Change,0x16);else if(code==1)guest_call(ctx,PSO3_CardMode_ExitCardGame);
}

/** 8022AD34 PSO3_Battle_ReallocAndRefresh (15 instructions): swap incoming buffer packet r3, reallocate its data by signed count and refresh players. */
void port_Battle_ReallocAndRefresh(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16And32_Alt15,packet);
    guest_call(ctx,PSO3_Buffer_ReallocCopy,packet+PKT_BUFFER_DATA,(u32)g_s16(ctx,packet+PKT_COUNT_S16));guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}

/** 8022ABF0 PSO3_BattleEvent_ApplyBuildStamp (39 instructions): swap build-stamp packet r3 and copy three bounded strings only in a card-battle scene. */
void port_BattleEvent_ApplyBuildStamp(CPUState* ctx){
    u32 packet=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And32Alt43,packet);
    if(!guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C))return;
    for(u32 i=0;i<3;i++)guest_call(ctx,SDK_strncpy,G_BATTLE_BUILD_STAMPS+i*0x40,packet+8+i*0x40,0x40);
    for(u32 i=0;i<3;i++)g_w8(ctx,G_BATTLE_BUILD_STAMPS+i*0x40+BUILDSTAMP_TERMINATOR,0);
}

/** 80229AB4 PSO3_TCGame_ShutdownCardModules (15 instructions): shut down initialized card modules for r3 via embedded status16C. */
void port_TCGame_ShutdownCardModules(CPUState* ctx){
    u32 game=ctx->gpr[3];
    if(g_u32(ctx,game+GAME_CARDMODULE_STATUS)){
        guest_call(ctx,PSO3_TwoBufferObj_ReleaseAndDtor,game);guest_call(ctx,PSO3_InitTable_RunReverse,G_PTR_SYS_INIT_DECK_CARD_MODULES_INIT,0x10);
    }
}

/** 80228FF0 PSO3_Battle_IsPlayerEntryValidViaThunk (8 instructions): forward to the global player-entry validation helper. */
void port_Battle_IsPlayerEntryValidViaThunk(CPUState* ctx){
    guest_call(ctx,PSO3_Battle_IsPlayerEntryValid_Thunk);
}

/** 8022798C PSO3_CardModule_UiRelease_End (20 instructions): release and clear the two card-UI global handles. */
void port_CardModule_UiRelease_End(CPUState* ctx){
    for(u32 i=0;i<2;i++){
        u32 slot=SMALL_DATA(-0x447C)-(i*4),object=g_u32(ctx,slot);ctx->gpr[3]=object;
        if(object){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,object);g_w32(ctx,slot,0);}
    }
}

/** 80227244 PSO3_CardModule_ModTex_Start (27 instructions): create card module texture controller once, set its four float channels and create text manager. */
void port_CardModule_ModTex_Start(CPUState* ctx){
    if(g_u32(ctx,G_GAME_SPRITE_VIEW))return;
    u32 object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x15C);
    if(object)object=guest_call(ctx,PSO3_TCardModTex_Ctor,object,g_u32(ctx,G_OBJ_LAYER_UI_MAIN),0);
    if(object){
        double channel=g_f32(ctx,GUEST_R2-0x4208);
        for(u32 i=1;i<=4;i++){ctx->fpr[i]=channel;ctx->ps1[i]=channel;}
        guest_call(ctx,PSO3_Object_Store4Floats,object);
    }
    guest_call(ctx,PSO3_TCardTextMan_Create);
}

/** 80225D80 PSO3_List_MatchAndCopyFields (38 instructions): for each r3 list entry, copy fields from first r4 entry whose comparison is nonzero; return count. */
void port_List_MatchAndCopyFields(CPUState* ctx){
    u32 left=ctx->gpr[3],right=ctx->gpr[4],entry=g_u32(ctx,left);
    s32 count=g_s32(ctx,left+4),otherCount=g_s32(ctx,right+4);
    for(s32 i=0;i<count;i++,entry+=12){
        u32 other=g_u32(ctx,right);s32 j=0;
        for(;j<otherCount;j++,other+=12)
            if(guest_call(ctx,PSO3_Text_CompareNoCase,g_u32(ctx,other),g_u32(ctx,entry)))break;
        if(j<otherCount){g_w32(ctx,entry+4,g_u32(ctx,other+4));g_w32(ctx,entry+8,g_u32(ctx,other+8));}
    }
    ctx->gpr[3]=(u32)count;
}

/** 80218DE4 PSO3_ActionRecordQueue_PushFromObj (35 instructions): queue type3 action for valid player r3 using the global action queue and a guest-stack record. */
void port_ActionRecordQueue_PushFromObj(CPUState* ctx){
    s32 player=(s32)ctx->gpr[3];u32 sp=port_frame_enter(ctx,0x170);
    if(player>=0&&player<4){
        u32 holder=guest_call(ctx,PSO3_Table8046d298_Get8,0),owner=0;
        if(holder)owner=guest_call(ctx,PSO3_Obj_GetA8,holder);
        if(owner){
            u32 queue=guest_call(ctx,PSO3_Obj_GetSub20_801DEA0C,owner);
            if(queue){
                guest_call(ctx,PSO3_ActionRecord_Init,sp+STK_ACTION_RECORD);g_w8(ctx,sp+STK_ACTION_RECORD+ACTREC_PLAYER,(u32)player);
                g_w32(ctx,sp+STK_ACTION_RECORD,3);guest_call(ctx,PSO3_ActionRecordQueue_Push,queue,sp+STK_ACTION_RECORD);
            }
        }
    }
    port_frame_leave(ctx,0x170);
}

/** 8021746C PSO3_ActionPool_Dtor (35 instructions): release action-pool window resources and buffer; r3 object,r4 signed deletion flag. */
void port_ActionPool_Dtor(CPUState* ctx){
    u32 object=ctx->gpr[3],flag=ctx->gpr[4];
    if(object){
        g_w32(ctx,object+ACTPOOL_VTABLE,G_ACTIONPOOL_VTABLE);
        for(u32 player=0;player<12;player++)guest_call(ctx,PSO3_Window_ApplyPreset_b,player);
        if(g_u32(ctx,G_ACTION_POOL_INSTANCE)==object)g_w32(ctx,G_ACTION_POOL_INSTANCE,0);
        u32 buffer=g_u32(ctx,object+ACTPOOL_BUFFER);ctx->gpr[3]=buffer;
        if(buffer)guest_call(ctx,PSO3_SysFreeIfNotNull_8002C674,buffer);
        if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,object);
    }
    ctx->gpr[3]=object;
}

/** 801F4584 PSO3_SetData_RunSceneInitTables (19 instructions): initialize scene set-data tables/resources; skip motion load in scene9 only. */
void port_SetData_RunSceneInitTables(CPUState* ctx){
    guest_call(ctx,PSO3_SetData_RunInitAndTermTables);guest_call(ctx,PSO3_StageSub_LoadMapGvmAndSetScene,1,0);
    if(guest_call(ctx,PSO3_Scene_GetCurrentId_802304C4)!=9)guest_call(ctx,PSO3_Stage_LoadSceneMotion);
    guest_call(ctx,PSO3_SysInit_SceneRel_Init);guest_call(ctx,PSO3_SysInit_SetData_Init);guest_call(ctx,PSO3_SysInit_Enemy_Init);guest_call(ctx,PSO3_TSetManager_Create);
}

/** 801E7FCC PSO3_CardReq_GameEnd_Dtor (27 instructions): construct game-end request r3 from parent r4; historical Dtor label is reversed; return object. */
void port_CardReq_GameEnd_Dtor(CPUState* ctx){
    u32 request=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Ctor);
    g_w32(ctx,request+REQUEST_VTABLE9,G_CARDREQ_GAMEEND_VTABLE);
    g_w32(ctx,request+REQUEST_RESULT9,0);g_w32(ctx,request+REQUEST_FIELD18_9,0);g_w32(ctx,request+REQUEST_VALUE9,0);
    ctx->cr&=~0x02000000u;guest_call(ctx,SDK_OSReport,G_STR_CREATE_GAME_END);
    g_w32(ctx,request+REQUEST_FINISHED9,1);ctx->gpr[3]=request;
}

/** 801E7F44 PSO3_CardReq_GameEnd_Ctor (34 instructions): destroy game-end request r3,r4 deletion flag; historical Ctor label is reversed; return object. */
void port_CardReq_GameEnd_Ctor(CPUState* ctx){
    u32 request=ctx->gpr[3],flag=ctx->gpr[4];
    if(request){
        g_w32(ctx,request+REQUEST_VTABLE9,G_CARDREQ_GAMEEND_VTABLE);
        ctx->cr&=~0x02000000u;guest_call(ctx,SDK_OSReport,G_STR_DEST_GAME_END);
        if(g_u32(ctx,request+REQUEST_FINISHED9)){
            ctx->cr&=~0x02000000u;guest_call(ctx,SDK_OSReport,G_STR_DEST_GAME_END_BEFORE_SEND);
        }
        destroy9(ctx,request,flag,PSO3_TCardRequestBase2_Dtor,PSO3_SysFree_8002C634);
    }
    ctx->gpr[3]=request;
}

/** 801E7DA0 PSO3_CardReq_GameEnd_SetEventCode (19 instructions): set request r3 active event6 and subcode96, then forward event setup. */
void port_CardReq_GameEnd_SetEventCode(CPUState* ctx){
    u32 request=ctx->gpr[3],record=guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,request);
    g_w32(ctx,record,6);record=guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,request);g_w32(ctx,record+ACTREC_FIELD_7C,0x96);
    guest_call(ctx,PSO3_CardReq_Req8046dc68_SetEventCode,request);
}

/** 801E7D3C PSO3_CardReq_GameEnd_OnReplyAdvanceStep (25 instructions): accept matching game-end reply r3, store its result, then forward to child. */
void port_CardReq_GameEnd_OnReplyAdvanceStep(CPUState* ctx){
    u32 request=ctx->gpr[3],record=guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,request),event=g_u32(ctx,record);
    u32 reply=guest_call(ctx,PSO3_ActionList_GetActiveField194_801E5E20,request);
    if(g_u32(ctx,reply)==event){
        g_w32(ctx,request+REQUEST_RESULT9,1);reply=guest_call(ctx,PSO3_ActionList_GetActiveField194_801E5E20,request);
        g_w32(ctx,request+REQUEST_VALUE9,g_u32(ctx,reply+REPLY_RESULT_6C));
    }
    guest_call(ctx,PSO3_TCardRequestBase_ForwardSlot3ToChild,request);
}

/** 801E7CF4 PSO3_CardReq_GameEnd_Create (18 instructions): allocate game-end request with parent r3; return object or0. */
void port_CardReq_GameEnd_Create(CPUState* ctx){
    u32 parent=ctx->gpr[3];ctx->gpr[3]=create9(ctx,PSO3_SysAlloc_8002C654,0x24,PSO3_CardReq_GameEnd_Dtor,parent);
}

/** 801E74E0 PSO3_CardReq_Req8046d700_Dtor (22 instructions): construct generic request r3 from parent r4; historical Dtor label is reversed. */
void port_CardReq_Req8046d700_Dtor(CPUState* ctx){
    u32 request=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Ctor);
    g_w32(ctx,request+REQUEST_VTABLE9,G_CARDREQ_8046D700_VTABLE);
    g_w32(ctx,request+REQUEST_STATE9,0);g_w32(ctx,request+REQUEST_FIELD18_9,0);ctx->gpr[3]=request;
}

/** 801E7488 PSO3_CardReq_Req8046d700_Ctor (22 instructions): destroy generic request r3,r4 signed deletion flag; historical Ctor label is reversed. */
void port_CardReq_Req8046d700_Ctor(CPUState* ctx){
    u32 request=ctx->gpr[3],flag=ctx->gpr[4];
    if(request){g_w32(ctx,request+REQUEST_VTABLE9,G_CARDREQ_8046D700_VTABLE);destroy9(ctx,request,flag,PSO3_TCardRequestBase2_Dtor,PSO3_SysFree_8002C634);}
    ctx->gpr[3]=request;
}

/** 801E7208 PSO3_CardReq_Req8046d700_OnReplyAdvanceStep (25 instructions): for matching reply r3 advance request state1 to2, then forward reply to child. */
void port_CardReq_Req8046d700_OnReplyAdvanceStep(CPUState* ctx){
    u32 request=ctx->gpr[3],record=guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,request),event=g_u32(ctx,record);
    u32 reply=guest_call(ctx,PSO3_ActionList_GetActiveField194_801E5E20,request);
    if(g_u32(ctx,reply)==event&&g_u32(ctx,request+REQUEST_STATE9)==1)g_w32(ctx,request+REQUEST_STATE9,2);
    guest_call(ctx,PSO3_TCardRequestBase_ForwardSlot3ToChild,request);
}

/** 801E71C0 PSO3_CardReq_Req8046d700_Create (18 instructions): allocate generic request with parent r3; return object or0. */
void port_CardReq_Req8046d700_Create(CPUState* ctx){
    u32 parent=ctx->gpr[3];ctx->gpr[3]=create9(ctx,PSO3_SysAlloc_8002C654,0x1C,PSO3_CardReq_Req8046d700_Dtor,parent);
}

/** 801DF394 PSO3_Battle_GetPlayerObj_Thunk2 (14 instructions): resolve player object using prior A8 link of r3, then replace link with r4; return resolution. */
void port_Battle_GetPlayerObj_Thunk2(CPUState* ctx){
    u32 object=ctx->gpr[3],replacement=ctx->gpr[4];
    guest_call(ctx,PSO3_Battle_GetPlayerObj_Thunk,object,g_u32(ctx,object+OBJECT_LINK_A8));g_w32(ctx,object+OBJECT_LINK_A8,replacement);
}

/** 801DF130 PSO3_TCMapFolder_ManageAfterDisp_Ctor (17 instructions): construct map-folder display manager r3 with parent r4; assign its class name and return object. */
void port_TCMapFolder_ManageAfterDisp_Ctor(CPUState* ctx){
    u32 object=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);
    g_w32(ctx,object+OBJECT_VTABLE9,VTABLE_TCMapFolder_ManageAfterDisp);g_w32(ctx,object,g_u32(ctx,G_TCMAP_FOLDER_MANAGE_AFTER_DISP_BASE_WORD));
    ctx->gpr[3]=object;
}
