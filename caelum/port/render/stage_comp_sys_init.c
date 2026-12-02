/* Batch102, first slice of pso_ep3_ports_batch102_plan.md: Molae lighting/shadow
 * helpers and shared scenery/model lifecycle. Every function retains its PAL ABI. */
#include "port.h"

/* Offsets used by the functions below. */
enum {
    OBJ_VTABLE = 0x0C,           /* u32 self+0x0c: the object's current vtable pointer */
    /* DrawBlinkingLights stack slots: two int->double conversion scratch pairs */
    STK_PHASE_HI = 0x08,         /* u32 0x43300000: exponent word of the phase double */
    STK_PHASE_LO = 0x0C,         /* s32 phase ^ 0x80000000: mantissa word of the phase double */
    STK_RAMP_HI = 0x10,          /* u32 0x43300000: exponent word of the ramp double */
    STK_RAMP_LO = 0x14,          /* s32 ramp ^ 0x80000000: mantissa word of the ramp double */
    /* DrawShadowedProp stack slots */
    STK_SHADOW_PROJ = 0x08,      /* buffer filled by the 0x8038701C projection call; its f32 at +8 is read as STK_SHADOW_DEPTH */
    STK_SHADOW_DEPTH = 0x10,     /* f32: depth the projection call reports */
    STK_POS_X = 0x14,            /* f32 x of the prop position (parent + node offset); a Vec3 */
    STK_POS_Y = 0x18,            /* f32 y */
    STK_POS_Z = 0x1C,            /* f32 z */
    STK_STATE_SAVE = 0x20,       /* NjStateSave object, built and destroyed in the function */
    /* Molae prop node (the object at small-data -0x43a0) */
    PROPNODE_MODEL = 0x04,       /* u32 pointer to the model drawn for the prop */
    PROPNODE_OFFSET = 0x08,      /* Vec3 position offset from the parent (x at +8, y at +0x0c, z at +0x10) */
    PROPNODE_OFFSET_Y = 0x0C,
    PROPNODE_OFFSET_Z = 0x10,
    PROPNODE_ROTATION = 0x14,    /* Vec3 (angles) rotation of the prop */
    PROPMODEL_RADIUS = 0x20      /* f32 in the model: the radius the depth is compared with */
};
/* Small-data slots (offsets from r13). */
#define SD_AMBIENT_BASE_MODEL  (-0x4390)  /* Molae base scenery object */
#define SD_AMBIENT_LIGHT_MODEL (-0x4394)  /* Molae blinking-light object */
#define SD_SHADOW_PROP_NODE    (-0x43a0)  /* Molae shadowed-prop node */
#define SD_SCENE_CLOCK         (-0x6ce0)  /* scene tick counter used for the light ramp */
#define SD_SHADOW_FADE_ALPHA   (-0x6ce4)  /* f32 fade alpha stored into the constant material */
#define SD_BIWA_MODEL          (-0x4dc0)  /* shared insect (BiwaMushi) binary model slot */
#define SD_BIRD_TEX            (-0x4da4)  /* shared bird texture slot */
#define SD_BIRD_MODEL          (-0x4da8)  /* shared bird binary model slot */
#define SD_CONTAINER_TEX       (-0x565c)  /* shared container texture slot */
#define SD_CONTAINER_MODEL     (-0x5660)  /* shared container binary model slot */
/* Float constants in the constant pool (offsets from r2). */
#define POOL_F32_0     (-0x40c0)  /* f32 0.0 */
#define POOL_F32_1     (-0x40b4)  /* f32 1.0 */
#define POOL_F32_HALF  (-0x40a8)  /* f32 0.5 */
#define POOL_F32_10    (-0x40ac)  /* f32 10.0 */
#define POOL_F32_1000  (-0x40b0)  /* f32 1000.0 */
/* Other data. */
#define CVT_MAGIC_DOUBLE G_CLOCK_BIAS_DOUBLE  /* f64 4503601774854144.0 (2^52 + 2^31): int-to-double conversion bias */
#define AMBIENT_LIGHT_MATERIAL G_AMBIENT_LIGHT_MATERIAL /* material of the blinking lights */
#define SHADOW_CONST_MATERIAL  G_SHADOW_CONST_MATERIAL /* constant material of the shadowed prop */
#define RENDER_FLAG_0x20 0x20u            /* NJ render-mode bit cleared while drawing the prop */
#define SCENEFILE_CACHE G_SCENEFILE_CACHE       /* 8 entries of 8 bytes: [+4] = buffer pointer */
#define MAPSET_MODTEX_LIST G_MAPSET_MODTEX_LIST    /* map-set modifier texture list */
#define MAPSET_MODTEX_ALLOC G_MAPSET_MODTEX_ALLOC   /* its allocation */
#define CARD_WINDOW_TEX G_CARD_WINDOW_TEX       /* shared card-window texture list */
static void set_fpr(CPUState* ctx,unsigned r,double v){ctx->fpr[r]=ctx->ps1[r]=v;}
static void write_f32(CPUState* ctx,u32 a,double v){union {float f;u32 u;} x={(float)v};g_w32(ctx,a,x.u);}
static double read_f64(CPUState* ctx,u32 a){union {u64 u;double d;} x={((u64)g_u32(ctx,a)<<32)|g_u32(ctx,a+4)};return x.d;}

