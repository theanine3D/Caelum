/* Battle batch5a: field/scene lifetimes, equipment effects and player subrecords.
 * PAL guest-memory code used for every source disc. */
#include "port.h"
#include "leafops.h"
#define SD5A(x) (0x80581F20u+(u32)(s32)(x))
enum { OBJECT_VTABLE=0x18, ITEM_OWNER=0xF0, TARGET_PAIR_COUNT=10 };
/* Names shared with other port files: TItemEquip yaw (copied from its owner), TObjPlayer yaw and embedded character visual, TObjFieldBase position. */
enum { OWNER_YAW=0x60, PLAYER_YAW=0x60, PLAYER_CHAR_VISUAL=0x85C, OBJ_POSITION=0x38 };
/* TItemDualTrail_StartAttack: item field and stack slots. */
enum { ITEM_HOLD_MODE=0x1DC, STK_SFX_REQUEST=0x14, STK_SFX_REQUEST_BYTE1=0x15, STK_SFX_REQUEST_OWNER=0x18, STK_ATTACH_POS=8 };
/* Light_ApplySceneEntry: stack slots (copied light entry; int-to-double conversion scratch). */
enum { LIGHT_ENTRY_SIZE=0x44, STK_LIGHT_ENTRY=8, STK_CVT_LO=0x54, STK_CVT_HI=0x50, STK_CVT_OUT=0x58, STK_CVT_OUT_LO=0x5C };
#define MAGIC_I2D_BIAS_ADDR G_MAGIC_I2D_BIAS_ADDR /* f64 2^52+2^31 (0x4330000080000000): int-to-double conversion bias */
#define CVT_HI_WORD 0x43300000u         /* high word of 2^52 */
/* TMapCsnCtrl / TNpcPlayer target-state offsets. */
enum { TMAPCSN_SIZE=0x81C };
enum { TGT_PAIRS=0x14, TGT_FLOAT_3C=0x3C, TGT_BITS_40=0x40, TGT_FLAG_BYTES=0x44, TGT_AUX_4C=0x4C };
static void set_fpr_single(CPUState* c,unsigned r,f64 v){c->fpr[r]=(f64)(f32)v;c->ps1[r]=c->fpr[r];}
static f64 read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
static void store_fpr_f32(CPUState* c,u32 a,unsigned r){g_w32(c,a,lf_f32bits((f32)c->fpr[r]));}
static void stored5a(CPUState* c,u32 a,unsigned r){u64 v=lf_f64bits(c->fpr[r]);g_w32(c,a,(u32)(v>>32));g_w32(c,a+4,(u32)v);}
static void destroy5a(CPUState* c,u32 vt,u32 base){
    u32 obj=c->gpr[3],flag=c->gpr[4];
    if(obj){g_w32(c,obj+OBJECT_VTABLE,vt);guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,PSO3_Heap_Free,obj);}
    c->gpr[3]=obj;
}
/* CodeWarrior member-pointer records have an implicit argument in r12. Keep
 * the initialization loads/registers as well as the six persistent table words. */
static void scene_member5a(CPUState* c,s32 guard,u32 source,u32 target){
    const u32 table=G_RENDER_TABLE;u32 obj=c->gpr[3];c->gpr[4]=0x80450000;
    if(!g_s8(c,SD5A(guard))){
        u32 words[6];for(u32 i=0;i<6;i++)words[i]=g_u32(c,table+source+i*4);
        for(u32 i=0;i<6;i++)g_w32(c,table+target+i*4,words[i]);g_w8(c,SD5A(guard),1);
        c->gpr[10]=words[0];c->gpr[9]=words[1];c->gpr[8]=words[2];
        c->gpr[6]=words[3];c->gpr[5]=words[4];c->gpr[4]=words[5];c->gpr[7]=table+target;
    }
    c->gpr[11]=table;c->gpr[12]=table+target+g_u32(c,SD5A(-0x5378))*12;
    guest_call(c,SDK___ptmf_scall,obj);
}

