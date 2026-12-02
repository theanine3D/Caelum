/* Battle batch6a: player/map lifecycle, effects and resource setup.
 * PAL guest-memory code shared by all source-disc regions. */
#include "port.h"
#include "leafops.h"
#define SD6A(x) (0x80581F20u+(u32)(s32)(x))
enum { VTABLE6A=0x18, EQUIP_OWNER6A=0xF0, PLAYER_TABLE6A=G_OBJPLY_BY_ID_TABLE };

/* TObjCardCityMapWarp fields (object base is a TObjFieldBase; vtable at +0x18). */
enum {
    WARP_FLAGS = 0x30,           /* object flag word, shared with TObjFieldBase */
    WARP_KIND = 0xAC,            /* warp kind, indexes the 0x2C-byte volume table */
    WARP_AUX = 0xB0,             /* cleared by the ctor */
    WARP_VFN_SETUP = 0x1C,       /* vtable slot called with the setup argument */
    WARP_FLAG_REGISTERED = 0x40000000
};
#define WARP_VOLUME_TABLE G_WARP_VOLUME_TABLE   /* 0x2C-byte volume descriptors, one per warp kind */
#define WARP_VOLUME_SIZE 0x2C

/* TSceneSora (sky scene) fields. */
enum { SORA_MODEL = 0x90, SORA_MOTION = 0x94, SORA_AUX = 0x98, SORA_SCALE_A = 0x9C, SORA_SCALE_B = 0xA0 };

/* TObjPlayer fields. */
enum { PLAYER_CARD_ROWS = 0x500, PLAYER_FLOAT_5FC = 0x5FC, PLAYER_BITS_858 = 0x858, PLAYER_CTRL_VALUE = 0xB8 };

/* Card request record (CardReq_Req8046d700). */
enum { REQ_STATE = 0x14, REQ_PHASE_INDEX = 0x18, ACTIVE_VTABLE = 8, ACTIVE_VFN_UPDATE = 0x74 };

/* TCardAeNode fields. */
enum { AENODE_VTABLE_A = 8, AENODE_BASE_OBJ = 0x14, AENODE_VTABLE_B = 0x2C };

/* Guest-stack slots. */
enum {
    STK_TEC_CONFIG = 8,          /* TecFollowEffect: 4-word config descriptor */
    STK_TEC_POS = 0x18,          /* TecFollowEffect: 3-word position descriptor */
    STK_SUB1F = 8,               /* SendSub1F_EnterMap: subcommand 1F packet */
    STK_SUB1F_FIELD_ID = 0xA,    /* packet u16: field ID of the object */
    STK_SUB1F_SCENE = 0xC        /* packet u32: scene record */
};