/* PSO3_StageComp_AmbientSE_DrawBaseModel (802347C4, 13 instructions).
 * Draw Molae's base scenery object with back-face culling, restoring culling off.
 * No arguments; result registers are left by the last render-state call. Writes GX. */
void port_StageComp_AmbientSE_DrawBaseModel(CPUState* ctx){
    port_frame_enter(ctx,0x10);
    /* Cull back faces, draw the base object inside its own matrix, then turn culling off. */
    guest_call(ctx,PSO3_Render_CullBackOn_8009EC04);guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx,PSO3_Nj_DrawObject_80389B50,g_u32(ctx,SMALL_DATA(SD_AMBIENT_BASE_MODEL)));
    guest_call(ctx,PSO3_Nj_PopMatrix_80388200);guest_call(ctx,PSO3_Render_CullOff_8009EBBC);
    port_frame_leave(ctx,0x10);
}

/* PSO3_StageComp_AmbientSE_DrawBlinkingLights (802347F8, 84 instructions).
 * Initialize the four timing constants once, compute the triangular light ramp
 * from the scene clock, and draw the light object with its animated material.
 * No arguments; the final blend-reset call supplies the result registers. Writes GX. */
void port_StageComp_AmbientSE_DrawBlinkingLights(CPUState* ctx){
    const u32 sp=port_frame_enter(ctx,0x20);
    /* One-time init: four (flag byte, word) slots in small data, set to 0/14/6/12 on first call. */
    static const s32 flags[]={-0x4384,-0x437c,-0x4374,-0x436c};
    static const s32 words[]={-0x4388,-0x4380,-0x4378,-0x4370};
    static const u32 initial[]={0,14,6,12};
    for(unsigned i=0;i<4;i++)if(g_s8(ctx,SMALL_DATA(flags[i]))==0){
        ctx->gpr[3]=initial[i];g_w32(ctx,SMALL_DATA(words[i]),initial[i]);g_w8(ctx,SMALL_DATA(flags[i]),1);
    }
    /* Triangular ramp: phase = clock/4 mod 32 + w0 - w1, folded back (32 - phase) past w3 + w2. */
    u32 phase=((g_u32(ctx,SMALL_DATA(SD_SCENE_CLOCK))>>2)&31)+g_u32(ctx,SMALL_DATA(-0x4388))-g_u32(ctx,SMALL_DATA(-0x4380));
    const u32 ramp=g_u32(ctx,SMALL_DATA(-0x4378));
    if((s32)phase>(s32)(g_u32(ctx,SMALL_DATA(-0x4370))+ramp))phase=32u-phase;
    const u32 material=AMBIENT_LIGHT_MATERIAL; /* lis 0x8048; addi -0x539C */
    /* Alpha: 0.0 when phase >= ramp, else phase/ramp - 1.0 (signed ints turned to doubles with the 2^52 bias trick). */
    if((s32)phase>=(s32)ramp)set_fpr(ctx,0,g_f32(ctx,GUEST_R2+POOL_F32_0));
    else{
        /* Preserve the original signed-int conversion scratch words. */
        g_w32(ctx,sp+STK_PHASE_LO,phase^0x80000000u);g_w32(ctx,sp+STK_PHASE_HI,0x43300000);
        g_w32(ctx,sp+STK_RAMP_LO,ramp^0x80000000u);
        ctx->fpr[3]=read_f64(ctx,CVT_MAGIC_DOUBLE);ctx->fpr[1]=read_f64(ctx,sp+STK_PHASE_HI);
        set_fpr(ctx,2,(float)(ctx->fpr[1]-ctx->fpr[3]));set_fpr(ctx,0,g_f32(ctx,GUEST_R2+POOL_F32_1));
        g_w32(ctx,sp+STK_RAMP_HI,0x43300000);ctx->fpr[1]=read_f64(ctx,sp+STK_RAMP_HI);
        set_fpr(ctx,1,(float)(ctx->fpr[1]-ctx->fpr[3]));
        set_fpr(ctx,1,(float)(ctx->fpr[2]/ctx->fpr[1]));set_fpr(ctx,0,(float)(ctx->fpr[1]-ctx->fpr[0]));
    }
    /* Write the alpha into the material (+4, +8, +12), then draw the light object with default blending. */
    write_f32(ctx,material+4,ctx->fpr[0]);write_f32(ctx,material+8,g_f32(ctx,material+4));write_f32(ctx,material+12,g_f32(ctx,material+4));
    guest_call(ctx,PSO3_Nj_SetAlphaBlendDefault_8009F5B8);guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx,PSO3_Nj_DrawObject_80389B50,g_u32(ctx,SMALL_DATA(SD_AMBIENT_LIGHT_MODEL)));
    guest_call(ctx,PSO3_Nj_PopMatrix_80388200);guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);port_frame_leave(ctx,0x20);
}