/** 8001A060 PSO3_Field_Teardown (48): release field objects, stop its jingle and rebuild view/camera controllers. */
void port_Field_Teardown(CPUState* ctx){
    u32 obj=g_u32(ctx,SD5A(-0x5E30));ctx->gpr[3]=obj;
    if(obj){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,obj);g_w32(ctx,SD5A(-0x5E30),0);}
    s32 mode=g_s32(ctx,SD5A(-0x5E2C));
    if(mode==0||mode==1||mode==3||mode==4){
        guest_call(ctx,PSO3_Jingle_StopAndRestoreBgm);guest_call(ctx,mode==0?PSO3_Stub_Nop_GA:mode==1?PSO3_Stub_Nop_AZ:PSO3_Stub_Nop_AU);
    }
    guest_call(ctx,PSO3_SysInit_View_Term);guest_call(ctx,PSO3_SysInit_Camera_Term);
    obj=g_u32(ctx,SD5A(-0x5DB8));ctx->gpr[3]=obj;
    if(obj){guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+OBJECT_VTABLE)+8),obj,1);g_w32(ctx,SD5A(-0x5DB8),0);}
    guest_call(ctx,PSO3_SysInit_Camera_Init);guest_call(ctx,PSO3_SysInit_View_Init);guest_call(ctx,PSO3_TCameraCtrl_Create);
}
/** 80059E58 PSO3_TCharaMaking_CreateHairMoveSimIfHair (40): create r3 character's applicable hair/tail simulation. */
void port_TCharaMaking_CreateHairMoveSimIfHair(CPUState* ctx){
    u32 obj=ctx->gpr[3];
    if(guest_call(ctx,PSO3_CharVisual_GetEffectiveCostume,obj+PLAYER_CHAR_VISUAL)==0xE){guest_call(ctx,PSO3_TObjTailsTailsMove_Create,obj);ctx->gpr[3]=0;return;}
    if(guest_call(ctx,PSO3_Player_IsValidType,obj)){guest_call(ctx,PSO3_Heap_AllocThunk8,obj);ctx->gpr[3]=0;return;}
    if(!guest_call(ctx,PSO3_TObjWaitEntryHairMoveSim_HasHairEntry,obj)){ctx->gpr[3]=0;return;}
    u32 effect=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x20);if(effect)effect=guest_call(ctx,PSO3_TObjWaitEntryHairMoveSim_Ctor,effect,obj);ctx->gpr[3]=effect;
}
/** 80066B54 PSO3_TItemEquipBase_GetEffectId (15): look up r3 equipment's effect using its type byte. */
void port_TItemEquipBase_GetEffectId(CPUState* ctx){u32 obj=ctx->gpr[3],kind=guest_call(ctx,PSO3_TObjFieldBase_GetU8_ED,obj);guest_call(ctx,PSO3_TItemEquipBase_LookupEffectId,obj,kind);}
/** 800734B8 PSO3_TItemProShield_SpawnEquipEffect (9): forward equipment effect lookup. */
void port_TItemProShield_SpawnEquipEffect(CPUState* ctx){guest_call(ctx,PSO3_TItemEquipBase_GetEffectId);}
/** 8007A768 PSO3_TItemDualTrail_StartAttack (63): start owner-compatible attack trail, sound and attachment effect. */
void port_TItemDualTrail_StartAttack(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x40);
    if(guest_call(ctx,PSO3_TItem_OwnerHasKind2,obj)&&!guest_call(ctx,PSO3_TItem_TestFlag40_8005C534,obj)&&guest_call(ctx,PSO3_Scene_IsBattleOrSubOutsideList)){
        g_w32(ctx,obj+OWNER_YAW,g_u32(ctx,g_u32(ctx,obj+ITEM_OWNER)+PLAYER_YAW));
        g_w32(ctx,obj+ITEM_HOLD_MODE,guest_call(ctx,PSO3_TItemEquip_GetHoldMode,obj));guest_call(ctx,PSO3_Struct_Clear17Bytes,sp+STK_SFX_REQUEST);
        g_w8(ctx,sp+STK_SFX_REQUEST,guest_call(ctx,PSO3_TObjFieldBase_GetU8_ED,obj));g_w8(ctx,sp+STK_SFX_REQUEST_BYTE1,guest_call(ctx,PSO3_TItemEquipBase_GetByteEE,obj));
        g_w32(ctx,sp+STK_SFX_REQUEST_OWNER,g_u32(ctx,obj+ITEM_OWNER));guest_call(ctx,PSO3_ItemPMT_PlayWeaponSfx0,sp+STK_SFX_REQUEST);
        guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+OBJECT_VTABLE)+0xD0),obj);
        guest_call(ctx,PSO3_TItem_OrFlags1C0,obj,0x01000000);
        if(!guest_call(ctx,PSO3_TItemEffCane_TestFlags1C0_80063BCC,obj,0x20000)){
            guest_call(ctx,PSO3_TItemEquip_GetAttachNodePos,obj,sp+STK_ATTACH_POS);
            guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+OBJECT_VTABLE)+0xCC),obj,sp+STK_ATTACH_POS,0,0,1);
        }
    }port_frame_leave(ctx,0x40);
}
/** 8008E984 PSO3_Light_ApplySceneEntry (57): apply the active map's byte-swapped light entry, or default lighting. */
void port_Light_ApplySceneEntry(CPUState* ctx){
    u32 sp=port_frame_enter(ctx,0x70);
    if(g_u32(ctx,SD5A(-0x59DC))){
        u32 scene=guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);s32 override=(s32)guest_call(ctx,PSO3_Global_Get174OrMinus1);
        if(override>=0)scene=guest_call(ctx,PSO3_Global_Get174OrMinus1);
        if(guest_call(ctx,PSO3_Mode_UseAltAssetSet)){
            /* scene index -> f64 via the 2^52 bias trick, add the 48.0 constant, convert back with fctiw */
            g_w32(ctx,sp+STK_CVT_LO,scene^0x80000000);ctx->fpr[2]=read_f64(ctx,MAGIC_I2D_BIAS_ADDR);
            g_w32(ctx,sp+STK_CVT_HI,CVT_HI_WORD);set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x6E90));ctx->fpr[1]=read_f64(ctx,sp+STK_CVT_HI);
            set_fpr_single(ctx,1,ctx->fpr[1]-ctx->fpr[2]);set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);lf_fctiw(ctx,0,0,1);stored5a(ctx,sp+STK_CVT_OUT,0);scene=g_u32(ctx,sp+STK_CVT_OUT_LO);
        }
        /* copy the 0x44-byte light entry to the stack, byte-swap it, apply it */
        u32 entry=g_u32(ctx,SD5A(-0x59DC))+scene*LIGHT_ENTRY_SIZE;
        for(u32 off=0;off<LIGHT_ENTRY_SIZE;off+=4)g_w32(ctx,sp+STK_LIGHT_ENTRY+off,g_u32(ctx,entry+off));
        guest_call(ctx,PSO3_LightEntry_ByteSwap,sp+STK_LIGHT_ENTRY);guest_call(ctx,PSO3_TLightEditor_ApplyLightParams,sp+STK_LIGHT_ENTRY);
    }else guest_call(ctx,PSO3_TLightEditor_ApplyLightParams,G_LOGO_AREA_LIGHT);
    port_frame_leave(ctx,0x70);
}
/** 8009E6CC PSO3_TMapCsnCtrl_Dtor (22): destroy map controller r3, optionally freeing for positive r4. */
void port_TMapCsnCtrl_Dtor(CPUState* ctx){destroy5a(ctx,VTABLE_TMapCsnCtrl,PSO3_TObject_Dtor);}
/** 8009E724 PSO3_TMapCsnCtrl_Ctor (19): construct r3 map controller with r4 parent, generation and cleared state. */
void port_TMapCsnCtrl_Ctor(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+OBJECT_VTABLE,VTABLE_TMapCsnCtrl);g_w32(ctx,obj,g_u32(ctx,SD5A(-0x7B28)));guest_call(ctx,PSO3_TMapCsnCtrl_ClearField1C,obj);ctx->gpr[3]=obj;}
/** 8009E770 PSO3_TMapCsnCtrl_Create (15): allocate the global map controller with the configured parent. */
void port_TMapCsnCtrl_Create(CPUState* ctx){u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,TMAPCSN_SIZE);if(obj)obj=guest_call(ctx,PSO3_TMapCsnCtrl_Ctor,obj,g_u32(ctx,SD5A(-0x5054)));g_w32(ctx,SD5A(-0x58B8),obj);ctx->gpr[3]=obj;}
/** 800B1884 PSO3_TObjEnemyBase_ArePartsCompatible (52): return whether r3/r4 part flags contain a compatible pair. */
void port_TObjEnemyBase_ArePartsCompatible(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4];static const u32 pair[][2]={{0x2000,0x100},{0x4000,0x200},{0x8000,0x400},{0x10000,0x800},{0x40000,0x1000}};
    for(unsigned i=0;i<5;i++)if(((a&pair[i][0])&&(b&pair[i][1]))||((a&pair[i][1])&&(b&pair[i][0]))){ctx->gpr[3]=1;return;}ctx->gpr[3]=0;
}
/* TObjPlayer fields (named in readability round 3). */
enum {
    TARGETENTRY_BITS = 0x18,   /* Bits32 flag set of the target entry */
};

