/* Battle batch4a: targeting, field transitions, effects and action records.
 * PAL guest ABI for every source disc; guest calls retain original order. */
#include "port.h"
#include "leafops.h"
#define SD4A(x) (0x80581F20u+(u32)(s32)(x))

/* Field names (offsets) of the game objects touched in this file. */
enum {
    /* any game object */
    OBJ_VTABLE = 0x18,              /* u32: vtable pointer (set to the class vtable while destroying) */
    OBJ_ID = 0x1C,                  /* u16: object id / owner id used by the field-object list */
    OBJ_AREA = 0x28,                /* u16: current area id */
    OBJ_SCENE_AREA = 0x2E,          /* u16: area id kept for scene-specific logic */
    /* TMainCursor / lock-on cursor */
    MCURSOR_POS = 0x40,             /* vec3: cursor position */
    MCURSOR_TARGET_REC = 0x60,      /* sub-record: +4 target object id, +6 sphere index (s16) */
    TARGET_WORDS = 0x3C,            /* lock-on target record: three u32 words (+0, +4, +8) */
    /* field object collision spheres */
    FIELDOBJ_SPHERES = 0xA4,        /* u32: -> array of collision spheres */
    SPHERE_STRIDE = 0x2C,           /* bytes per collision sphere */
    SPHERE_CENTER = 0x1C,           /* vec3 inside a sphere */
    /* TLockOnCursor target info */
    TINFO_ID = 0,                   /* u16: target id (0xFFFF = none) */
    TINFO_PAD = 2,                  /* u16 */
    TINFO_DISTANCE = 4,             /* f32: distance to target */
    TINFO_REC_8 = 8,                /* 4-byte sub-record */
    TINFO_REC_C = 0xC,              /* sub-record (card id) */
    TINFO_REC_14 = 0x14,            /* sub-record (card id) */
    /* TObjPlayer */
    PLAYER_SCENE_OBJ = 0x3E0,       /* u32: remembered current scene object */
    PLAYER_WARP_STATE = 0x550,      /* warp state record */
    PLAYER_ACTION_COUNT = 0x5E0,    /* counter record (set to 0 on reset) */
    PLAYER_VEC3_5FC = 0x5FC,        /* vec3 zeroed on reset */
    /* object holding a counted reference to another object */
    REFHOLDER_TARGET = 4,           /* u32: referenced object (cleared when its generation changed) */
    /* TTecFollowEffect */
    FOLLOWFX_KIND = 0x1C,
    FOLLOWFX_ZERO_20 = 0x20,
    FOLLOWFX_COLOR = 0x24,          /* RGBA copy */
    FOLLOWFX_POS = 0x34,            /* vec3 */
    FOLLOWFX_PARTICLE = 0x40,       /* particle position + RGBA */
    FOLLOWFX_ZERO_4C = 0x4C,
    FOLLOWFX_SCALE = 0x50,          /* f32: scale (f1 argument) */
    FOLLOWFX_OWNER = 0x54,
    FOLLOWFX_ZERO_58 = 0x58,        /* f32 0 */
    FOLLOWFX_ZERO_5C = 0x5C,        /* f32 0 */
    FOLLOWFX_OWNER_ID = 0x60,       /* u16: owner's object id */
    /* clamped counter object */
    CLAMP_COUNTER = 0x60,           /* s32 counter */
    /* TItemEffectWeapon */
    WEAPONFX_POOL_SLOT = 0x1C,      /* u32: pool slot (512 bytes) */
    WEAPONFX_ZERO_20 = 0x20,
    WEAPONFX_SOURCE = 0x24,         /* retained r5 source */
    WEAPONFX_ZERO_28 = 0x28,
    /* two-dice card request (0x8046DC68 vtable) */
    DICEREQ_VTABLE = 8,
    DICEREQ_ZERO_1C = 0x1C,
    DICEREQ_ZERO_20 = 0x20,
    DICEREQ_ZERO_24 = 0x24,
    DICEREQ_DICE = 0x28,            /* u32[2]: the two dice rolls (1..6) */
    /* assist table entries at 0x804D7428 */
    ASSIST_ENTRY_STRIDE = 0x14,     /* bytes per entry */
    ASSIST_EMPTY = 0,               /* s8: 0 = entry in use */
    ASSIST_ID = 2,                  /* s16 */
    ASSIST_PARAM1 = 8,              /* s8 */
    ASSIST_PARAM2 = 9,              /* s8 */
    /* stack slots */
    STK_TEMP_A = 8,                 /* sp+8: action record / f64 conversion buffer / particle pos */
    STK_TEMP_C = 0xC,               /* sp+0xC: low word of the int-to-double buffer / state copy */
    STK_FCTIW = 0x10,               /* sp+0x10: fctiw result (f64) */
    STK_FCTIW_LO = 0x14,            /* sp+0x14: low word of the fctiw result */
    STK_ACTION_STATE2 = 0x58        /* sp+0x58: second card-state snapshot in the action record */
};
#define I2D_HI_WORD 0x43300000u     /* high word of the 2^52 magic double (int to double conversion) */
#define SIGN_FLIP 0x80000000u       /* xor to bias a signed int for the magic double */
#define F64_I2D_BIAS G_F64_I2D_BIAS    /* f64 4503601774854144.0 = 2^52 + 2^31 (bias subtracted after conversion) */
#define F64_I2D_BIAS_B G_F64_I2D_BIAS_B  /* same f64 constant, second copy */
#define VTBL_SCREEN_CAPTURE G_VTBL_SCREEN_CAPTURE
#define VTBL_LIGHT_FLASH G_VTBL_LIGHT_FLASH
#define VTBL_PATH_PROJECTILE_A G_VTBL_PATH_PROJECTILE_A
#define VTBL_DICE_REQUEST G_VTBL_DICE_REQUEST
#define ASSIST_TABLE G_ASSIST_TABLE    /* table of 0x14-byte assist entries */
#define MAP_TRIPLE_TABLE G_MAP_TRIPLE_TABLE /* u32[3] per index: remapped 7->4, 8->0 */
#define MAP_FILE_LIST_ALT G_MAP_FILE_LIST_ALT /* alternate map file list (8 bytes per area) */
#define R2_F32_ZERO 0x6E50       /* r2-0x6E50: f32 0.0 */
#define R2_F32_ONE 0x6418        /* r2-0x6418: f32 1.0 */
#define R2_F32_CLAMP 0x6278      /* r2-0x6278: f32 7.5, clamp threshold */
#define R2_F32_DIE_SCALE 0x4794  /* r2-0x4794: f32 3.0517578125e-05 (1/32768) */
#define R2_F32_DIE_RANGE 0x4798  /* r2-0x4798: f32 1024.0 */
static void set_fpr_single(CPUState* c,unsigned r,f64 x){c->fpr[r]=(f64)(f32)x;c->ps1[r]=c->fpr[r];}
static f64 read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
static void store_fpr_f32(CPUState* c,u32 a,unsigned r){g_w32(c,a,lf_f32bits((f32)c->fpr[r]));}
static void stored4a(CPUState* c,u32 a,unsigned r){u64 bits=lf_f64bits(c->fpr[r]);g_w32(c,a,(u32)(bits>>32));g_w32(c,a+4,(u32)bits);}
static void restore4a(CPUState* c,unsigned r,f64 v,f64 p){union{f32 f;u32 u;}s={(f32)p};if(!(s.u&0x7F800000)&&(s.u&0x7FFFFF))s.u=0;c->fpr[r]=v;c->ps1[r]=s.f;}
static void destroy4a(CPUState* c,u32 vt,u32 base){u32 obj=c->gpr[3],flag=c->gpr[4];if(obj){g_w32(c,obj+OBJ_VTABLE,vt);guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,PSO3_Heap_Free,obj);}c->gpr[3]=obj;}