/* Constants and data. */
#define FADE_VTABLE G_FADE_VTABLE                /* TFadeEffect vtable */
#define G_FADE_OWNER SD6A(-0x5C30)            /* global pointer to the live fade effect */
#define TEC_POS_TABLE G_TEC_POS_TABLE              /* 3 words: default position descriptor */
#define TEC_CONFIG_TABLE G_TEC_CONFIG_TABLE           /* 4 words: default config descriptor */
#define G_TEC_OWNER_ARG SD6A(-0x504C)         /* extra ctor argument, a global pointer */
#define F32_TEC_SCALE (GUEST_R2-0x72B0)       /* f32 0.2: TecFollowEffect scale */
#define F32_ONE_699C (GUEST_R2-0x699C)        /* f32 1.0: float passed to SetFloatAt8 */
#define F32_SORA_A (GUEST_R2-0x661C)          /* f32 0.1: sky scale */
#define F32_SORA_B (GUEST_R2-0x6620)          /* f32 0.0: sky scale */
#define G_WARP_VTABLE_SRC SD6A(-0x7B8C)       /* guest word stored at warp object +0 */
#define G_QUEST_SCRIPT_TABLE G_QUEST_SCRIPT_TABLE_804A6EE8       /* per-scene quest script entry, 0xFFFFFFFF = none */
#define G_QUEST_RESOURCE SD6A(-0x548C)        /* quest script resource pointer */
#define G_RADAR_TEXTURE SD6A(-0x542C)         /* radar map texture */
#define G_RADAR_MODEL SD6A(-0x5430)           /* radar map model */
#define G_SCENE_PARENT SD6A(-0x5068)          /* parent object for scene creation */
#define G_SORA_INSTANCE SD6A(-0x5310)         /* live TSceneSora instance */
#define G_SORA_RESOURCE SD6A(-0x530C)         /* sky bin model resource */
#define G_SORA_HAS_MOTION SD6A(-0x5308)       /* non-zero when the sky has a motion */
#define G_SORA_VTABLE_SRC SD6A(-0x79AC)       /* guest word stored at sky object +0 */
/* Selection object (Object_Check24Is2 tests its state at +0x24). */
enum { SELOBJ_VALUE = 0x20 /* value, valid only in state 2 */ };
/* Window object handed to WinEntries_BuildFromDesc_Thunk. */
enum { WINENT_OBJ_COUNT = 0x20 /* s16 entry count */, WINENT_OBJ_DESC = 0x24 /* embedded descriptor */, WINENT_OBJ_RESOURCE = 0x7C /* resource pointer */ };
/* Field-object target record fields (same names as cae_lay_battle0.c). */
enum { FOBJ_SIDE=4, FOBJ_TYPE=8, FOBJ_POSITION=0xC };
#define WINENT_DESC_COUNT_REF G_WINENT_DESC_COUNT_REF      /* window entry build target */
#define WINENT_RESOURCE_REF G_WINENT_RESOURCE_REF        /* window entry resource pointer */
#define CARDTEX_BUFFER SD6A(-0x4478)          /* card texture partition buffer */
#define CARDTEX_PATH SD6A(-0x4474)            /* card texture partition name buffer */
#define CARDTEX_NAME G_CARDTEX_NAME               /* "card..." partition name (0x1C bytes) */
#define AENODE_VTABLE_A_VALUE G_AENODE_VTABLE_A_VALUE
#define AENODE_VTABLE_B_VALUE G_AENODE_VTABLE_B_VALUE
static void set_fpr(CPUState* c,unsigned r,float v){c->fpr[r]=v;c->ps1[r]=v;}
static void finish_destroy6a(CPUState* c,u32 obj,u32 flag,u32 base){
    guest_call(c,base,obj,0);
    if((s16)flag>0)guest_call(c,PSO3_Heap_Free,obj);
}

/** 8004B5C8 PSO3_TFadeEffect_Dtor (24): destroy r3 fade, clear global owner; r4 is signed deletion flag; return original object. */
void port_TFadeEffect_Dtor(CPUState* ctx){

    /* Restore the fade vtable, clear the global owner, then run the common destructor. */
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+VTABLE6A,FADE_VTABLE);g_w32(ctx,G_FADE_OWNER,0);finish_destroy6a(ctx,obj,flag,PSO3_TObject_Dtor);}
    ctx->gpr[3]=obj;
}

/** 80076814 PSO3_TItemShootGun_CreateWithParticleB (29): create a gun effect for r3/r4/r5 and f1; spawn particle first, return allocated effect. */
void port_TItemShootGun_CreateWithParticleB(CPUState* ctx){

    /* Particle is created first; the effect object is only built if the heap allocation succeeds (f1 is reloaded for the ctor). */
    u32 parent=ctx->gpr[3],owner=ctx->gpr[4],kind=ctx->gpr[5];
    f64 strength=ctx->fpr[1],upper=ctx->ps1[1];
    guest_call(ctx,PSO3_Particle_Create_800348C4,owner,9);
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x74);
    if(obj){ctx->fpr[1]=strength;ctx->ps1[1]=upper;obj=guest_call(ctx,PSO3_TItemShootGun_Ctor,obj,parent,owner,kind);}
    ctx->gpr[3]=obj;
}