/* PSO3_StageComp_AmbientSE_DrawShadowedProp (80234BB0, 89 instructions).
 * r4 is the parent position. Draw the Molae prop only within its depth/radius
 * interval, using a spot-shadow projection and animated fade; restore Ninja
 * state and culling afterwards. Result registers come from state destruction.
 * Writes GX; the guest stack owns the position and temporary Ninja state. */
void port_StageComp_AmbientSE_DrawShadowedProp(CPUState* ctx){
    const u32 parent=ctx->gpr[4],sp=port_frame_enter(ctx,0x50);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+STK_POS_X,parent);
    u32 node=g_u32(ctx,SMALL_DATA(SD_SHADOW_PROP_NODE));
    set_fpr(ctx,1,g_f32(ctx,sp+STK_POS_X));set_fpr(ctx,0,g_f32(ctx,node+PROPNODE_OFFSET));set_fpr(ctx,2,g_f32(ctx,sp+STK_POS_Y));
    set_fpr(ctx,0,(float)(ctx->fpr[1]+ctx->fpr[0]));set_fpr(ctx,1,g_f32(ctx,sp+STK_POS_Z));write_f32(ctx,sp+STK_POS_X,ctx->fpr[0]);
    set_fpr(ctx,0,(float)(ctx->fpr[2]+g_f32(ctx,node+PROPNODE_OFFSET_Y)));write_f32(ctx,sp+STK_POS_Y,ctx->fpr[0]);
    set_fpr(ctx,0,(float)(ctx->fpr[1]+g_f32(ctx,node+PROPNODE_OFFSET_Z)));write_f32(ctx,sp+STK_POS_Z,ctx->fpr[0]);
    guest_call(ctx,PSO3_NjStateSave_Ctor_8022199C,sp+STK_STATE_SAVE);
    const u32 flags=g_u32(ctx,G_NJ_RENDER_MODE),plain=flags&~RENDER_FLAG_0x20;
    g_w32(ctx,G_GAME_SAVED_RENDER_MODE,flags);g_w32(ctx,G_NJ_RENDER_MODE,plain);
    set_fpr(ctx,0,g_f32(ctx,SMALL_DATA(SD_SHADOW_FADE_ALPHA)));write_f32(ctx,SHADOW_CONST_MATERIAL,ctx->fpr[0]);
    g_w32(ctx,G_NJ_RENDER_MODE,plain|0x811);
    guest_call(ctx,0x8038AFC8,1,4,5,0);guest_call(ctx,PSO3_Nj_SetConstantMaterial_8038D528,SHADOW_CONST_MATERIAL);
    guest_call(ctx,PSO3_Render_CullBackOn_8009EC04);guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);guest_call(ctx,PSO3_Nj_Translate_80388288,parent);
    set_fpr(ctx,1,g_f32(ctx,GUEST_R2+POOL_F32_0));set_fpr(ctx,2,g_f32(ctx,GUEST_R2+POOL_F32_HALF));ctx->fpr[3]=ctx->fpr[1];
    guest_call(ctx,PSO3_Nj_TranslateM_80387CA8,0);
    node=g_u32(ctx,SMALL_DATA(SD_SHADOW_PROP_NODE));guest_call(ctx,PSO3_Nj_Translate_80388288,node+PROPNODE_OFFSET);
    node=g_u32(ctx,SMALL_DATA(SD_SHADOW_PROP_NODE));guest_call(ctx,PSO3_Nj_RotateXYZ_80388080,node+PROPNODE_ROTATION,0);
    guest_call(ctx,0x8038701C,0,sp+STK_SHADOW_PROJ);
    node=g_u32(ctx,SMALL_DATA(SD_SHADOW_PROP_NODE));u32 model=g_u32(ctx,node+PROPNODE_MODEL);
    set_fpr(ctx,2,g_f32(ctx,sp+STK_SHADOW_DEPTH));set_fpr(ctx,3,g_f32(ctx,model+PROPMODEL_RADIUS));
    if(!(ctx->fpr[2]>=ctx->fpr[3])){
        set_fpr(ctx,1,g_f32(ctx,GUEST_R2+POOL_F32_10));set_fpr(ctx,0,g_f32(ctx,GUEST_R2+POOL_F32_1000));
        double bound;
        if(ppc_fma(ctx,ctx->fpr[1],ctx->fpr[3],ctx->fpr[0],true,false,true,&bound))set_fpr(ctx,0,bound);
        if(!(ctx->fpr[0]>=ctx->fpr[2])){
            guest_call(ctx,PSO3_Shadow_SetupSpotProjection,sp+STK_POS_X,node+PROPNODE_ROTATION);
            node=g_u32(ctx,SMALL_DATA(SD_SHADOW_PROP_NODE));guest_call(ctx,PSO3_Nj_DrawModel_80389BF0,g_u32(ctx,node+PROPNODE_MODEL));guest_call(ctx,PSO3_Shadow_Disable);
        }
    }
    guest_call(ctx,PSO3_Nj_PopMatrix_80388200);guest_call(ctx,PSO3_Render_CullOff_8009EBBC);
    g_w32(ctx,G_NJ_RENDER_MODE,g_u32(ctx,G_GAME_SAVED_RENDER_MODE));
    guest_call(ctx,PSO3_NjStateSave_Dtor_80221934,sp+STK_STATE_SAVE,0xffffffffu);port_frame_leave(ctx,0x50);
}