/** 8003155C PSO3_TScreenCaptureEffect_Dtor (22): destroy r3 effect; positive r4 frees its allocation. */
void port_TScreenCaptureEffect_Dtor(CPUState* ctx){destroy4a(ctx,VTBL_SCREEN_CAPTURE,PSO3_TObject_Dtor);}
/** 8009A5AC PSO3_TMainCursor_Action_GetKind (8): return the action record's kind byte. */
void port_TMainCursor_Action_GetKind(CPUState* ctx){guest_call(ctx,PSO3_GetByte0_8009a5cc,ctx->gpr[3]);}
/** 8009A99C PSO3_TMainCursor_SnapToTargetSphere (24): move r3 cursor to its selected collision sphere. */
void port_TMainCursor_SnapToTargetSphere(CPUState* ctx){
    u32 obj=ctx->gpr[3],id=guest_call(ctx,PSO3_Object_GetHalf4,obj+MCURSOR_TARGET_REC);
    u32 target=guest_call(ctx,PSO3_FieldObj_FindById_800B0D30,id);
    if(target){u32 index=guest_call(ctx,PSO3_TMainCursor_GetTargetSphereIdx,obj)&0xFF;guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+MCURSOR_POS,g_u32(ctx,target+FIELDOBJ_SPHERES)+index*SPHERE_STRIDE+SPHERE_CENTER);}
}
/** 8009A9FC PSO3_TMainCursor_GetTargetSphereIdx (10): return low byte of the signed sphere index. */
void port_TMainCursor_GetTargetSphereIdx(CPUState* ctx){ctx->gpr[3]=guest_call(ctx,PSO3_TMainCursor_GetS16At6,ctx->gpr[3]+MCURSOR_TARGET_REC)&0xFF;}
/** 8009D0F0 PSO3_TLockOnCursor_Target_GetU32At44 (9): return target record's third word. */
void port_TLockOnCursor_Target_GetU32At44(CPUState* ctx){guest_call(ctx,PSO3_TLockOnCursor_GetU32At8,ctx->gpr[3]+TARGET_WORDS);}
/** 8009D11C PSO3_TLockOnCursor_Target_GetU32At40 (9): return target record's second word. */
void port_TLockOnCursor_Target_GetU32At40(CPUState* ctx){guest_call(ctx,PSO3_TLockOnCursor_GetU32At4,ctx->gpr[3]+TARGET_WORDS);}
/** 8009D148 PSO3_TLockOnCursor_Target_GetU32At3C (9): return target record's first word. */
void port_TLockOnCursor_Target_GetU32At3C(CPUState* ctx){guest_call(ctx,PSO3_TLockOnCursor_GetU32At0_b,ctx->gpr[3]+TARGET_WORDS);}
/** 8009D190 PSO3_TLockOnCursor_TargetInfo_Init (23): reset r3 target, subrecords and distance. */
void port_TLockOnCursor_TargetInfo_Init(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TLOC_Start_SetCardId_Thunk,obj+TINFO_REC_C);guest_call(ctx,PSO3_TLOC_Start_SetCardId_Thunk,obj+TINFO_REC_14);guest_call(ctx,PSO3_Struct_Clear4Bytes,obj+TINFO_REC_8);
    set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-R2_F32_ZERO));g_w16(ctx,obj+TINFO_ID,0xFFFF);g_w16(ctx,obj+TINFO_PAD,0);store_fpr_f32(ctx,obj+TINFO_DISTANCE,0);ctx->gpr[3]=0xFFFF;
}
/** 800C5938 PSO3_TObjFieldBase_IsLocalPlayerObject (22): split-screen accepts all; otherwise compare owner IDs. */
void port_TObjFieldBase_IsLocalPlayerObject(CPUState* ctx){u32 obj=ctx->gpr[3];ctx->gpr[3]=guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0,obj)?1:g_u16(ctx,obj+OBJ_ID)==g_u32(ctx,SD4A(-0x5BB8));}
/** 800C5990 PSO3_TObj_SetAreaIdForScene (31): set r3 object's area to r4, retaining scene-specific previous area. */
void port_TObj_SetAreaIdForScene(CPUState* ctx){
    u32 obj=ctx->gpr[3],area=ctx->gpr[4];if(g_u16(ctx,obj+OBJ_ID)<0x1000){
        u32 scene=guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0,obj);
        if(scene<=2||scene==0x12)g_w16(ctx,obj+OBJ_SCENE_AREA,area);
        else {u32 special=guest_call(ctx,PSO3_Scene_GetCurrentSub_Thunk6,scene);if(special||scene==0xC||scene==0x20)g_w16(ctx,obj+OBJ_SCENE_AREA,area);}
    }g_w16(ctx,obj+OBJ_AREA,area);
}
/** 800CC05C PSO3_TObjPlayer_StoreCurrentSceneObj (12): remember the current scene object on r3 player. */
void port_TObjPlayer_StoreCurrentSceneObj(CPUState* ctx){u32 obj=ctx->gpr[3];g_w32(ctx,obj+PLAYER_SCENE_OBJ,guest_call(ctx,PSO3_Scene_GetCurrentSceneObj,obj));}
/** 800D2570 PSO3_TObjMapWarp_SetAndClearFlags (20): prepare warp state and clear battle active flags. */
void port_TObjMapWarp_SetAndClearFlags(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObjMapWarp_SetFlags8,obj+PLAYER_WARP_STATE,0x406);guest_call(ctx,PSO3_Object_ProcessSub340C,obj);guest_call(ctx,PSO3_TObjPlayer_ClearFlags334,obj,0x100);guest_call(ctx,PSO3_Battle_ClearActiveBit,g_u32(ctx,SD4A(-0x5BB8)));}
/** 800DC1CC PSO3_Object_ProcessC (12): initialize r3 record and return the record. */
void port_Object_ProcessC(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_Struct_InitFFFF3,obj);ctx->gpr[3]=obj;}
/** 800E8D90 PSO3_TObjPlayer_ResetActionState (24): clear action flags, resume motion and zero velocities. */
void port_TObjPlayer_ResetActionState(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObjMotion_ClearFlags30,obj,0xF00);guest_call(ctx,PSO3_TObjPlayer_ClearFlags334,obj,0x80);guest_call(ctx,PSO3_TPlyOnCountOver_SetU32At4,obj+PLAYER_ACTION_COUNT,0);guest_call(ctx,PSO3_TObjMotion_ResumeMotion_800E0928,obj);guest_call(ctx,PSO3_TObjPlayer_ClearVelocity,obj);guest_call(ctx,PSO3_TObjPlayer_ZeroVec3,obj+PLAYER_VEC3_5FC);}
/** 800ECC20 PSO3_Field0_Equals_Thunk2 (20): validate a referenced object's generation; return surviving pointer. */
void port_Field0_Equals_Thunk2(CPUState* ctx){u32 obj=ctx->gpr[3],ref=g_u32(ctx,obj+REFHOLDER_TARGET);if(ref&&!guest_call(ctx,PSO3_Field0_Equals,ref,g_u32(ctx,SD4A(-0x7F40))))g_w32(ctx,obj+REFHOLDER_TARGET,0);ctx->gpr[3]=g_u32(ctx,obj+REFHOLDER_TARGET);}
/** 800ECC70 PSO3_Field0_EqualsAndMarkForDelete (15): mark a still-valid referenced object for deletion. */
void port_Field0_EqualsAndMarkForDelete(CPUState* ctx){u32 obj=ctx->gpr[3];if(guest_call(ctx,PSO3_Field0_Equals_Thunk2,obj))guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,g_u32(ctx,obj+REFHOLDER_TARGET));}
/** 801200E8 PSO3_Area_GetMapFileList (26): return normal/alternate map file list for signed r3 area. */
void port_Area_GetMapFileList(CPUState* ctx){u32 area=ctx->gpr[3];if((s32)area>0x23){ctx->gpr[3]=0;return;}u32 alt=guest_call(ctx,PSO3_Mode_UseAltAssetSet,area);ctx->gpr[3]=g_u32(ctx,(alt?MAP_FILE_LIST_ALT:G_CITY_MAP_DESC)+(area<<3));}
/** 80141328 PSO3_TLightFlashEffect_Dtor (22): destroy r3 light effect; r4 controls freeing. */
void port_TLightFlashEffect_Dtor(CPUState* ctx){destroy4a(ctx,VTBL_LIGHT_FLASH,PSO3_TObject_Dtor);}
/** 80141444 PSO3_TTecFollowEffect_Ctor (47): initialize follow effect from color/position/owner and f1 scale. */
void port_TTecFollowEffect_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3],color=ctx->gpr[4],pos=ctx->gpr[5],kind=ctx->gpr[6],owner=ctx->gpr[7],parent=ctx->gpr[8];
    f64 saved=ctx->fpr[31],paired=ctx->ps1[31],scale=ctx->fpr[1];u32 sp=port_frame_enter(ctx,0x40);ctx->fpr[31]=scale;
    guest_call(ctx,PSO3_TObject_Ctor_80134A60,obj,parent);g_w32(ctx,obj+OBJ_VTABLE,VTBL_LIGHT_FLASH);guest_call(ctx,PSO3_TParticleCtrl_CopyRgba_80035654,obj+FOLLOWFX_COLOR,color);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+FOLLOWFX_POS,pos);
    g_w32(ctx,obj+FOLLOWFX_KIND,kind);set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-R2_F32_ONE));g_w32(ctx,obj+FOLLOWFX_ZERO_4C,0);store_fpr_f32(ctx,obj+FOLLOWFX_SCALE,31);g_w32(ctx,obj+FOLLOWFX_OWNER,owner);g_w32(ctx,obj+FOLLOWFX_ZERO_20,0);store_fpr_f32(ctx,obj+FOLLOWFX_ZERO_58,0);store_fpr_f32(ctx,obj+FOLLOWFX_ZERO_5C,0);
    u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,g_u32(ctx,obj+FOLLOWFX_OWNER));g_w16(ctx,obj+FOLLOWFX_OWNER_ID,id);guest_call(ctx,PSO3_ParticleCtrl_CopyPosAndRgba2,obj+FOLLOWFX_PARTICLE,sp+STK_TEMP_A,g_u16(ctx,obj+FOLLOWFX_OWNER_ID));ctx->gpr[3]=obj;restore4a(ctx,31,saved,paired);port_frame_leave(ctx,0x40);
}
/** 8014EB60 PSO3_Object_ClampField60 (18): clamp signed counter to7 at the original float threshold. */
void port_Object_ClampField60(CPUState* ctx){
    u32 obj=ctx->gpr[3],value=g_u32(ctx,obj+CLAMP_COUNTER),sp=port_frame_enter(ctx,0x10);set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-R2_F32_CLAMP));
    g_w32(ctx,sp+STK_TEMP_A,I2D_HI_WORD);g_w32(ctx,sp+STK_TEMP_C,value^SIGN_FLIP);ctx->fpr[2]=read_f64(ctx,F64_I2D_BIAS);ctx->fpr[1]=read_f64(ctx,sp+STK_TEMP_A);set_fpr_single(ctx,1,ctx->fpr[1]-ctx->fpr[2]);
    if(!(ctx->fpr[1]>=ctx->fpr[0]))g_w32(ctx,obj+CLAMP_COUNTER,7);port_frame_leave(ctx,0x10);
}
/** 80188460 PSO3_Table_MapTriple (22): copy three entries for r3 into r4, translating7/8 to4/0. */
void port_Table_MapTriple(CPUState* ctx){u32 index=ctx->gpr[3],out=ctx->gpr[4];for(u32 i=0;i<3;i++){u32 v=g_u32(ctx,MAP_TRIPLE_TABLE+(index*3+i)*4);g_w32(ctx,out+i*4,v==7?4:v==8?0:v);}ctx->gpr[3]=12;}
/** 8019B128 PSO3_TPathProjectileA_Dtor (22): destroy r3 projectile and optionally free. */
void port_TPathProjectileA_Dtor(CPUState* ctx){destroy4a(ctx,VTBL_PATH_PROJECTILE_A,PSO3_TObjPathObj_Dtor);}
/** 801D69BC PSO3_TItemEffectWeapon_Dtor (25): release effect pool slot, base and optional temp allocation. */
void port_TItemEffectWeapon_Dtor(CPUState* ctx){u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TItemEffectWeapon);guest_call(ctx,PSO3_TItemEffectWeapon_PoolFree,g_u32(ctx,obj+WEAPONFX_POOL_SLOT));guest_call(ctx,PSO3_TItemMagSub_DestroyBase,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_TempHeap_FreeTo,obj);}ctx->gpr[3]=obj;}
/** 801D6A20 PSO3_TItemEffectWeapon_Ctor (24): construct effect, acquire pool storage, retain r5 source. */
void port_TItemEffectWeapon_Ctor(CPUState* ctx){u32 obj=ctx->gpr[3],source=ctx->gpr[5];guest_call(ctx,PSO3_TItemSubEffBase_Ctor);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TItemEffectWeapon);g_w32(ctx,obj,g_u32(ctx,SD4A(-0x71B0)));g_w32(ctx,obj+WEAPONFX_POOL_SLOT,guest_call(ctx,PSO3_TItemEffectWeapon_PoolAlloc));g_w32(ctx,obj+WEAPONFX_SOURCE,source);g_w32(ctx,obj+WEAPONFX_ZERO_20,0);g_w32(ctx,obj+WEAPONFX_ZERO_28,0);ctx->gpr[3]=obj;}
/** 801D6AAC PSO3_TItemEffectWeapon_PoolAlloc (19): reserve first free512-byte slot, or return0. */
void port_TItemEffectWeapon_PoolAlloc(CPUState* ctx){u32 flags=g_u32(ctx,SD4A(-0x495C));for(u32 i=0;i<16;i++)if(!g_u32(ctx,flags+i*4)){g_w32(ctx,flags+i*4,1);ctx->gpr[3]=g_u32(ctx,SD4A(-0x4960))+(i<<9);return;}ctx->gpr[3]=0;}
/** 801F0088 PSO3_CardReq_Req8046dc68_Create (20): allocate and initialize the two-die request. */
void port_CardReq_Req8046dc68_Create(CPUState* ctx){u32 owner=ctx->gpr[3],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0x30);if(obj)obj=guest_call(ctx,PSO3_CardReq_Req8046dc68_Dtor,obj,owner);ctx->gpr[3]=obj;}
/** 801F04AC PSO3_CardReq_Req8046dc68_Ctor (22): despite symbol name, destroy request and optionally free. */
void port_CardReq_Req8046dc68_Ctor(CPUState* ctx){u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+DICEREQ_VTABLE,VTBL_DICE_REQUEST);guest_call(ctx,PSO3_TCardRequestBase_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}ctx->gpr[3]=obj;}
/** 801F0504 PSO3_CardReq_Req8046dc68_Dtor (59): despite symbol name, construct request with two random dice. */
void port_CardReq_Req8046dc68_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x60);f64 saved[3],paired[3];for(unsigned i=0;i<3;i++){saved[i]=ctx->fpr[29+i];paired[i]=ctx->ps1[29+i];}
    guest_call(ctx,PSO3_OwnedTask_Create);g_w32(ctx,obj+DICEREQ_VTABLE,VTBL_DICE_REQUEST);set_fpr_single(ctx,30,g_f32(ctx,GUEST_R2-R2_F32_DIE_SCALE));ctx->fpr[29]=read_f64(ctx,F64_I2D_BIAS_B);set_fpr_single(ctx,31,g_f32(ctx,GUEST_R2-R2_F32_DIE_RANGE));
    g_w32(ctx,obj+DICEREQ_ZERO_1C,0);g_w32(ctx,obj+DICEREQ_ZERO_20,0);g_w32(ctx,obj+DICEREQ_ZERO_24,0);
    for(u32 i=0;i<2;i++){u32 random=guest_call(ctx,SDK_rand);g_w32(ctx,sp+STK_TEMP_C,random^SIGN_FLIP);g_w32(ctx,sp+STK_TEMP_A,I2D_HI_WORD);ctx->fpr[0]=read_f64(ctx,sp+STK_TEMP_A);set_fpr_single(ctx,0,ctx->fpr[0]-ctx->fpr[29]);set_fpr_single(ctx,0,ctx->fpr[30]*ctx->fpr[0]);set_fpr_single(ctx,0,ctx->fpr[31]*ctx->fpr[0]);lf_fctiw(ctx,0,0,1);stored4a(ctx,sp+STK_FCTIW,0);s32 value=g_s32(ctx,sp+STK_FCTIW_LO);g_w32(ctx,obj+DICEREQ_DICE+i*4,(u32)(value-port_div(value,6)*6+1));}
    ctx->gpr[3]=obj;for(unsigned i=0;i<3;i++)restore4a(ctx,29+i,saved[i],paired[i]);port_frame_leave(ctx,0x60);
}
/** 80209DD8 PSO3_TCFigureCreatureBase_PushActionRecord7 (35): enqueue a pair of current card-state snapshots. */
void port_TCFigureCreatureBase_PushActionRecord7(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x170),owner=guest_call(ctx,PSO3_TCFigureCreatureBase_GetOwnerCardData_80210960,obj);u32 queue=guest_call(ctx,PSO3_Obj_GetSub20_801DEA0C,owner);
    if(queue){guest_call(ctx,PSO3_ActionRecord_Init,sp+STK_TEMP_A);u32 slot=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,obj,0xFFFFFFFF),state=guest_call(ctx,PSO3_CardSlot_GetSubD8_80144FA0,slot);guest_call(ctx,PSO3_CardSlotState_Copy_801EDB50,sp+STK_TEMP_C,state);slot=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,obj,0xFFFFFFFF);state=guest_call(ctx,PSO3_CardSlot_GetSubD8_80144FA0,slot);guest_call(ctx,PSO3_CardSlotState_Copy_801EDB50,sp+STK_ACTION_STATE2,state);g_w32(ctx,sp+STK_TEMP_A,7);guest_call(ctx,PSO3_ActionRecordQueue_Push,queue,sp+STK_TEMP_A);}port_frame_leave(ctx,0x170);
}
/** 8020C794 PSO3_TCFigureCreatureBase_FindAssistEntryById (44): write matching assist's signed parameters to r4/r5. */
void port_TCFigureCreatureBase_FindAssistEntryById(CPUState* ctx){
    u32 obj=ctx->gpr[3],out1=ctx->gpr[4],out2=ctx->gpr[5];s32 id=(s16)ctx->gpr[6];u32 slot=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,obj,0xFFFFFFFF),state=guest_call(ctx,PSO3_CardSlot_GetSubD8_80144FA0,slot);s32 count=(s32)guest_call(ctx,PSO3_Global_Get4410,state);
    for(s32 i=0;i<count;i++){u32 entry=ASSIST_TABLE+(u32)i*ASSIST_ENTRY_STRIDE;if(!g_s8(ctx,entry+ASSIST_EMPTY)&&g_s16(ctx,entry+ASSIST_ID)==id){g_w32(ctx,out1,g_s8(ctx,entry+ASSIST_PARAM1));g_w32(ctx,out2,g_s8(ctx,entry+ASSIST_PARAM2));ctx->gpr[3]=1;return;}}ctx->gpr[3]=0;
}