/** 80078FD8 PSO3_TTecFollowEffect_Create (39): create r3 equipment owner-following technique effect from constant guest-stack descriptors. */
void port_TTecFollowEffect_Create(CPUState* ctx){

    /* Copy the constant descriptors onto the guest stack, allocate the effect and construct it for the item owner. */
    u32 item=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    u32 pos[3],config[4];
    for(u32 i=0;i<3;i++)pos[i]=g_u32(ctx,TEC_POS_TABLE+i*4);
    for(u32 i=0;i<4;i++)config[i]=g_u32(ctx,TEC_CONFIG_TABLE+i*4);
    for(u32 i=0;i<3;i++)g_w32(ctx,sp+STK_TEC_POS+i*4,pos[i]);
    for(u32 i=0;i<4;i++)g_w32(ctx,sp+STK_TEC_CONFIG+i*4,config[i]);
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x64);
    if(obj){set_fpr(ctx,1,g_f32(ctx,F32_TEC_SCALE));guest_call(ctx,PSO3_TTecFollowEffect_Ctor,obj,sp+STK_TEC_CONFIG,sp+STK_TEC_POS,1,g_u32(ctx,item+EQUIP_OWNER6A),g_u32(ctx,G_TEC_OWNER_ARG));}
    port_frame_leave(ctx,0x30);
}

/** 800B99BC PSO3_TObjCardCityMapWarp_Dtor (26): unregister r3 city warp and free volumes before base destruction; r4 deletion flag. */
void port_TObjCardCityMapWarp_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+VTABLE6A,VTABLE_TObjCardCityMapWarp);guest_call(ctx,PSO3_TObjFieldBase_Unregister,obj);guest_call(ctx,PSO3_TObj_FreeBuffers9C,obj);finish_destroy6a(ctx,obj,flag,PSO3_TObjFieldBase_Dtor);}
    ctx->gpr[3]=obj;
}

/** 800B9A24 PSO3_TObjCardCityMapWarp_Ctor (41): construct r3 city warp with parent r4, setup r5 and warp kind r6; register its volumes. */
void port_TObjCardCityMapWarp_Ctor(CPUState* ctx){

    /* Base ctor, then vtable/kind, setup virtual call, mark registered, allocate volumes from the per-kind table and register. */
    u32 obj=ctx->gpr[3],setup=ctx->gpr[5],kind=ctx->gpr[6];
    guest_call(ctx,PSO3_TObjFieldBase_Ctor);
    g_w32(ctx,obj+VTABLE6A,VTABLE_TObjCardCityMapWarp);g_w32(ctx,obj,g_u32(ctx,G_WARP_VTABLE_SRC));
    g_w32(ctx,obj+WARP_KIND,kind);g_w32(ctx,obj+WARP_AUX,0);
    guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+VTABLE6A)+WARP_VFN_SETUP),obj,setup);
    g_w32(ctx,obj+WARP_FLAGS,g_u32(ctx,obj+WARP_FLAGS)|WARP_FLAG_REGISTERED);
    guest_call(ctx,PSO3_TObjFieldBase_AllocVolumes,obj,WARP_VOLUME_TABLE+g_u32(ctx,obj+WARP_KIND)*WARP_VOLUME_SIZE,1);
    guest_call(ctx,PSO3_TObjFieldBase_AssignIdAndRegister,obj);ctx->gpr[3]=obj;
}

/** 800CAE0C PSO3_TObjPlayer_IsScene0F (11): return whether the current scene is0F; ignores incoming player argument. */
void port_TObjPlayer_IsScene0F(CPUState* ctx){

    ctx->gpr[3]=guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==0x0F;
}

/** 800CBF84 PSO3_TObjPlayer_IsSubScene0Or12 (15): return whether current subscene is0 or12. */
void port_TObjPlayer_IsSubScene0Or12(CPUState* ctx){

    u32 sub=guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);ctx->gpr[3]=sub==0||sub==0x12;
}

/** 800CDCD4 PSO3_TObjPlayer_ForEachPlayer (24): call callback r3 on every populated player slot, in slot order. */
void port_TObjPlayer_ForEachPlayer(CPUState* ctx){

    /* Walk the 12 player slots; r3 is left holding the last slot value as the original does. */
    u32 callback=ctx->gpr[3];
    for(u32 i=0;i<12;i++){u32 obj=g_u32(ctx,PLAYER_TABLE6A+i*4);ctx->gpr[3]=obj;if(obj){ctx->gpr[12]=callback;guest_call(ctx,callback,obj);}}
}