/* Common deleting-destructor tail. vt is the class's exact original vtable;
 * base is its immediate base destructor, called with deletion disabled. */
static void dtor102(CPUState* ctx,u32 vt,u32 base){
    const u32 self=ctx->gpr[3],deleting=ctx->gpr[4];port_frame_enter(ctx,0x10);
    if(self){g_w32(ctx,self+OBJ_VTABLE,vt);guest_call(ctx,base,self,0);
        if((s16)deleting>0)guest_call(ctx,PSO3_SysFree_8002C634,self);}
    ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}
/* PSO3_StageComp_SkyScene_Dtor (801F40EC, 22 instructions): r3 sky scene,
 * signed low-half r4 deletion flag; dispose its scene, optionally free, return self. */
void port_StageComp_SkyScene_Dtor(CPUState* ctx){dtor102(ctx,G_SKYSCENE_VTABLE,PSO3_StageComp_Scene_Dtor);}
/* PSO3_StageComp_AnimModel_Dtor (801DCE0C, 22 instructions): r3 model,
 * r4 deletion flag; destroy animation base, optionally free, return self. */
void port_StageComp_AnimModel_Dtor(CPUState* ctx){dtor102(ctx,G_STAGECOMP_ANIMMODEL_VTABLE,PSO3_StageComp_AnimBase_Dtor);}
/* PSO3_StageComp_Voice_Dtor (801DE938, 22 instructions): r3 sound component,
 * r4 deletion flag; destroy its root, optionally free, return self. */
void port_StageComp_Voice_Dtor(CPUState* ctx){dtor102(ctx,G_VTABLE_STAGE_COMP_VOICE,PSO3_StageComp_Root_Dtor);}
/* PSO3_StageComp_Root_Dtor (801DEC1C, 23 instructions): unlink r3's component
 * value from the root array, free for positive signed-low-half r4, return self. */
void port_StageComp_Root_Dtor(CPUState* ctx){
    const u32 self=ctx->gpr[3],deleting=ctx->gpr[4];port_frame_enter(ctx,0x10);
    if(self){g_w32(ctx,self+OBJ_VTABLE,G_VTABLE_STAGE_COMP_ROOT);guest_call(ctx,PSO3_Array20_RemoveValue,g_u32(ctx,self),self);
        if((s16)deleting>0)guest_call(ctx,PSO3_SysFree_8002C634,self);}
    ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}