/** 800D1D94 PSO3_TObjPlayer_TargetEntry_Ctor (26): initialize target ID/sentinel, vectors and bit flags at r3. */
void port_TObjPlayer_TargetEntry_Ctor(CPUState* ctx){
    /* f32 0.0 constant; id 0xFFFF means no target */
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_Bits32_Ctor,obj+TARGETENTRY_BITS);set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x69B8));g_w16(ctx,obj,0xFFFF);g_w32(ctx,obj+4,0);
    store_fpr_f32(ctx,obj+8,0);store_fpr_f32(ctx,obj+0xC,0);store_fpr_f32(ctx,obj+0x10,0);g_w32(ctx,obj+0x14,0);g_w16(ctx,obj+2,0);guest_call(ctx,PSO3_Object_Set0E,obj+TARGETENTRY_BITS,0xFFFF);ctx->gpr[3]=obj;
}
/** 800D2974 PSO3_TObjPlayer_CallActionHelper29c0 (19): resolve r3/r4 action object; forward r5..r8 subrecord values. */
void port_TObjPlayer_CallActionHelper29c0(CPUState* ctx){u32 a=ctx->gpr[5],b=ctx->gpr[6],c=ctx->gpr[7],d=ctx->gpr[8];u32 obj=guest_call(ctx,PSO3_Object_DispatchFlag);guest_call(ctx,PSO3_Object_SetTwoByteFields,obj,a,b,c,d);}
/** 800D29C0 PSO3_Object_SetTwoByteFields (21): select r4 subarray and r5 entry, store low bytes of r6/r7. */
void port_Object_SetTwoByteFields(CPUState* ctx){u32 index=ctx->gpr[5],a=ctx->gpr[6],b=ctx->gpr[7],record=guest_call(ctx,PSO3_Object_SelectSub4Or14)+(index<<2);guest_call(ctx,PSO3_Record_SetByte0,record,a&0xFF);guest_call(ctx,PSO3_Record_SetByte1,record,b&0xFF);}
/** 800D8B34 PSO3_TObjPlayer_UnregisterFromField (8): unregister r3 player's field object. */
void port_TObjPlayer_UnregisterFromField(CPUState* ctx){guest_call(ctx,PSO3_TObjFieldBase_Unregister);}
/** 800DB27C PSO3_TObjPlayer_PosHistory_Ctor (12): initialize r3 position history and return it. */
void port_TObjPlayer_PosHistory_Ctor(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_Array16_InitFloatPairs,obj);ctx->gpr[3]=obj;}
/** 800DB2C4 PSO3_TObjPlayer_ScaleVec_Ctor (12): initialize r3 scale vector to one and return it. */
void port_TObjPlayer_ScaleVec_Ctor(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObjPlayer_SetVec3One,obj);ctx->gpr[3]=obj;}
/* TObjPlayer fields (named in readability round 3). */
enum {
    SCALEFX_BITS = 0xC,   /* Bits32 flag set of the move-speed scale effect */
};