/** 800D7E74 PSO3_TObjPlayer_SendSub1F_EnterMap (21): mark r3 map entry and send subcommand1F using its field ID and scene record. */
void port_TObjPlayer_SendSub1F_EnterMap(CPUState* ctx){

    /* Build the subcommand 1F packet on the guest stack (field ID and scene record) and send it. */
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    guest_call(ctx,PSO3_TObjPlayer_SetFlag334_400000,obj);guest_call(ctx,PSO3_TObjPlayer_InitSub1F,sp+STK_SUB1F);
    g_w16(ctx,sp+STK_SUB1F_FIELD_ID,guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,obj));g_w32(ctx,sp+STK_SUB1F_SCENE,guest_call(ctx,PSO3_TObjPlayer_Get3E0,obj));
    guest_call(ctx,PSO3_TObjPlayer_SendSub1F_Inner,sp+STK_SUB1F);port_frame_leave(ctx,0x20);
}

/** 800D9290 PSO3_TObjPlayer_ResetCardRowsAndActions (14): reset r3 card rows and both action slots. */
void port_TObjPlayer_ResetCardRowsAndActions(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_LobbyPlayerEntry_CopyCardRows,obj+PLAYER_CARD_ROWS);guest_call(ctx,PSO3_TObjPlayer_ResetActionSlots,obj);
}

/** 800D92C8 PSO3_TObjPlayer_ResetActionSlots (23): reset r3 primary and secondary action helper slots with their enable bits. */
void port_TObjPlayer_ResetActionSlots(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObjPlayer_CallActionHelper29c0,obj,0,0,0,1,0);guest_call(ctx,PSO3_TObjPlayer_CallActionHelper29c0,obj,0,1,0,1,0);
}

/** 800DA258 PSO3_TObjPlayer_OnMapReady (29): refresh r3 scene identity and notify online map entry for the local player. */
void port_TObjPlayer_OnMapReady(CPUState* ctx){

    u32 obj=ctx->gpr[3];
    if(guest_call(ctx,PSO3_TObjPlayer_IsState324Eq2,obj))guest_call(ctx,PSO3_TObjPlayer_ClearFlag334_400000,obj);
    else{guest_call(ctx,PSO3_TObjPlayer_StoreCurrentSub,obj);guest_call(ctx,PSO3_TObjPlayer_StoreCurrentSceneObj,obj);}
    if(guest_call(ctx,PSO3_TObjPlayer_IsScene0F)&&guest_call(ctx,PSO3_TObjFieldBase_IsLocalPlayerObject,obj))guest_call(ctx,PSO3_TObjPlayer_SendSub1F_EnterMap,obj);
}

/** 800DA2D0 PSO3_TObjPlayer_StoreSceneIfValid (17): store r3 current subscene and scene object only when its state permits. */
void port_TObjPlayer_StoreSceneIfValid(CPUState* ctx){

    u32 obj=ctx->gpr[3];if(guest_call(ctx,PSO3_Object_Check324Is6,obj)){guest_call(ctx,PSO3_TObjPlayer_StoreCurrentSub,obj);guest_call(ctx,PSO3_TObjPlayer_StoreCurrentSceneObj,obj);}
}

/** 800DA86C PSO3_TObjPlayer_ResetActionLocal (65): reset r3 local action according to scene and status, preserving attached effect calls. */
void port_TObjPlayer_ResetActionLocal(CPUState* ctx){

    u32 obj=ctx->gpr[3];
    if(!guest_call(ctx,PSO3_TObjPlayer_IsState324Eq2,obj)){guest_call(ctx,PSO3_TObjPlayer_SnapToFloorAtPos,obj);return;}
    if(!guest_call(ctx,PSO3_TObjPlayer_IsInCurrentSceneObj,obj))return;
    guest_call(ctx,PSO3_TObjPlayer_ClearFlags334,obj,4);
    if(guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,obj,0x800)){
        guest_call(ctx,PSO3_TObjPlayer_DoAction,obj,0xF,0);
        if(guest_call(ctx,PSO3_Bits32_Test_8001968C,obj+PLAYER_BITS_858,1))g_w16(ctx,obj+PLAYER_CTRL_VALUE,guest_call(ctx,PSO3_TObjPlayer_Controller_Vf60,obj));
        else guest_call(ctx,PSO3_TObjPlayer_CreateBodyEffectIfState1,obj);
        set_fpr(ctx,1,g_f32(ctx,F32_ONE_699C));guest_call(ctx,PSO3_TObjPlayer_SetFloatAt8,obj+PLAYER_FLOAT_5FC);
        guest_call(ctx,PSO3_TPlyOnCountOver_CreateAttachedEffect,obj);return;
    }
    if(guest_call(ctx,PSO3_TObjPlayer_IsSubScene0F_800CBFEC)&&guest_call(ctx,PSO3_TObjPlayer_TestFlag334Bit26,obj))guest_call(ctx,PSO3_TObjPlayer_DoAction,obj,0x18,0);
    else guest_call(ctx,PSO3_TObjPlayer_DoAction,obj,1,0);
}