/* PSO3_SysInit_MapSetModTex_Term (802270CC, 12 instructions): release the
 * map-set modifier texture list and its allocation pair. No arguments. Writes GX. */
void port_SysInit_MapSetModTex_Term(CPUState* ctx){port_frame_enter(ctx,0x10);guest_call(ctx,PSO3_Nj_ReleaseTexture_Thunk4,MAPSET_MODTEX_LIST,MAPSET_MODTEX_ALLOC);port_frame_leave(ctx,0x10);}
/* PSO3_SysInit_SceneFiles_Term (80022F4C, 25 instructions): free each of eight
 * scene-file cache buffers, nulling occupied slots in order. No arguments. */
void port_SysInit_SceneFiles_Term(CPUState* ctx){
    port_frame_enter(ctx,0x20);
    for(u32 i=0;i<8;i++){u32 at=SCENEFILE_CACHE+8*i+4;ctx->gpr[3]=g_u32(ctx,at);
        if(ctx->gpr[3]){guest_call(ctx,PSO3_SysHeap_Free_8038CFEC,ctx->gpr[3]);g_w32(ctx,at,0);}}
    port_frame_leave(ctx,0x20);
}
/* PSO3_TFollowCamera_ShouldReattachCamera (80024F6C, 9 instructions): r3 camera;
 * return its object's 0x4000 flag test through the original accessor. */
void port_TFollowCamera_ShouldReattachCamera(CPUState* ctx){const u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);guest_call(ctx,PSO3_TObj_TestFlags334,self,0x4000);port_frame_leave(ctx,0x10);}
/* PSO3_SysInit_BiwaMushiModel_Term (80198708, 14 instructions): release the
 * shared insect binary model with ownership flag1, clear its slot. No arguments. */
void port_SysInit_BiwaMushiModel_Term(CPUState* ctx){
    port_frame_enter(ctx,0x10);ctx->gpr[3]=g_u32(ctx,SMALL_DATA(SD_BIWA_MODEL));
    if(ctx->gpr[3]){guest_call(ctx,PSO3_TBinModel_Release,ctx->gpr[3],1);g_w32(ctx,SMALL_DATA(SD_BIWA_MODEL),0);}port_frame_leave(ctx,0x10);
}
/* Shared bird/container cleanup: release the texture list then allocation,
 * followed by the binary model with ownership flag1. Preserve empty-slot r3. */
static void model_term102(CPUState* ctx,s32 tex,s32 model){
    port_frame_enter(ctx,0x10);ctx->gpr[3]=g_u32(ctx,SMALL_DATA(tex));
    if(ctx->gpr[3]){guest_call(ctx,PSO3_Nj_ReleaseTexture_803887F4,ctx->gpr[3]);guest_call(ctx,PSO3_SysFreeIfNotNull_8002C674,g_u32(ctx,SMALL_DATA(tex)));g_w32(ctx,SMALL_DATA(tex),0);}
    ctx->gpr[3]=g_u32(ctx,SMALL_DATA(model));
    if(ctx->gpr[3]){guest_call(ctx,PSO3_TBinModel_Release,ctx->gpr[3],1);g_w32(ctx,SMALL_DATA(model),0);}port_frame_leave(ctx,0x10);
}
/* PSO3_SysInit_BirdModel_Term (8019BCB4, 22 instructions): release shared bird
 * textures and binary model, null both slots. No arguments. Writes GX. */
void port_SysInit_BirdModel_Term(CPUState* ctx){model_term102(ctx,SD_BIRD_TEX,SD_BIRD_MODEL);}
/* PSO3_SysInit_ContainerModel_Term (800BBB68, 22 instructions): release shared
 * container textures/model, null both slots. No arguments. Writes GX. */
void port_SysInit_ContainerModel_Term(CPUState* ctx){model_term102(ctx,SD_CONTAINER_TEX,SD_CONTAINER_MODEL);}
/* PSO3_Tex_ReleaseCardWindow (802282EC, 10 instructions): release the shared
 * card-window texture list. No arguments; result from Nj_ReleaseTexture. Writes GX. */
void port_Tex_ReleaseCardWindow(CPUState* ctx){port_frame_enter(ctx,0x10);guest_call(ctx,PSO3_Nj_ReleaseTexture_803887F4,CARD_WINDOW_TEX);port_frame_leave(ctx,0x10);}