/** 800DB47C PSO3_TObjPlayer_ScaleEffect5B0_Ctor (15): construct flags and movement-speed scale at r3. */
void port_TObjPlayer_ScaleEffect5B0_Ctor(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_Bits32_Ctor,obj+SCALEFX_BITS);guest_call(ctx,PSO3_TPlyOnCountOver_MoveSpeed_Init,obj);ctx->gpr[3]=obj;}
/** 800DC530 PSO3_TForceOperate_ClearClassSkillLevels (7): clear four bytes at r3; return address just past them. */
void port_TForceOperate_ClearClassSkillLevels(CPUState* ctx){u32 obj=ctx->gpr[3];for(u32 i=0;i<4;i++)g_w8(ctx,obj+i,0);ctx->gpr[3]=obj+4;}
/** 800DC7F8 PSO3_TForceOperate_ClearSkillsIfClass (12): clear class skill bytes and return r3 original record. */
void port_TForceOperate_ClearSkillsIfClass(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TForceOperate_ClearClassSkillLevels,obj);ctx->gpr[3]=obj;}
/** 800EC9C4 PSO3_TNpcPlayer_TargetPair_InitAndClear (42): reset target state, ten pairs and auxiliary flags. */
void port_TNpcPlayer_TargetPair_InitAndClear(CPUState* ctx){
    /* f32 1.0 and 0.0 from the constant pool seed the scale/offset floats; then ten pairs, flags, aux state */
    u32 obj=ctx->gpr[3];set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-0x6888));set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x6890));g_w16(ctx,obj,0xFFFF);g_w16(ctx,obj+2,0);g_w16(ctx,obj+4,0);g_w32(ctx,obj+8,0);store_fpr_f32(ctx,obj+0xC,1);store_fpr_f32(ctx,obj+0x10,0);
    for(u32 i=0;i<TARGET_PAIR_COUNT;i++)guest_call(ctx,PSO3_TNpcPlayer_TargetPair_Init,obj+TGT_PAIRS+i*4);
    set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x6890));store_fpr_f32(ctx,obj+TGT_FLOAT_3C,0);guest_call(ctx,PSO3_Bits32_Clear_80019AAC,obj+TGT_BITS_40);
    for(u32 i=0;i<6;i++)g_w8(ctx,obj+TGT_FLAG_BYTES+i,0);guest_call(ctx,PSO3_Struct_Clear2WordsF,obj+TGT_AUX_4C);
}
/** 800ECA6C PSO3_TNpcPlayer_TargetPairs_Construct (24): construct the pair array/auxiliaries and initialize r3 record. */
void port_TNpcPlayer_TargetPairs_Construct(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,SDK___construct_array,obj+TGT_PAIRS,PSO3_TNpcPlayer_TargetPair_CtorRet,0,4,TARGET_PAIR_COUNT);guest_call(ctx,PSO3_Bits32_Ctor,obj+TGT_BITS_40);guest_call(ctx,PSO3_Object_ProcessB,obj+TGT_AUX_4C);guest_call(ctx,PSO3_TNpcPlayer_TargetPair_InitAndClear,obj);ctx->gpr[3]=obj;}
/** 800ECD74 PSO3_Field0_EqualsAndMark_Thunk (10): clear record's first word, then mark its referenced object. */
void port_Field0_EqualsAndMark_Thunk(CPUState* ctx){u32 obj=ctx->gpr[3];g_w32(ctx,obj,0);guest_call(ctx,PSO3_Field0_EqualsAndMarkForDelete,obj);}
/** 800ECD9C PSO3_Object_DeleteIfField0EqualsAndFree (18): mark valid reference and optionally free r3 record. */
void port_Object_DeleteIfField0EqualsAndFree(CPUState* ctx){u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){guest_call(ctx,PSO3_Field0_EqualsAndMarkForDelete,obj);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}ctx->gpr[3]=obj;}
/** 8011E690 PSO3_TScene_CallDtorMemberThunk (33): lazily initialize and invoke the selected scene destructor member. */
void port_TScene_CallDtorMemberThunk(CPUState* ctx){scene_member5a(ctx,-0x532F,0x48,0x60);}
/** 8011EACC PSO3_TScene_CallCtorMemberThunk (33): lazily initialize and invoke the selected scene constructor member. */
void port_TScene_CallCtorMemberThunk(CPUState* ctx){scene_member5a(ctx,-0x5330,0x18,0x30);}
/** 8011EB50 PSO3_TScene_Dtor (30): destroy scene-specific resources, clear callbacks and release r3 scene. */
void port_TScene_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+OBJECT_VTABLE,VTABLE_TScene);guest_call(ctx,PSO3_TScene_UpdateNoOp,obj);guest_call(ctx,PSO3_TScene_CallDtorMemberThunk,obj);g_w32(ctx,SD5A(-0x5374),0);g_w32(ctx,SD5A(-0x5370),0);g_w32(ctx,SD5A(-0x536C),0);guest_call(ctx,PSO3_TObject_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);}ctx->gpr[3]=obj;
}
/** 8011EBC8 PSO3_TScene_Ctor (42): construct scene members, optional water waves and map indirect state. */
void port_TScene_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+OBJECT_VTABLE,VTABLE_TScene);g_w32(ctx,obj,g_u32(ctx,SD5A(-0x79B8)));g_w32(ctx,obj+0x1C,0);g_w32(ctx,obj+0x30,0);g_w32(ctx,obj+0x34,0);g_w32(ctx,obj+0x38,0x32);g_w32(ctx,obj+0x3C,0);guest_call(ctx,PSO3_TScene_CallCtorMemberThunk,obj);
    if(guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)==1&&g_u32(ctx,SD5A(-0x5390))){u32 map=g_u32(ctx,SD5A(-0x5394));if(map&&g_u32(ctx,map+0x14))guest_call(ctx,PSO3_TScene_CreateWaveEffects,obj);}
    guest_call(ctx,PSO3_MapInd0_Apply,obj);ctx->gpr[3]=obj;
}
/* TTriggerNotifier fields (named in readability round 3). */
enum {
    TRIGGER_NOTIFIED = 0xAC,   /* s32 non-zero: notify all slots at once (Create arg) */
};