/** 800DAB8C PSO3_TObjPlayer_ResetPoseForScene (23): reload r3 pose/motion and local action, synchronizing the controller outside battle. */
void port_TObjPlayer_ResetPoseForScene(CPUState* ctx){

    u32 obj=ctx->gpr[3];
    if(!guest_call(ctx,PSO3_Scene_IsBattleOrSubOutsideList)){u32 value=guest_call(ctx,PSO3_TObjPlayer_ReturnZero_b);guest_call(ctx,PSO3_TObjPlayer_Controller_SetValueAndSync,obj,(u32)(s32)(s16)value);}
    guest_call(ctx,PSO3_TObjPlayer_ReloadMotionSet,obj);guest_call(ctx,PSO3_TObjPlayer_DrawBodyAtPosDefault,obj);guest_call(ctx,PSO3_TObjPlayer_ResetActionLocal,obj);
}

/** 8010D150 PSO3_TQuestThread_CreateForScene (30): create the scene quest thread if its script entry and resource are available; return thread or0. */
void port_TQuestThread_CreateForScene(CPUState* ctx){

    /* No script entry or no resource: return 0; otherwise allocate and construct the quest thread. */
    u32 scene=guest_call(ctx,PSO3_Scene_GetCurrentSceneObj),entry=G_QUEST_SCRIPT_TABLE+scene*4;
    if(g_u32(ctx,entry)==0xFFFFFFFF||!g_u32(ctx,G_QUEST_RESOURCE)){ctx->gpr[3]=0;return;}
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x194);
    if(obj)obj=guest_call(ctx,PSO3_TQuestThread_Ctor,obj,g_u32(ctx,G_QUEST_RESOURCE),g_u32(ctx,entry));
    ctx->gpr[3]=obj;
}

/** 80113468 PSO3_RadarMap_FreeAssets (22): release radar texture and model globals, clearing each after release. */
void port_RadarMap_FreeAssets(CPUState* ctx){

    /* Release the texture (then clear the global), then release and clear the model. */
    u32 obj=g_u32(ctx,G_RADAR_TEXTURE);ctx->gpr[3]=obj;
    if(obj){guest_call(ctx,PSO3_Nj_ReleaseTexture_803887F4,obj);guest_call(ctx,PSO3_SysFreeIfNotNull_8002C674,g_u32(ctx,G_RADAR_TEXTURE));g_w32(ctx,G_RADAR_TEXTURE,0);}
    obj=g_u32(ctx,G_RADAR_MODEL);ctx->gpr[3]=obj;if(obj){guest_call(ctx,PSO3_TBinModel_Release,obj,1);g_w32(ctx,G_RADAR_MODEL,0);}
}

/** 8011EC70 PSO3_TScene_Create (13): allocate the root scene object using the scene parent global. */
void port_TScene_Create(CPUState* ctx){

    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x40);if(obj)guest_call(ctx,PSO3_TScene_Ctor,obj,g_u32(ctx,G_SCENE_PARENT));
}

/** 8011F99C PSO3_TSceneSora_Dtor (24): destroy r3 sky scene and clear global instance; r4 signed deletion flag. */
void port_TSceneSora_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+VTABLE6A,VTABLE_TSceneSora);g_w32(ctx,G_SORA_INSTANCE,0);finish_destroy6a(ctx,obj,flag,PSO3_TObjRootBase_Dtor);}ctx->gpr[3]=obj;
}

