/* Battle3b: field registry, player effects, map records and battle visuals. */
#include "port.h"
#include "leafops.h"
#define SD3B(x) (0x80581F20u+(u32)(s32)(x))

/* Field object (TObjFieldBase) offsets. */
enum {
    FIELDOBJ_ID = 0x1C,           /* u16 registry ID, 0xFFFF = unassigned */
    FIELDOBJ_CATEGORY = 0x30,     /* u32 flags; bits 0x70000000 pick the ID allocator */
    FIELDOBJ_VOLUME_WORLD = 0x9C, /* -> per-volume world-position array (4 bytes each) */
    FIELDOBJ_SHARED_SLOT = 0xA0,  /* inline one-entry array used by the shared-volume mode */
    FIELDOBJ_VOLUMES = 0xA4,      /* -> collision volumes (VOLUME_SIZE bytes each) */
    FIELDOBJ_VOLUME_COUNT = 0xA8, /* s32 number of volumes */
    VOLUME_SIZE = 0x2C
};
/* ID registry globals (r13 small-data block). */
#define REG_COUNT SD3B(-0x56E0)       /* number of registered objects */
#define REG_COUNT_BELOW_1000 SD3B(-0x56DC)
#define REG_COUNT_BELOW_4000 SD3B(-0x56D8)
#define REG_COUNT_OTHER SD3B(-0x56D4)
#define REG_LIST G_FIELD_REGISTRY          /* sorted array of object pointers */
/* TObjPlayer offsets. */
enum { OBJ_VTABLE = 0x18 };  /* every game object (TObject): vtable pointer */
enum { PLAYER_STAT_RECORD = 0x2B0, PLAYER_STATE_FLAGS = 0x890 };
#define PLAYER_STATE_SPECIAL 0x10     /* flag: use the fixed HP scale instead of the race table */
#define RACE_SCALE_TABLE G_RACE_SCALE_TABLE  /* per race 8 bytes: f32 TP scale, f32 HP scale */
/* Item search globals. */
#define ITEM_SEARCH_KEY SD3B(-0x5590)
#define ITEM_SEARCH_COUNT SD3B(-0x5588)
enum { ITEM_CHILD_LAYER = 0x1C4, ITEMNODE_FIRST_CHILD = 0x14, ITEMNODE_NEXT = 0xC };
/* Area technique / projectile effect (TEffect) offsets. */
enum {
    TEFF_OWNER = 0x1C, TEFF_VTABLE = 0x18, TEFF_POS = 0x20, TEFF_VELOCITY = 0x48,
    TEFF_SPEED = 0x64, TEFF_PREV_POS = 0x78, TEFF_HIT_INFO = 0xF8, TEFF_TARGETABLE = 0x128,
    TARGETS_COUNT = 0x80, TARGET_RECORD_HIT_INFO = 0x40,
    TEFF_VT_NO_TARGETS = 0x18, TEFF_VT_ON_HIT = 0x20,
    TEFF_CHECK_MASK = 0x100,      /* csnVector collision mask */
    TECHAREA_PLAYER_STATE = 0x828
};
/* Scroll widget / scroll window offsets. */
enum { SCROLLOBJ_SCROLL_Y = 0x4C, SCROLLOBJ_ROW = 0x76, SCROLLOBJ_WIDGET = 0x88 };
#define SCROLLWIN_WIDGET_DEF G_SCROLLWIN_WIDGET_DEF
/* Character visual offsets. */
enum { VISUAL_FLAGS = 0x32, VISUAL_COUNT = 0x33, VISUAL_SCENE = 0x1C, VISUAL_COSTUME = 0x31, VISUAL_STATE = 0x60 };
/* TAdScrollWinGC offsets. */
enum { ADSCROLL_SPRITE = 0x1C, ADSCROLL_ALPHA = 0x3C, ADSCROLL_CHILD = 0x40, ADSCROLL_MODE = 0x4C, ADSCROLL_AGE = 0x50, SEAT_SCROLL_INPUT = 0x3A };
/* Int-to-double magic: high word 0x43300000 with the biased int in the low word. */
#define INT_TO_F64_HI 0x43300000u
#define SIGN_BIAS 0x80000000u
#define INT_TO_F64_BIAS_CONST 0x804128E8u  /* f64 4503601774854144.0: 2^52 + 2^31, subtracted after the int-to-double trick */
#define TPATHPROJECTILEB_VTABLE G_TPATHPROJECTILEB_VTABLE  /* vtable written by the TPathProjectileB destructor */
static void set_fpr_single(CPUState* c,unsigned r,f64 x){c->fpr[r]=(f64)(f32)x;c->ps1[r]=c->fpr[r];}
static void store_fpr_f32(CPUState* c,u32 a,unsigned r){g_w32(c,a,lf_f32bits((f32)c->fpr[r]));}
static f64 read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
static void restore3b(CPUState* c,unsigned r,f64 x,f64 paired){
    union{f32 f;u32 u;}p={(f32)paired};if(!(p.u&0x7F800000)&&(p.u&0x7FFFFF))p.u=0;
    c->fpr[r]=x;c->ps1[r]=p.f;
}
/** Insert a valid field object into the sorted registry and increment its ID-family count. */
/* 800B0BDC PSO3_TObjFieldBase_Register: 85 original instructions. */
void port_TObjFieldBase_Register(CPUState* ctx){
    u32 obj=ctx->gpr[3],id=g_u16(ctx,obj+FIELDOBJ_ID),list=REG_LIST;
    /* Unassigned IDs (0xFFFF) are never registered. */
    if(id==0xFFFF){ctx->gpr[3]=id;return;}
    u32 count=g_u32(ctx,REG_COUNT),index=count;
    /* Binary-search the sorted list; an ID already present is left alone. */
    s32 hi=(s32)count-1;
    if(hi>-1&&id<g_u16(ctx,g_u32(ctx,list+4*(u32)hi)+FIELDOBJ_ID)){
        s32 lo=0;
        while(lo<hi){s32 mid=(s32)((u32)lo+(u32)hi)/2;
            if(g_u16(ctx,g_u32(ctx,list+4*(u32)mid)+FIELDOBJ_ID)<id)lo=mid+1;else hi=mid;}
        index=(u32)lo;
        if(id==g_u16(ctx,g_u32(ctx,list+4*index)+FIELDOBJ_ID)){ctx->gpr[3]=id;return;}
        guest_call(ctx,SDK_memmove,list+4*(index+1),list+4*index,4*(count-index));
    }
    /* Store the pointer and bump the total and the per-ID-range counter. */
    g_w32(ctx,list+4*index,obj);g_w32(ctx,REG_COUNT,g_u32(ctx,REG_COUNT)+1);
    u32 family=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,obj)&0xFFFF;
    u32 counter=family<0x1000?REG_COUNT_BELOW_1000:family<0x4000?REG_COUNT_BELOW_4000:REG_COUNT_OTHER;
    g_w32(ctx,counter,g_u32(ctx,counter)+1);ctx->gpr[3]=id;
}
/** Share a single collision volume and refresh its world position. */
/* 800B26B0 PSO3_TObjFieldBase_UseSharedVolume: 17 original instructions. */
void port_TObjFieldBase_UseSharedVolume(CPUState* ctx){
    u32 obj=ctx->gpr[3];g_w32(ctx,obj+FIELDOBJ_VOLUME_COUNT,1);g_w32(ctx,obj+FIELDOBJ_VOLUMES,ctx->gpr[4]);
    g_w32(ctx,obj+FIELDOBJ_VOLUME_WORLD,obj+FIELDOBJ_SHARED_SLOT);guest_call(ctx,PSO3_TObjFieldBase_UpdateVolumeWorldPos,obj);ctx->gpr[3]=g_u32(ctx,obj+FIELDOBJ_VOLUMES);
}
/** Allocate private collision volumes and their parallel world-position entries when absent. */
/* 800B2754 PSO3_TObjFieldBase_AllocVolumes: 49 original instructions. */
void port_TObjFieldBase_AllocVolumes(CPUState* ctx){
    u32 obj=ctx->gpr[3],src=ctx->gpr[4],count=ctx->gpr[5];
    if(!g_u32(ctx,obj+FIELDOBJ_VOLUMES)){
        g_w32(ctx,obj+FIELDOBJ_VOLUME_COUNT,count);g_w32(ctx,obj+FIELDOBJ_VOLUMES,guest_call(ctx,PSO3_OperatorNew_800A5494,count*VOLUME_SIZE));
        for(s32 i=0;i<(s32)g_u32(ctx,obj+FIELDOBJ_VOLUME_COUNT);i++)
            guest_call(ctx,PSO3_Struct2c_CopyMixed,g_u32(ctx,obj+FIELDOBJ_VOLUMES)+(u32)i*VOLUME_SIZE,src+(u32)i*VOLUME_SIZE);
        guest_call(ctx,PSO3_TObjFieldBase_UpdateVolumeWorldPos,obj);
    }
    if(!g_u32(ctx,obj+FIELDOBJ_VOLUME_WORLD)){
        count=g_u32(ctx,obj+FIELDOBJ_VOLUME_COUNT);u32 mem=guest_call(ctx,PSO3_OperatorNew_800A5494,count*4+0x10);
        g_w32(ctx,obj+FIELDOBJ_VOLUME_WORLD,guest_call(ctx,SDK___construct_new_array,mem,PSO3_Bits32_Ctor,0,4,count));
    }
    ctx->gpr[3]=g_u32(ctx,obj+FIELDOBJ_VOLUMES);
}
/** Assign an ID from the object's category-specific allocator, retaining an existing ID. */
/* 800C5B38 PSO3_TObjFieldBase_AssignObjectId: 39 original instructions. */
void port_TObjFieldBase_AssignObjectId(CPUState* ctx){
    u32 obj=ctx->gpr[3],span=ctx->gpr[4];
    /* Only objects without an ID get one; the category bits choose the allocator. */
    if(g_u16(ctx,obj+FIELDOBJ_ID)==0xFFFF){
        u32 category=g_u32(ctx,obj+FIELDOBJ_CATEGORY)&0x70000000;
        u32 allocator=category==0x10000000?PSO3_Global_ReserveSpan:category==0x20000000?PSO3_Counter_Wrap4000:PSO3_IdAlloc_Reserve;
        g_w16(ctx,obj+FIELDOBJ_ID,guest_call(ctx,allocator,span));
    }
    ctx->gpr[3]=g_u16(ctx,obj+FIELDOBJ_ID);
}
/** Compare the player's scene object against the active scene. */
/* 800CC018 PSO3_TObjPlayer_IsInCurrentSceneObj: 17 original instructions. */
void port_TObjPlayer_IsInCurrentSceneObj(CPUState* ctx){
    u32 obj=ctx->gpr[3],scene=guest_call(ctx,PSO3_Scene_GetCurrentSceneObj);
    ctx->gpr[3]=guest_call(ctx,PSO3_TObjPlayer_Get3E0,obj)==scene;
}
/** Play a positioned sound only for a player belonging to the visible scene. */
/* 800CE02C PSO3_TObjPlayer_PlaySeIfInScene: 21 original instructions. */
void port_TObjPlayer_PlaySeIfInScene(CPUState* ctx){
    u32 obj=ctx->gpr[3],se=ctx->gpr[4];
    if(guest_call(ctx,PSO3_TObjPlayer_IsInCurrentSceneObj,obj)){u32 pos=guest_call(ctx,PSO3_TObjFieldBase_GetPosPtr,obj);guest_call(ctx,PSO3_SE_Play_80130608,se,pos,0,0);}
}
/* 800D2500 PSO3_Field_Store_Thunk: 8 original instructions. */
void port_Field_Store_Thunk(CPUState* ctx){guest_call(ctx,PSO3_Field_Store);}
/** Apply the player's class-specific HP growth to their stat record. */
/* 800D35C8 PSO3_Player_GrowHP: 17 original instructions. */
void port_Player_GrowHP(CPUState* ctx){
    u32 player=ctx->gpr[3],growth=ctx->gpr[4],cls=guest_call(ctx,PSO3_ClassTable_GetForPlayer,player);
    guest_call(ctx,PSO3_ApplyStatGrowth,growth,g_u32(ctx,player+PLAYER_STAT_RECORD)+6,(u32)g_s16(ctx,cls+6));
}
/** Initialize the recursive live-item search key and visit the object's child layer. */
/* 800EB46C PSO3_Item_GetFieldD8IfAlive_Thunk: 12 original instructions. */
void port_Item_GetFieldD8IfAlive_Thunk(CPUState* ctx){
    u32 obj=ctx->gpr[3];g_w32(ctx,ITEM_SEARCH_KEY,ctx->gpr[4]);g_w32(ctx,ITEM_SEARCH_COUNT,0);
    guest_call(ctx,PSO3_Item_GetFieldD8IfAlive,g_u32(ctx,obj+ITEM_CHILD_LAYER));
}
/** Depth-first search for a live item with the requested D8 value. */
/* 800EBD60 PSO3_Item_GetFieldD8IfAlive: 37 original instructions. */
void port_Item_GetFieldD8IfAlive(CPUState* ctx){
    u32 node=g_u32(ctx,ctx->gpr[3]+ITEMNODE_FIRST_CHILD);
    while(node){
        if(guest_call(ctx,PSO3_TObj_IsAliveInLayer,node)){
            u32 ref=guest_call(ctx,PSO3_ObjRef1C_GetIfAlive,node);
            if(ref){
                u32 value=guest_call(ctx,PSO3_TItem_Get_D8_8003BD0C,ref);
                if(g_u32(ctx,ITEM_SEARCH_KEY)==value){ctx->gpr[3]=node;return;}
                g_w32(ctx,ITEM_SEARCH_COUNT,g_u32(ctx,ITEM_SEARCH_COUNT)+1);
            }
        }
        if(guest_call(ctx,PSO3_Item_GetFieldD8IfAlive,node))return;
        node=g_u32(ctx,node+ITEMNODE_NEXT);
    }
    ctx->gpr[3]=0;
}
/** Retrieve the racial HP scale, with the special player-state override. */
/* 800EF450 PSO3_TObjPlayer_GetRaceHpScale: 18 original instructions. */
void port_TObjPlayer_GetRaceHpScale(CPUState* ctx){
    u32 player=ctx->gpr[3];
    if(g_u32(ctx,player+PLAYER_STATE_FLAGS)&PLAYER_STATE_SPECIAL)set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-0x6838 /* f32 0.0 */));
    else {u32 race=guest_call(ctx,PSO3_TObjPlayer_GetRaceType3D4,player);set_fpr_single(ctx,1,g_f32(ctx,RACE_SCALE_TABLE+race*8+4));}
}
/* 800EF498 PSO3_TObjPlayer_GetRaceTpScale: 12 original instructions. */
void port_TObjPlayer_GetRaceTpScale(CPUState* ctx){
    u32 race=guest_call(ctx,PSO3_TObjPlayer_GetRaceType3D4);set_fpr_single(ctx,1,g_f32(ctx,RACE_SCALE_TABLE+race*8));
}
/** Search the current map-index header for a short ID. */
/* 8011E164 PSO3_MapInd0_Find: 16 original instructions. */
void port_MapInd0_Find(CPUState* ctx){
    u32 map=g_u32(ctx,SD3B(-0x5338)),id=ctx->gpr[4]&0xFFFF,result=0;
    if(map){u32 count=g_u32(ctx,map+4);
        if((s32)count>0)for(u32 i=0;i<count;i++)if(g_u16(ctx,map+8+i*8)==id){result=map+8+i*8;break;}}
    ctx->gpr[3]=result;
}
/** Locate the map section's short/float record and copy it into the caller's key. */
/* 8011E4A0 PSO3_MapSection_FindById: 45 original instructions. */
void port_MapSection_FindById(CPUState* ctx){
    u32 dst=ctx->gpr[4],section=g_u32(ctx,SD3B(-0x535C)),records=0; s32 count=0;
    for(;;){s32 type=g_s16(ctx,section);
        if(type==-1)break;
        if(type&1){count=g_s16(ctx,section+4);records=section+8;break;}
        if(!(type&2)){ctx->gpr[3]=0;return;}
        section+=(u32)((g_s16(ctx,section+2)/2+2)*2);
    }
    for(; (s16)count>0;count--,records+=0x14){
        if(g_u16(ctx,records)==g_u16(ctx,dst)){
            guest_call(ctx,PSO3_Struct14_CopyShortsFloats,dst,records);ctx->gpr[3]=1;return;}
    }
    ctx->gpr[3]=0;
}
/** A null or inactive technique target cannot receive an effect. */
/* 80141600 PSO3_TTec_TargetIsValid: 14 original instructions. */
void port_TTec_TargetIsValid(CPUState* ctx){
    if(ctx->gpr[3])ctx->gpr[3]=guest_call(ctx,PSO3_Object_Check96Is1)!=0;else ctx->gpr[3]=0;
}
static u32 targets3b(CPUState* ctx,u32 obj){
    u32 owner=g_u32(ctx,obj+TEFF_OWNER),id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,owner)&0xFFFF,target=PSO3_TechArea_CollectTargets;
    if(id<4&&!guest_call(ctx,PSO3_Get0_800121c4,g_u32(ctx,obj+TEFF_OWNER)+TECHAREA_PLAYER_STATE))target=PSO3_FieldObjRegistry_ResolveCollisions;
    return guest_call(ctx,target,obj,g_u32(ctx,obj+TEFF_OWNER));
}
static void no_targets3b(CPUState* ctx,u32 obj){
    guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+TEFF_VTABLE)+TEFF_VT_NO_TARGETS),obj);guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,obj);
}
static void hit_target3b(CPUState* ctx,u32 obj,u32 record){
    if(!guest_call(ctx,PSO3_TTec_TargetIsValid,g_u32(ctx,record)))return;
    u32 target=g_u32(ctx,record);if(!target)return;
    g_w32(ctx,obj+TEFF_HIT_INFO,g_u32(ctx,record+TARGET_RECORD_HIT_INFO));
    guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+TEFF_VTABLE)+TEFF_VT_ON_HIT),obj,target);
}
/** Apply the alternate area technique to its first eligible target. */
/* 801455C8 PSO3_TechArea_ApplyToTargetsAlt: 63 original instructions. */
void port_TechArea_ApplyToTargetsAlt(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(!g_u32(ctx,obj+TEFF_TARGETABLE)){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,obj);return;}
    u32 targets=targets3b(ctx,obj);if(!targets)no_targets3b(ctx,obj);else hit_target3b(ctx,obj,targets);
}
/** Apply an area technique to every collected target, re-reading the mutable count. */
/* 801456C4 PSO3_TechArea_ApplyToTargets: 72 original instructions. */
void port_TechArea_ApplyToTargets(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(!g_u32(ctx,obj+TEFF_TARGETABLE)){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,obj);return;}
    u32 targets=targets3b(ctx,obj);if(!targets){no_targets3b(ctx,obj);return;}
    for(s32 i=0;i<(s32)g_u32(ctx,targets+TARGETS_COUNT);i++)hit_target3b(ctx,obj,targets+4*(u32)i);
}
/** Test the projectile's old/new positions against terrain and retire it on impact. */
/* 801458B4 PSO3_TEffect_CheckTerrainHit: 39 original instructions. */
void port_TEffect_CheckTerrainHit(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    /* Copy previous and current position into two stack vectors (sp+8, sp+0x14). */
    for(unsigned i=0;i<3;i++){set_fpr_single(ctx,0,g_f32(ctx,obj+TEFF_PREV_POS+i*4));store_fpr_f32(ctx,sp+8+i*4,0);}
    for(unsigned i=0;i<3;i++){set_fpr_single(ctx,0,g_f32(ctx,obj+TEFF_POS+i*4));store_fpr_f32(ctx,sp+0x14+i*4,0);}
    /* Ray test between the two positions; on a hit snap to the hit point and retire. */
    u32 hit=guest_call(ctx,PSO3_csnVector,sp+8,sp+0x14,TEFF_CHECK_MASK);
    if(hit){guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+TEFF_POS,g_u32(ctx,hit+4));no_targets3b(ctx,obj);}
    port_frame_leave(ctx,0x30);
}
/** Advance the projectile by velocity * speed, preserving fused single arithmetic. */
/* 80145B14 PSO3_TEffect_StepProjectile: 30 original instructions. */
void port_TEffect_StepProjectile(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+TEFF_PREV_POS,obj+TEFF_POS);
    for(unsigned off=0;off<12;off+=4){
        set_fpr_single(ctx,2,g_f32(ctx,obj+TEFF_VELOCITY+off));set_fpr_single(ctx,1,g_f32(ctx,obj+TEFF_SPEED));
        set_fpr_single(ctx,0,g_f32(ctx,obj+TEFF_POS+off));lf_fma(ctx,0,2,1,0,1,0,0);store_fpr_f32(ctx,obj+TEFF_POS+off,0);
    }
    guest_call(ctx,PSO3_TEffect_CheckTerrainHit,obj);
}
/** Send a two-float scroll position to an attached widget. */
/* 8016B570 PSO3_Object_SendScrollToWidget: 31 original instructions. */
void port_Object_SendScrollToWidget(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),widget=g_u32(ctx,obj+SCROLLOBJ_WIDGET);
    if(widget){
        set_fpr_single(ctx,2,g_f32(ctx,obj+SCROLLOBJ_SCROLL_Y));set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-0x5C98 /* f32 4.0 */));
        set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x5C94 /* f32 9.0 */));set_fpr_single(ctx,2,ctx->fpr[2]-ctx->fpr[1]);
        ctx->fpr[1]=read_f64(ctx,G_WINDOW_ENTRY_Y_MAGIC);g_w32(ctx,sp+0x10,INT_TO_F64_HI);
        set_fpr_single(ctx,0,ctx->fpr[2]-ctx->fpr[0]);store_fpr_f32(ctx,sp+8,0);
        u32 value=(u32)(g_s16(ctx,obj+SCROLLOBJ_ROW)*20-2);g_w32(ctx,sp+0x14,value^SIGN_BIAS);
        ctx->fpr[0]=read_f64(ctx,sp+0x10);set_fpr_single(ctx,0,ctx->fpr[0]-ctx->fpr[1]);store_fpr_f32(ctx,sp+0xC,0);
        guest_call(ctx,PSO3_CopyPairOrDefault,widget,sp+8);
    }
    port_frame_leave(ctx,0x20);
}
/** Construct a scrolling window with the shared widget definition. */
/* 80183078 PSO3_WinScroll_Ctor: 18 original instructions. */
void port_WinScroll_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5];
    guest_call(ctx,PSO3_Widget_SetByte18AndRefreshAspect,obj,SCROLLWIN_WIDGET_DEF,a,1,b);ctx->gpr[3]=obj;
}
/* 80185360 PSO3_Object_GetField28: 16 original instructions. */
void port_Object_GetField28(CPUState* ctx){
    u32 obj=ctx->gpr[3];ctx->gpr[3]=guest_call(ctx,PSO3_Object_Check2cIs2,obj)?g_u32(ctx,obj+0x28):0;
}
/** Refresh the costume when visual-state bits permit it. */
/* 80185890 PSO3_CharVisual_ApplyEffectiveCostume_Thunk: 17 original instructions. */
void port_CharVisual_ApplyEffectiveCostume_Thunk(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(guest_call(ctx,PSO3_Object_Check3cBits,obj)){
        guest_call(ctx,PSO3_CharVisual_ApplyEffectiveCostume,obj);g_w32(ctx,obj+VISUAL_STATE,2);}
}
/** Resolve the visual costume index with the alternate scene appearance rule. */
/* 80186CDC PSO3_CharVisual_GetEffectiveCostume: 38 original instructions. */
void port_CharVisual_GetEffectiveCostume(CPUState* ctx){
    u32 obj=ctx->gpr[3];s32 result;
    if(!(g_u8(ctx,obj+VISUAL_FLAGS)&0xA)||(s8)g_u8(ctx,obj+VISUAL_COUNT)<=0||
       (s8)g_u8(ctx,obj+VISUAL_SCENE)<0||(s8)g_u8(ctx,obj+VISUAL_SCENE)>=7)
        result=(s8)g_u8(ctx,obj+VISUAL_COSTUME);
    else if(guest_call(ctx,PSO3_GetGlobal54A8ForScene,g_u8(ctx,obj+VISUAL_SCENE)))result=0x12-(s8)g_u8(ctx,obj+VISUAL_SCENE);
    else result=(s8)g_u8(ctx,obj+VISUAL_COSTUME);
    ctx->gpr[3]=(u32)result;
}
/* 801954F8 PSO3_TMotionGetterTable_SetField4: 8 original instructions. */
void port_TMotionGetterTable_SetField4(CPUState* ctx){guest_call(ctx,PSO3_Object_Set4B);}
/** Destroy a projectile path object and optionally release its allocation. */
/* 8019BAF4 PSO3_TPathProjectileB_Dtor: 22 original instructions. */
void port_TPathProjectileB_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+OBJ_VTABLE,TPATHPROJECTILEB_VTABLE);
        guest_call(ctx,PSO3_TObjPathObj_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);}
    ctx->gpr[3]=obj;
}
/** Draw the scrolling-window fade sprite with its current packed alpha. */
/* 801B2FF4 PSO3_TAdScrollWinGC_DrawFadeSprite: 24 original instructions. */
void port_TAdScrollWinGC_DrawFadeSprite(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,SD3B(-0x4BE0)));
    guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,0,(g_u32(ctx,obj+ADSCROLL_ALPHA)<<24)|0xFFFFFF);
    set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-0x4FE0 /* f32 0.1: sprite scale */));guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,obj+ADSCROLL_SPRITE);guest_call(ctx,PSO3_Nj_End2D_8038D650);
}
/** Render the fade pass with the original blend-mode setup and restoration. */
/* 801B3054 PSO3_TAdScrollWinGC_Render: 27 original instructions. */
void port_TAdScrollWinGC_Render(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(guest_call(ctx,PSO3_TAdDrawLineCtrl_GetInstance,obj)==1)return;
    guest_call(ctx,PSO3_Nj_ColorBlendingMode_8038B390,0,8);guest_call(ctx,PSO3_Nj_ColorBlendingMode_8038B390,1,10);guest_call(ctx,PSO3_TAdScrollWinGC_DrawFadeSprite,obj);
    guest_call(ctx,PSO3_Nj_ColorBlendingMode_8038B390,0,8);guest_call(ctx,PSO3_Nj_ColorBlendingMode_8038B390,1,6);
}
/** Update fade lifetime/alpha and apply the current signed scroll input. */
/* 801B31B4 PSO3_TAdScrollWinGC_Update: 85 original instructions. */
void port_TAdScrollWinGC_Update(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    /* In mode 1 the fade ages by one per call and ends past the lifetime limit. */
    if(g_u32(ctx,obj+ADSCROLL_MODE)==1){
        u32 age=g_u32(ctx,obj+ADSCROLL_AGE)+1;g_w32(ctx,sp+8,INT_TO_F64_HI);
        ctx->fpr[2]=read_f64(ctx,INT_TO_F64_BIAS_CONST);g_w32(ctx,sp+0xC,age^SIGN_BIAS);
        set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x4FDC /* f32 4.5: lifetime limit */));ctx->fpr[1]=read_f64(ctx,sp+8);
        g_w32(ctx,obj+ADSCROLL_AGE,age);set_fpr_single(ctx,1,ctx->fpr[1]-ctx->fpr[2]);
        if(ctx->fpr[1]>ctx->fpr[0]){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,obj);port_frame_leave(ctx,0x20);return;}
    }
    /* Fade in by 12 alpha per call (max 255) and rewrite the sprite rectangle. */
    u32 alpha=g_u32(ctx,obj+ADSCROLL_ALPHA)+12;g_w32(ctx,obj+ADSCROLL_ALPHA,alpha>255?255:alpha);
    set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-0x4FD8 /* f32 531.0 */));set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x4FD4 /* f32 353.0 */));
    store_fpr_f32(ctx,obj+ADSCROLL_SPRITE,1);set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-0x4FD0 /* f32 603.0 */));store_fpr_f32(ctx,obj+ADSCROLL_SPRITE+4,0);
    set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x4FCC /* f32 373.0 */));store_fpr_f32(ctx,obj+ADSCROLL_SPRITE+8,1);store_fpr_f32(ctx,obj+ADSCROLL_SPRITE+12,0);
    /* Signed scroll input moves the child window (dead zone of 25). */
    s32 scroll=g_s16(ctx,G_BATTLE_SEAT_TABLE+SEAT_SCROLL_INPUT);
    if(scroll<0){scroll+=25;u32 child=g_u32(ctx,obj+ADSCROLL_CHILD);if(child){
        g_w32(ctx,sp+0xC,(u32)scroll^SIGN_BIAS);g_w32(ctx,sp+8,INT_TO_F64_HI);
        ctx->fpr[1]=read_f64(ctx,INT_TO_F64_BIAS_CONST);set_fpr_single(ctx,2,g_f32(ctx,GUEST_R2-0x4FC8 /* f32 0.3: scroll speed per step */));
        ctx->fpr[0]=read_f64(ctx,sp+8);set_fpr_single(ctx,0,ctx->fpr[0]-ctx->fpr[1]);
        set_fpr_single(ctx,1,ctx->fpr[2]*ctx->fpr[0]);guest_call(ctx,PSO3_Object_AddFloat98,child);}}
    if(scroll>0){u32 child=g_u32(ctx,obj+ADSCROLL_CHILD);if(child){
        g_w32(ctx,sp+0xC,(u32)(scroll-25)^SIGN_BIAS);g_w32(ctx,sp+8,INT_TO_F64_HI);
        ctx->fpr[1]=read_f64(ctx,INT_TO_F64_BIAS_CONST);set_fpr_single(ctx,2,g_f32(ctx,GUEST_R2-0x4FC8 /* f32 0.3: scroll speed per step */));
        ctx->fpr[0]=read_f64(ctx,sp+8);set_fpr_single(ctx,0,ctx->fpr[0]-ctx->fpr[1]);
        set_fpr_single(ctx,1,ctx->fpr[2]*ctx->fpr[0]);guest_call(ctx,PSO3_Object_AddFloat98Alt,child);}}
    port_frame_leave(ctx,0x20);
}
/** Build the two-stage texture rotation/scale transform on the guest stack. */
/* 801D9828 PSO3_Tex_SetRotScaleMatrix: 78 original instructions. */
void port_Tex_SetRotScaleMatrix(CPUState* ctx){
    u32 origin=ctx->gpr[3],scale=ctx->gpr[4],angle=ctx->gpr[5],angle2=ctx->gpr[6];
    f64 saved=ctx->fpr[31],paired=ctx->ps1[31];u32 sp=port_frame_enter(ctx,0x70);
    /* First transform (origin/scale/angle) into sp+8..sp+0x20. */
    guest_call(ctx,PSO3_Nj_Sin_80384780,angle);set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x4940 /* f32 128.0 */));
    set_fpr_single(ctx,31,ctx->fpr[0]*ctx->fpr[1]);guest_call(ctx,PSO3_Nj_Cos_8038479C,angle);
    set_fpr_single(ctx,2,g_f32(ctx,GUEST_R2-0x4940 /* f32 128.0 */));ctx->fpr[0]=-ctx->fpr[31];
    set_fpr_single(ctx,6,g_f32(ctx,scale+4));set_fpr_single(ctx,3,ctx->fpr[2]*ctx->fpr[1]);
    set_fpr_single(ctx,2,g_f32(ctx,scale));set_fpr_single(ctx,7,g_f32(ctx,GUEST_R2-0x493C /* f32 0.5 */));
    set_fpr_single(ctx,1,g_f32(ctx,origin));set_fpr_single(ctx,5,ctx->fpr[31]*ctx->fpr[6]);
    set_fpr_single(ctx,4,ctx->fpr[3]*ctx->fpr[2]);set_fpr_single(ctx,2,ctx->fpr[31]*ctx->fpr[2]);
    set_fpr_single(ctx,3,ctx->fpr[3]*ctx->fpr[6]);lf_fma(ctx,1,7,4,1,1,1,1);
    set_fpr_single(ctx,0,ctx->fpr[0]*ctx->fpr[6]);lf_fma(ctx,1,7,5,1,1,0,0);store_fpr_f32(ctx,sp+8,1);
    set_fpr_single(ctx,1,g_f32(ctx,origin+4));lf_fma(ctx,1,7,2,1,1,1,1);
    store_fpr_f32(ctx,sp+0x14,4);store_fpr_f32(ctx,sp+0x18,2);lf_fma(ctx,1,7,3,1,1,1,1);
    store_fpr_f32(ctx,sp+0x1C,0);store_fpr_f32(ctx,sp+0xC,1);store_fpr_f32(ctx,sp+0x20,3);store_fpr_f32(ctx,sp+0x10,7);
    /* Second transform (angle2) into sp+0x30..; then hand sp+8 to the matrix routine. */
    guest_call(ctx,PSO3_Nj_Sin_80384780,angle2);set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-0x4940 /* f32 128.0 */));
    set_fpr_single(ctx,31,ctx->fpr[0]*ctx->fpr[1]);guest_call(ctx,PSO3_Nj_Cos_8038479C,angle2);
    set_fpr_single(ctx,3,g_f32(ctx,GUEST_R2-0x4940 /* f32 128.0 */));ctx->fpr[0]=-ctx->fpr[31];
    set_fpr_single(ctx,2,g_f32(ctx,GUEST_R2-0x4934 /* f32 1/256 */));set_fpr_single(ctx,6,ctx->fpr[3]*ctx->fpr[1]);
    set_fpr_single(ctx,4,g_f32(ctx,GUEST_R2-0x493C /* f32 0.5 */));set_fpr_single(ctx,1,ctx->fpr[31]*ctx->fpr[2]);
    set_fpr_single(ctx,0,ctx->fpr[0]*ctx->fpr[2]);set_fpr_single(ctx,3,g_f32(ctx,GUEST_R2-0x4938 /* f32 100.0 */));
    set_fpr_single(ctx,5,ctx->fpr[4]*ctx->fpr[31]);set_fpr_single(ctx,4,ctx->fpr[4]*ctx->fpr[6]);store_fpr_f32(ctx,sp+0x34,1);
    set_fpr_single(ctx,6,ctx->fpr[6]*ctx->fpr[2]);set_fpr_single(ctx,1,ctx->fpr[3]-ctx->fpr[5]);store_fpr_f32(ctx,sp+0x38,0);
    set_fpr_single(ctx,3,ctx->fpr[3]-ctx->fpr[4]);store_fpr_f32(ctx,sp+0x30,6);set_fpr_single(ctx,0,ctx->fpr[1]-ctx->fpr[4]);
    set_fpr_single(ctx,1,ctx->fpr[5]+ctx->fpr[3]);store_fpr_f32(ctx,sp+0x3C,6);
    set_fpr_single(ctx,0,ctx->fpr[0]*ctx->fpr[2]);set_fpr_single(ctx,1,ctx->fpr[1]*ctx->fpr[2]);
    store_fpr_f32(ctx,sp+0x2C,0);store_fpr_f32(ctx,sp+0x28,1);guest_call(ctx,0x8038D7B0,sp+8);
    restore3b(ctx,31,saved,paired);port_frame_leave(ctx,0x70);
}