/** 8013F1FC PSO3_TObjFieldBase_Create (36): construct r3 field effect from r4 position, r5 parent and r6 source. */
void port_TObjFieldBase_Create(CPUState* ctx){
    u32 obj=ctx->gpr[3],pos=ctx->gpr[4],parent=ctx->gpr[5],source=ctx->gpr[6];guest_call(ctx,PSO3_TObjFieldBase_Ctor,obj,parent);g_w32(ctx,obj+OBJECT_VTABLE,G_TTRIGGERNOTIFIER_VTABLE);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+OBJ_POSITION,pos);guest_call(ctx,PSO3_TObjFieldBase_AllocVolumes,obj,0x804598B0,1);guest_call(ctx,PSO3_TObjFieldBase_OrFlags30,obj,0x40000000);guest_call(ctx,PSO3_TObjFieldBase_AssignIdAndRegister,obj);guest_call(ctx,PSO3_Object_Set0Six,obj+0x98);g_w32(ctx,obj+0xB0,0);g_w32(ctx,obj+TRIGGER_NOTIFIED,source);ctx->gpr[3]=obj;
}
/** 80157598 PSO3_Fog_EnableAndApplyScreenShift (11): configure fog mode6 and apply display shift. */
void port_Fog_EnableAndApplyScreenShift(CPUState* ctx){guest_call(ctx,PSO3_Global_Set4fbc,6);guest_call(ctx,PSO3_Gx_ApplyScreenShift_8001E674);guest_call(ctx,PSO3_Fog_Enable_800FB95C);}
/* CharVisual fields (named in readability round 3). */
enum {
    COSTUME_SOURCE = 0x38,   /* ptr to the character visual record (costume source) */
    VIS_PARTS = 0x48,   /* 3 x u32 part values in the visual record (sorted copy at loader +0x68) */
    CHARVIS_SORTED_PARTS = 0x68,   /* u32[3] ascending-sorted part values */
    VIS_HEAD = 0x3E,   /* s16 head index of the visual record */
    CHARVIS_HEAD_AFS = 0x74,   /* u32[3] AFS load handles (index built with the head) */
    CHARVIS_PART_AFS = 0x80,   /* u32[3] AFS load handles (index from costume and part) */
};