/** 8011F9FC PSO3_TSceneSora_Ctor (39): construct r3 sky scene, bind model/motion/aux resources and initial scalar settings. */
void port_TSceneSora_Ctor(CPUState* ctx){

    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObjRootBase_Ctor);
    g_w32(ctx,obj+VTABLE6A,VTABLE_TSceneSora);g_w32(ctx,obj,g_u32(ctx,G_SORA_VTABLE_SRC));
    g_w32(ctx,obj+SORA_MODEL,guest_call(ctx,PSO3_BinModel_GetEntry_8001B6B0,g_u32(ctx,G_SORA_RESOURCE),0));
    if(g_u32(ctx,G_SORA_HAS_MOTION))g_w32(ctx,obj+SORA_MOTION,guest_call(ctx,PSO3_BinModel_GetMotion,g_u32(ctx,G_SORA_RESOURCE),0));else g_w32(ctx,obj+SORA_MOTION,0);
    g_w32(ctx,obj+SORA_AUX,guest_call(ctx,PSO3_BinModel_GetEntryAux0C_8001B69C,g_u32(ctx,G_SORA_RESOURCE),0));
    g_w32(ctx,obj+SORA_SCALE_A,g_u32(ctx,F32_SORA_A));g_w32(ctx,obj+SORA_SCALE_B,g_u32(ctx,F32_SORA_B));
    set_fpr(ctx,1,g_f32(ctx,F32_SORA_A));ctx->gpr[3]=obj;
}

/** 8011FA98 PSO3_TSceneSora_Create (21): create the sky scene when its resource exists; publish instance even on allocation failure. */
void port_TSceneSora_Create(CPUState* ctx){

    /* Without a sky resource the global instance is cleared and nothing is created. */
    if(!g_u32(ctx,G_SORA_RESOURCE)){g_w32(ctx,G_SORA_INSTANCE,0);return;}
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xA4);if(obj)obj=guest_call(ctx,PSO3_TSceneSora_Ctor,obj,g_u32(ctx,G_SCENE_PARENT));g_w32(ctx,G_SORA_INSTANCE,obj);
}

/** 801B9E4C PSO3_Object_GetField20 (16): return r3 field20 only for state2, otherwise8. */
void port_Object_GetField20(CPUState* ctx){

    u32 obj=ctx->gpr[3];ctx->gpr[3]=guest_call(ctx,PSO3_Object_Check24Is2,obj)?g_u32(ctx,obj+SELOBJ_VALUE):8;
}

/** 801C34F8 PSO3_WinEntries_BuildFromDesc_Thunk (15): build window entries from r3 descriptor, signed count and resource pointer. */
void port_WinEntries_BuildFromDesc_Thunk(CPUState* ctx){

    u32 obj=ctx->gpr[3];g_w32(ctx,WINENT_RESOURCE_REF,g_u32(ctx,obj+WINENT_OBJ_RESOURCE));guest_call(ctx,PSO3_WinEntries_BuildFromDesc,obj+WINENT_OBJ_DESC,WINENT_DESC_COUNT_REF,(u32)g_s16(ctx,obj+WINENT_OBJ_COUNT));
}

/** 801DA814 PSO3_SubCmd_ValidateFieldObjTarget_Thunk9 (31): validate r3 field target, slot range, action limit and vector finiteness. */
void port_SubCmd_ValidateFieldObjTarget_Thunk9(CPUState* ctx){

    u32 packet=ctx->gpr[3];if(!guest_call(ctx,PSO3_SubCmd_ValidateFieldObjTarget,packet)){ctx->gpr[3]=0;return;}
    s32 slot=g_s16(ctx,packet+FOBJ_SIDE);if(slot<0||slot>=2||g_s16(ctx,packet+FOBJ_TYPE)>0x12){ctx->gpr[3]=0;return;}
    ctx->gpr[3]=guest_call(ctx,PSO3_Vec3_AnyComponentBad,packet+FOBJ_POSITION)==0;
}

/** 801DD738 PSO3_Battle_GetCardIdFromPlayerSub8C_Thunk (12): return whether any current player card matches the static descriptor table. */
void port_Battle_GetCardIdFromPlayerSub8C_Thunk(CPUState* ctx){

    ctx->gpr[3]=guest_call(ctx,PSO3_Battle_GetCardIdFromPlayerSub8C,0x8046D120)!=0;
}

/** 801E738C PSO3_CardReq_Req8046d700 (63): advance r3 phase-record request state, retaining action queries and issue order. */
void port_CardReq_Req8046d700(CPUState* ctx){

    u32 req=ctx->gpr[3],active=guest_call(ctx,PSO3_ActionList_FindActive,req);
    u32 seat=guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC,active);u32 pool=guest_call(ctx,PSO3_ActionPool_GetInstance_80217294,(u32)(s32)(s16)seat),record=0;
    if(pool){active=guest_call(ctx,PSO3_ActionList_FindActive,req);seat=guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC,active);record=guest_call(ctx,PSO3_ActionPool_FindNthPhase56Record,pool,(u32)(s32)(s16)seat,g_u32(ctx,req+REQ_PHASE_INDEX));}
    else ctx->gpr[3]=0;
    switch(g_s32(ctx,req+REQ_STATE)){
    case 0:g_w32(ctx,req+REQ_STATE,record?1:3);break;
    case 1:active=guest_call(ctx,PSO3_ActionList_FindActive,req);guest_call(ctx,g_u32(ctx,g_u32(ctx,active+ACTIVE_VTABLE)+ACTIVE_VFN_UPDATE),active);break;
    case 2:g_w32(ctx,req+REQ_PHASE_INDEX,g_u32(ctx,req+REQ_PHASE_INDEX)+1);g_w32(ctx,req+REQ_STATE,0);break;
    case 3:active=guest_call(ctx,PSO3_ActionList_FindActive,req);guest_call(ctx,PSO3_CardClient_IssueRequest,active,0);g_w32(ctx,req+REQ_STATE,4);break;
    }
}

/** 801EF62C PSO3_TCardAeNode_Dtor (41): notify r3 AE request owner, remove eight registry references and destroy both bases. */
void port_TCardAeNode_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+AENODE_VTABLE_A,AENODE_VTABLE_A_VALUE);g_w32(ctx,obj+AENODE_VTABLE_B,AENODE_VTABLE_B_VALUE);guest_call(ctx,PSO3_TCardAeNode_NotifyOwner,obj);
        for(u32 i=0;i<8;i++)if(g_u32(ctx,G_CLIENT_FN_TABLES+i*4)==obj)g_w32(ctx,G_CLIENT_FN_TABLES+i*4,0);
        guest_call(ctx,PSO3_TObject_Dtor,obj+AENODE_BASE_OBJ,0);finish_destroy6a(ctx,obj,flag,PSO3_TCardRequestBase2_Dtor);
    }ctx->gpr[3]=obj;
}

/** 8022823C PSO3_CardModule_CardTex_End (20): delete card texture buffers, clear globals and run the module completion hook. */
void port_CardModule_CardTex_End(CPUState* ctx){

    u32 obj=g_u32(ctx,CARDTEX_PATH);ctx->gpr[3]=obj;if(obj){guest_call(ctx,PSO3_OperatorDelete_800A546C,obj);g_w32(ctx,CARDTEX_PATH,0);}
    obj=g_u32(ctx,CARDTEX_BUFFER);ctx->gpr[3]=obj;if(obj){guest_call(ctx,PSO3_OperatorDelete_800A546C,obj);g_w32(ctx,CARDTEX_BUFFER,0);}guest_call(ctx,PSO3_Object_ProcessTime);
}

/** 8022828C PSO3_CardModule_CardTex_Start (24): allocate and name the card texture partition buffers, then synchronously open it. */
void port_CardModule_CardTex_Start(CPUState* ctx){

    guest_call(ctx,PSO3_Stub_Nop_E);g_w32(ctx,CARDTEX_BUFFER,guest_call(ctx,PSO3_OperatorNew_800A5494,0x280C));
    u32 path=guest_call(ctx,PSO3_OperatorNew_800A5494,0x1C);g_w32(ctx,CARDTEX_PATH,path);guest_call(ctx,SDK_strncpy,path,CARDTEX_NAME,0x1C);
    guest_call(ctx,PSO3_ADXF_OpenPartitionBlocking,0xB3,CARDTEX_NAME,g_u32(ctx,CARDTEX_BUFFER),0);
}

/** 8022BDA8 PSO3_BattleEvent_ApplyPlayerSlots (24): byte-swap r3 battle event and apply its four player records in order, then refresh players. */
void port_BattleEvent_ApplyPlayerSlots(CPUState* ctx){

    u32 event=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2_Thunk34,event);
    for(u32 i=0;i<4;i++)guest_call(ctx,PSO3_Record24_Copy,G_PLAYER_VALID+i*0x14,event+8+i*0x14);
    guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}