/** 801853A0 PSO3_CharVisual_ApplyEffectiveCostume (47): load three costume-part pairs in priority order, stopping on failure. */
void port_CharVisual_ApplyEffectiveCostume(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_Table_Sort3Ascending,g_u32(ctx,obj+COSTUME_SOURCE)+VIS_PARTS,obj+CHARVIS_SORTED_PARTS);u32 costume=guest_call(ctx,PSO3_CharVisual_GetEffectiveCostume,g_u32(ctx,obj+COSTUME_SOURCE));
    for(u32 i=0;i<3;i++){u32 part=g_u32(ctx,obj+CHARVIS_SORTED_PARTS+i*4);u32 index=guest_call(ctx,PSO3_Table_ComputeIndex2,obj,costume,(u32)g_s16(ctx,g_u32(ctx,obj+COSTUME_SOURCE)+VIS_HEAD),part);u32 handle=guest_call(ctx,PSO3_TChCrLoadAfs_Create,obj,0xDB,index);g_w32(ctx,obj+CHARVIS_HEAD_AFS+i*4,handle);if(!handle)break;index=guest_call(ctx,PSO3_Table_ComputeIndex,obj,costume,part);g_w32(ctx,obj+CHARVIS_PART_AFS+i*4,guest_call(ctx,PSO3_TChCrLoadAfs_Create,obj,0xDB,index));}
}
