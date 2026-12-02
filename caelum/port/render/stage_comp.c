/* Batch103: character textures, effects, lobby fauna and animated Molae scenery.
 * Guest addresses and call order are from the PAL DOL; these are behavior-preserving ports. */
#include "port.h"
#include "layout.h"

enum { OBJ_POSITION=0x38, OBJ_YAW=0x60,
       /* prop node tree (as in stage_comp_sys_init.c / stage_comp_107.c) */
       PROPNODE_MODEL=4, PROPNODE_OFFSET=8, PROPNODE_OFFSET_Y=0xc, PROPNODE_OFFSET_Z=0x10,
       PROPNODE_ROTATION=0x14, PROPNODE_SCALE=0x20, PROPNODE_CHILD=0x2c, PROPNODE_SIBLING=0x30,
       PROPMODEL_RADIUS=0x20,
       /* TCCPlayerTexLoad (as in sys/tutorial_window.c and render/cardhud.c) */
       TEXLOAD_BIG_BUF=0x1c, TEXLOAD_STATE=0x20, TEXLOAD_ID=0x24, TEXLOAD_ADX_HANDLE=0x28,
       TEXLOAD_TEX=0x2c, PTL_QUEUED=0x3c, PTL_ARG=0x40 };
/* Object field offsets used below (names prefixed by the class they belong to). */
enum { CAMCTRL_EYE=0x178,                 /* game camera object: world position vec3 */
       FOOTSTAMP_VERTS=0x1c, FOOTSTAMP_POS=0x7c, FOOTSTAMP_TEXTURE_NUM=0xbe,
       PROJ_PATH_A=0x98, PROJ_PATH_B=0x9c, PROJ_PATH_C=0xa0, PROJ_SCALE=0xa8,
       PROJ_LOCAL_OFFSET=0xac, PROJ_LOCAL_YAW=0xb8, PROJ_LOCAL_ROLL=0xc0,
       TEXLOAD_VTABLE=0x18, TEXLOAD_LIST_BUF=0x34,
       LOADER_DEST=0x24, LOADER_TEXLIST=0x28, LOADER_MODELS=0x2c, LOADER_MOTION=0x3c,
       DISP_VTABLE=0x18, DISP_OWNER=0x1c,
       BFLY_FADE_STATE=0x90, BFLY_FADE=0x94, BFLY_WING_PHASE=0xb0, BFLY_MODEL_PIECE=0xc4,
       /* guest stack slots */
       STK_TMPBUF_KEY=8,                          /* TexLoad_DecompressAndUpload: 16-byte buffer key */
       LDR_STK_SIZE=8, LDR_STK_KIND=0x0c, LDR_STK_OFFSET=0x10, /* LoadModelChunks: chunk size / magic / read offset */
       STK_ORIGIN=8,                              /* spinner / node chain: vec3 filled by the call at 0x8038701C, tested against the model radius */
       STK_POS=0x14,                              /* parent position + node offset (vec3) */
       STK_SPIN_SCRATCH=0x20, STK_NJSTATE=0x20, STK_SPIN_SCRATCH_CHAIN=0x40, /* clock scratch / Ninja state save object */
       VEC3_Y=4, VEC3_Z=8 };
/* Constants. */
#define SD_FOOTSTAMP_PVM      (-0x4db0)  /* player footstamp PVM handle (texture list) */
#define SD_BIRD_TEX           (-0x4da4)  /* shared bird texture slot */
#define SD_TMPBUF_KEY         (-0x7dd0)  /* pointer to the shared temporary-buffer key */
#define SD_CYBERDISP_CLASS    (-0x6ad4)  /* shared class pointer stored at CyberDisp +0 */
#define SD_BFLY_MODEL         (-0x49c0)  /* the lobby butterfly BinModel */
#define SD_SCENE_CLOCK        (-0x6ce0)  /* scene tick counter */
#define SD_SHADOW_FADE_ALPHA  (-0x6ce4)  /* f32 fade alpha stored into the Ninja state word */
#define AMBSE_G_SPIN_INDEX    (-0x6ce8)  /* index of the animated (spinning) node in the chain */
#define AMBSE_G_LEAF_NODE     (-0x43a8)  /* first node of the entry-0 chain without a child */
#define AMBSE_G_ENTRY_2       (-0x439c)  /* BIN model entry 2 (spinner B) */
#define AMBSE_G_ENTRY_3       (-0x4398)  /* BIN model entry 3 (spinner A) */
#define F32_FOOT_RANGE_SQ     (GUEST_R2-0x5270)  /* f32 22500.0: squared draw range (150 units) */
#define F32_ONE_PROJ          (GUEST_R2-0x5234)  /* f32 1.0: dotted-curve argument */
#define F32_ANGLE_TO_UNITS    (GUEST_R2-0x40c8)  /* f32 182.0444: 65536/360 angle units per degree */
#define F32_SPIN_RATE         (GUEST_R2-0x40c4)  /* f32 0.703125: spinner degrees per clock tick (fused multiply-add) */
#define F32_DEPTH_MARGIN      (GUEST_R2-0x40ac)  /* f32 10.0: radius multiplier of the near bound */
#define F32_DEPTH_FAR_BASE    (GUEST_R2-0x40b0)  /* f32 1000.0: constant of the near bound */
#define F32_SHADOW_SCALE_XZ   (GUEST_R2-0x40b4)  /* f32 1.0: shadow-pass scale X/Z */
#define F32_SHADOW_SCALE_Y    (GUEST_R2-0x40a4)  /* f32 -1.0: shadow-pass scale Y (flattening flip) */
#define TMPBUF_KEY_SRC        G_TMPBUF_KEY_SRC        /* 16-byte temporary-buffer key template */
#define MAGIC_NJCM            0x4e4a434du        /* 'NJCM' chunk: model */
#define MAGIC_NJTL            0x4e4a544cu        /* 'NJTL' chunk: texture list */
#define MAGIC_NMDM            0x4e4d444du        /* 'NMDM' chunk: motion */
#define TEXNAME_PLACEHOLDER   G_TEXNAME_PLACEHOLDER        /* shared placeholder texture name */
#define NJ_STATE_SAVE_WORD    G_NJ_STATE_SAVE_WORD        /* Ninja state word set from r13-0x6ce4 during node draw */
#define INFO_DSP_TEXLIST      G_INFO_DSP_TEXLIST        /* information display shared texture list */
#define CLOCK_BIAS_DOUBLE     G_CLOCK_BIAS_DOUBLE        /* f64 2^52+2^31 conversion bias for the signed clock */
#define CLOCK_HIGH_WORD       0x43300000u        /* high word of the 2^52 conversion double */
static void set_fpr(CPUState* ctx,unsigned reg,double value){ctx->fpr[reg]=ctx->ps1[reg]=value;}
static void wf103(CPUState* ctx,u32 at,float value){union{float f;u32 u;}v={value};g_w32(ctx,at,v.u);}
static double read_f64(CPUState* ctx,u32 at){union{u64 u;double d;}v={((u64)g_u32(ctx,at)<<32)|g_u32(ctx,at+4)};return v.d;}

/* PSO3_TPlayerFootStamp_Render (80199E9C,32 instructions).
 * r3 footprint: draw its quad only near the player, temporarily changing alpha/Z
 * state and the texture. The final state call supplies the result. Writes GX. */
void port_TPlayerFootStamp_Render(CPUState* ctx){
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    /* Squared XZ distance to the camera; draw only when it is below the range (NaN draws). */
    guest_call(ctx,PSO3_Vec3_DistXZSq_8009F360,self+FOOTSTAMP_POS,g_u32(ctx,G_GAME_CAMERA_OBJ)+CAMCTRL_EYE);
    set_fpr(ctx,0,g_f32(ctx,F32_FOOT_RANGE_SQ));
    if(!(ctx->fpr[1]>=ctx->fpr[0])){
        /* Save the render mode, draw the quad with source-alpha blend and its texture, restore. */
        g_w32(ctx,G_GAME_SAVED_RENDER_MODE,g_u32(ctx,G_NJ_RENDER_MODE));
        guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);
        guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,SMALL_DATA(SD_FOOTSTAMP_PVM)));
        guest_call(ctx,PSO3_Nj_SetTextureNum_80388E3C,(u32)g_s16(ctx,self+FOOTSTAMP_TEXTURE_NUM));
        guest_call(ctx,PSO3_Gfx_ResetZState_8009EFB0);guest_call(ctx,0x80391C18,self+FOOTSTAMP_VERTS,4,1);
        guest_call(ctx,PSO3_Gx_ApplyAlphaZState_8009F09C);
        g_w32(ctx,G_NJ_RENDER_MODE,g_u32(ctx,G_GAME_SAVED_RENDER_MODE));
    }
    port_frame_leave(ctx,0x10);
}

/* PSO3_TPathProjectileC_Draw (8019C118,42 instructions).
 * r3 path projectile: optionally draw its dotted trajectory, then its animated
 * environment-mapped model at both object and local offsets. Writes GX. */
void port_TPathProjectileC_Draw(CPUState* ctx){
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    /* Optional dotted trajectory (only when the line-draw controller is idle). */
    if(guest_call(ctx,PSO3_Global5CF4_ActiveAndModeNot2or4)==1 && guest_call(ctx,PSO3_TAdDrawLineCtrl_GetInstance)==0){
        set_fpr(ctx,1,g_f32(ctx,F32_ONE_PROJ));
        guest_call(ctx,PSO3_Gfx_DrawDottedCurve,self,g_u32(ctx,self+PROJ_PATH_A),g_u32(ctx,self+PROJ_PATH_C));
    }
    /* Model pass: object position/yaw, then the local offset, yaw and roll. */
    guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,SMALL_DATA(SD_BIRD_TEX)));
    guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);guest_call(ctx,PSO3_Nj_Translate_80388288,self+OBJ_POSITION);
    guest_call(ctx,PSO3_Nj_RotateY_80387898,0,g_u32(ctx,self+OBJ_YAW));
    guest_call(ctx,PSO3_Nj_Translate_80388288,self+PROJ_LOCAL_OFFSET);
    guest_call(ctx,PSO3_Nj_RotateY_80387898,0,g_u32(ctx,self+PROJ_LOCAL_YAW));
    guest_call(ctx,PSO3_Nj_RotateZ_80387920,0,g_u32(ctx,self+PROJ_LOCAL_ROLL));
    set_fpr(ctx,1,g_f32(ctx,self+PROJ_SCALE));
    guest_call(ctx,PSO3_Nj_DrawMotionEnvMap_80393F14,g_u32(ctx,self+PROJ_PATH_A),g_u32(ctx,self+PROJ_PATH_B));
    guest_call(ctx,PSO3_Nj_PopMatrix_80388200);port_frame_leave(ctx,0x10);
}

/* PSO3_TCCPlayerTexLoad_DecompressAndUpload (802C8830,45 instructions).
 * r3 texture job: decompress into the shared temporary buffer, upload its GVR,
 * free compressed data after success, then release the buffer. Reset on no buffer.
 * Guest stack owns the 16-byte buffer key. Upload/free have host effects. */
void port_TCCPlayerTexLoad_DecompressAndUpload(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    /* Copy the 16-byte buffer key onto the guest stack. */
    for(u32 i=0;i<16;i+=4)g_w32(ctx,sp+STK_TMPBUF_KEY+i,g_u32(ctx,TMPBUF_KEY_SRC+i));
    u32 buffer=guest_call(ctx,PSO3_TmpBuf_Alloc,sp+STK_TMPBUF_KEY);
    if(buffer){
        guest_call(ctx,PSO3_PRS_Decompress,g_u32(ctx,self+TEXLOAD_BIG_BUF),buffer);
        if(guest_call(ctx,PSO3_Gvr_UploadToGX_8038C7E0,buffer,self+TEXLOAD_TEX)==1){
            g_w32(ctx,self+TEXLOAD_STATE,2);
            ctx->gpr[3]=g_u32(ctx,self+TEXLOAD_BIG_BUF);
            if(ctx->gpr[3]){guest_call(ctx,PSO3_OperatorDelete_800A546C,ctx->gpr[3]);g_w32(ctx,self+TEXLOAD_BIG_BUF,0);}
        }
        guest_call(ctx,PSO3_TmpBuf_ReleaseByKey,sp+STK_TMPBUF_KEY);
    }else guest_call(ctx,PSO3_TCCPlayerTexLoad_Reset,self);
    port_frame_leave(ctx,0x20);
}

/* PSO3_TCCPlayerTexLoad_Dtor (802C8B4C,41 instructions).
 * r3 texture loader,r4 signed low-half deletion flag. Reset the pending load,
 * free its compressed and texture-name buffers, clear the external owner's
 * pointer, destroy TObject, optionally free and return self. */
void port_TCCPlayerTexLoad_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],deleting=ctx->gpr[4];port_frame_enter(ctx,0x10);
    if(self){
        g_w32(ctx,self+TEXLOAD_VTABLE,VTABLE_TCCPlayerTexLoad);guest_call(ctx,PSO3_TCCPlayerTexLoad_Reset,self);
        ctx->gpr[3]=g_u32(ctx,self+TEXLOAD_BIG_BUF);
        if(ctx->gpr[3]){guest_call(ctx,PSO3_OperatorDelete_800A546C,ctx->gpr[3]);g_w32(ctx,self+TEXLOAD_BIG_BUF,0);}
        ctx->gpr[3]=g_u32(ctx,self+PTL_ARG);
        if(ctx->gpr[3])g_w32(ctx,ctx->gpr[3],0);
        ctx->gpr[3]=g_u32(ctx,self+TEXLOAD_LIST_BUF); /* owned texture-name allocation */
        if(ctx->gpr[3]){guest_call(ctx,PSO3_OperatorDelete_800A546C,ctx->gpr[3]);g_w32(ctx,self+TEXLOAD_LIST_BUF,0);}
        guest_call(ctx,PSO3_TObject_Dtor,self,0);
        if((s16)deleting>0)guest_call(ctx,PSO3_Heap_Free,self);
    }
    ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}

/* PSO3_TNjModelLoader_LoadModelChunks (8006A978,85 instructions).
 * r3 loader: when the shared buffer is available, decompress and relocate all
 * NJ chunks into its allocation, retaining four models, the first texture list
 * and its motion. Texture names use the game's shared placeholder. The source
 * chunk sizes control loop termination; malformed data can prevent progress.
 * Finally release the buffer and close the AFS file. Reads host assets. */
void port_TNjModelLoader_LoadModelChunks(CPUState* ctx){
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x40);
    /* Only load when the shared buffer is available. */
    if(guest_call(ctx,PSO3_GetGlobal5DDC_8001B7E0)==1){
        u32 buffer=guest_call(ctx,PSO3_TmpBuf_Alloc,g_u32(ctx,SMALL_DATA(SD_TMPBUF_KEY)));
        u32 destination=g_u32(ctx,self+LOADER_DEST),length=guest_call(ctx,PSO3_PRS_Decompress_Thunk,buffer);
        g_w32(ctx,sp+LDR_STK_OFFSET,0);
        u32 models=0;
        while(g_u32(ctx,sp+LDR_STK_OFFSET)<length){
            u32 chunk=guest_call(ctx,PSO3_NjChunk_LoadAndRelocate,buffer,sp+LDR_STK_OFFSET,sp+LDR_STK_KIND,destination,sp+LDR_STK_SIZE);
            u32 kind=g_u32(ctx,sp+LDR_STK_KIND);
            destination+=(g_u32(ctx,sp+LDR_STK_SIZE)+0x20u)&~31u;
            if(kind==MAGIC_NJCM){
                if((s32)models<4){g_w32(ctx,self+LOADER_MODELS+models*4,chunk);++models;}
            }else if(kind==MAGIC_NJTL){
                if(!g_u32(ctx,self+LOADER_TEXLIST)){
                    g_w32(ctx,self+LOADER_TEXLIST,chunk);
                    for(u32 i=0;i!=g_u32(ctx,g_u32(ctx,self+LOADER_TEXLIST)+4);++i)
                        g_w32(ctx,g_u32(ctx,g_u32(ctx,self+LOADER_TEXLIST))+i*12,TEXNAME_PLACEHOLDER);
                }
            }else if(kind==MAGIC_NMDM)g_w32(ctx,self+LOADER_MOTION,chunk);
        }
        guest_call(ctx,PSO3_TmpBuf_ReleaseByKey,g_u32(ctx,SMALL_DATA(SD_TMPBUF_KEY)));
        g_w32(ctx,self+LOADER_DEST,0);guest_call(ctx,PSO3_TAdxFileHandle_CloseAndClearBits,self);
    }
    port_frame_leave(ctx,0x40);
}

/* PSO3_TCMap_CyberDisp_Ctor (80297560,19 instructions).
 * r3 new display,r4 base argument,r5 field owner. Construct TObject, install the
 * simulator display class and owner, return self. */
void port_TCMap_CyberDisp_Ctor(CPUState* ctx){
    u32 self=ctx->gpr[3],basearg=ctx->gpr[4],owner=ctx->gpr[5];port_frame_enter(ctx,0x10);
    /* Base construct, then install the vtable, shared class pointer and owner. */
    guest_call(ctx,PSO3_TObject_Ctor_80134A60,self,basearg);
    g_w32(ctx,self+DISP_VTABLE,VTABLE_TCMap_CyberDisp);g_w32(ctx,self,g_u32(ctx,SMALL_DATA(SD_CYBERDISP_CLASS)));
    g_w32(ctx,self+DISP_OWNER,owner);ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}
/* PSO3_TCMap_CyberDisp_Dtor (802974EC,29 instructions).
 * r3 display,r4 signed low-half deletion flag. Detach owner, destroy TObject,
 * optionally free and return self. */
void port_TCMap_CyberDisp_Dtor(CPUState* ctx){
    u32 self=ctx->gpr[3],deleting=ctx->gpr[4];port_frame_enter(ctx,0x10);
    if(self){
        g_w32(ctx,self+DISP_VTABLE,VTABLE_TCMap_CyberDisp);ctx->gpr[3]=g_u32(ctx,self+DISP_OWNER);
        if(ctx->gpr[3]){guest_call(ctx,PSO3_TCMap_CyberDisp_ClearField10,ctx->gpr[3]);g_w32(ctx,self+DISP_OWNER,0);}
        guest_call(ctx,PSO3_TObject_Dtor,self,0);
        if((s16)deleting>0)guest_call(ctx,PSO3_Heap_Free,self);
    }
    ctx->gpr[3]=self;port_frame_leave(ctx,0x10);
}

/* PSO3_TObjButterflyLobby_DrawModel (801CF860,35 instructions).
 * r3 butterfly: position, yaw and pitch its model, apply growth scale except in
 * state 3, and draw the shared motion at the object's frame. Writes GX. */
void port_TObjButterflyLobby_DrawModel(CPUState* ctx){
    u32 self=ctx->gpr[3];port_frame_enter(ctx,0x10);
    guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);guest_call(ctx,PSO3_Nj_Translate_80388288,self+OBJ_POSITION);
    guest_call(ctx,PSO3_Nj_RotateY_80387898,0,g_u32(ctx,self+OBJ_YAW));guest_call(ctx,PSO3_Nj_RotateX_80387D2C,0,0xffffe000u);
    /* Growth scale applies in every state except 3. */
    if(g_s32(ctx,self+BFLY_FADE_STATE)!=3){
        double scale=g_f32(ctx,self+BFLY_FADE);set_fpr(ctx,1,scale);set_fpr(ctx,2,scale);set_fpr(ctx,3,scale);
        guest_call(ctx,PSO3_Nj_Scale_803871E0,0);
    }
    u32 motion=guest_call(ctx,PSO3_BinModel_GetMotion,g_u32(ctx,SMALL_DATA(SD_BFLY_MODEL)),0);
    set_fpr(ctx,1,g_f32(ctx,self+BFLY_WING_PHASE));guest_call(ctx,PSO3_Nj_DrawMotion_8038AFF0,g_u32(ctx,self+BFLY_MODEL_PIECE),motion);
    guest_call(ctx,PSO3_Nj_PopMatrix_80388200);port_frame_leave(ctx,0x10);
}

/* Add a node's position to a guest local after Vec3_Copy. Preserve float-register
 * leftovers: downstream Ninja helpers may leave f1 untouched. */
static void node_offset103(CPUState* ctx,u32 position,u32 node){
    set_fpr(ctx,1,g_f32(ctx,position));set_fpr(ctx,0,g_f32(ctx,node+PROPNODE_OFFSET));set_fpr(ctx,2,g_f32(ctx,position+VEC3_Y));
    set_fpr(ctx,0,(float)(ctx->fpr[1]+ctx->fpr[0]));set_fpr(ctx,1,g_f32(ctx,position+VEC3_Z));wf103(ctx,position,(float)ctx->fpr[0]);
    set_fpr(ctx,0,(float)(ctx->fpr[2]+g_f32(ctx,node+PROPNODE_OFFSET_Y)));wf103(ctx,position+VEC3_Y,(float)ctx->fpr[0]);
    set_fpr(ctx,0,(float)(ctx->fpr[1]+g_f32(ctx,node+PROPNODE_OFFSET_Z)));wf103(ctx,position+VEC3_Z,(float)ctx->fpr[0]);
}
/* Original signed clock conversion and fused phase arithmetic, including scratch
 * words consumed by fctiwz/stfd. Return the negated Z angle (PowerPC wrapping). */
static u32 spinner_angle103(CPUState* ctx,u32 scratch,double phase){
    g_w32(ctx,scratch,CLOCK_HIGH_WORD);g_w32(ctx,scratch+4,g_u32(ctx,SMALL_DATA(SD_SCENE_CLOCK))^0x80000000u);
    ctx->fpr[1]=read_f64(ctx,CLOCK_BIAS_DOUBLE);
    set_fpr(ctx,2,g_f32(ctx,F32_SPIN_RATE));ctx->fpr[0]=read_f64(ctx,scratch);
    set_fpr(ctx,3,g_f32(ctx,F32_ANGLE_TO_UNITS));set_fpr(ctx,0,(float)(ctx->fpr[0]-ctx->fpr[1]));
    double value;
    if(ppc_fma(ctx,ctx->fpr[2],ctx->fpr[0],phase,true,false,false,&value))set_fpr(ctx,0,value);
    set_fpr(ctx,0,(float)(ctx->fpr[3]*ctx->fpr[0]));
    u64 bits;union{u64 u;double d;} converted;
    if(ppc_fctiw(ctx,ctx->fpr[0],true,&bits)){converted.u=bits;ctx->fpr[0]=converted.d;}
    converted.d=ctx->fpr[0];g_w32(ctx,scratch+8,(u32)(converted.u>>32));g_w32(ctx,scratch+12,(u32)converted.u);
    return 0u-g_u32(ctx,scratch+12);
}
/* Depth/radius visibility test shared by the Molae draws. NaN follows the
 * original fcmpo/bge fall-through; negative radius bounds use one fused rounding. */
static int node_visible103(CPUState* ctx,u32 model,u32 position){
    set_fpr(ctx,2,g_f32(ctx,position+VEC3_Z));set_fpr(ctx,3,g_f32(ctx,model+PROPMODEL_RADIUS));
    if(ctx->fpr[2]>=ctx->fpr[3])return 0;
    set_fpr(ctx,1,g_f32(ctx,F32_DEPTH_MARGIN));set_fpr(ctx,0,g_f32(ctx,F32_DEPTH_FAR_BASE));
    double bound;
    if(ppc_fma(ctx,ctx->fpr[1],ctx->fpr[3],ctx->fpr[0],true,false,true,&bound))set_fpr(ctx,0,bound);
    return !(ctx->fpr[0]>=ctx->fpr[2]);
}
static void spinner103(CPUState* ctx,s32 slot,u32 blend){
    u32 parent=ctx->gpr[4];double phase=ctx->fpr[1];u32 sp=port_frame_enter(ctx,0x50);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+STK_POS,parent);node_offset103(ctx,sp+STK_POS,g_u32(ctx,SMALL_DATA(slot)));
    guest_call(ctx,blend);guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);guest_call(ctx,PSO3_Nj_Translate_80388288,parent);
    guest_call(ctx,PSO3_Nj_Translate_80388288,g_u32(ctx,SMALL_DATA(slot))+PROPNODE_OFFSET);
    guest_call(ctx,PSO3_Nj_RotateXYZ_80388080,g_u32(ctx,SMALL_DATA(slot))+PROPNODE_ROTATION,0);
    u32 angle=spinner_angle103(ctx,sp+STK_SPIN_SCRATCH,phase);guest_call(ctx,PSO3_Nj_RotateZ_80387920,0,angle);
    guest_call(ctx,0x8038701C,0,sp+STK_ORIGIN);
    u32 model=g_u32(ctx,g_u32(ctx,SMALL_DATA(slot))+PROPNODE_MODEL);ctx->gpr[3]=model;
    if(node_visible103(ctx,model,sp+STK_ORIGIN))guest_call(ctx,PSO3_Nj_DrawModel_80389BF0,model);
    guest_call(ctx,PSO3_Nj_PopMatrix_80388200);guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);port_frame_leave(ctx,0x50);
}
/* PSO3_StageComp_AmbientSE_DrawSpinnerA (80234948,77 instructions).
 * r4 parent position,f1 phase: draw spinner A with alpha-source blending and
 * signed-clock rotation within its depth interval. Writes GX; no explicit result. */
void port_StageComp_AmbientSE_DrawSpinnerA(CPUState* ctx){spinner103(ctx,AMBSE_G_ENTRY_3,PSO3_Nj_SetBlendSrcAlpha_8009F584);}
/* PSO3_StageComp_AmbientSE_DrawSpinnerB (80234A7C,77 instructions).
 * Same ABI as A; spinner B uses the default alpha blend before drawing. Writes GX. */
void port_StageComp_AmbientSE_DrawSpinnerB(CPUState* ctx){spinner103(ctx,AMBSE_G_ENTRY_2,PSO3_Nj_SetAlphaBlendDefault_8009F5B8);}

/* PSO3_StageComp_AmbientSE_DrawNodeChain (80234D14,117 instructions).
 * r4 scene root,r5 parent position,r6 shadow-scale flag,f1 spinner phase.
 * Walk child siblings in order, substituting the animated node at its selected
 * index; save/restore Ninja state and project each visible model's spot shadow.
 * The sibling list must terminate. Writes GX; final matrix pop supplies result. */
void port_StageComp_AmbientSE_DrawNodeChain(CPUState* ctx){
    u32 root=ctx->gpr[4],parent=ctx->gpr[5],shadow_scale=ctx->gpr[6];double phase=ctx->fpr[1];
    u32 sp=port_frame_enter(ctx,0x80);guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);guest_call(ctx,PSO3_Nj_Translate_80388288,parent);
    u32 node=g_u32(ctx,root+PROPNODE_CHILD),index=0;
    while(node){
        if(g_u32(ctx,node+PROPNODE_MODEL)){
            u32 transform=index==g_u32(ctx,SMALL_DATA(AMBSE_G_SPIN_INDEX))?g_u32(ctx,SMALL_DATA(AMBSE_G_LEAF_NODE)):node;
            guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+STK_POS,parent);node_offset103(ctx,sp+STK_POS,transform);
            guest_call(ctx,PSO3_NjStateSave_Ctor_8022199C,sp+STK_NJSTATE);
            set_fpr(ctx,0,g_f32(ctx,SMALL_DATA(SD_SHADOW_FADE_ALPHA)));wf103(ctx,NJ_STATE_SAVE_WORD,(float)ctx->fpr[0]);
            guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);guest_call(ctx,PSO3_Nj_Translate_80388288,transform+PROPNODE_OFFSET);
            guest_call(ctx,PSO3_Nj_RotateXYZ_80388080,transform+PROPNODE_ROTATION,0);
            if(index==g_u32(ctx,SMALL_DATA(AMBSE_G_SPIN_INDEX))){
                u32 angle=spinner_angle103(ctx,sp+STK_SPIN_SCRATCH_CHAIN,phase);guest_call(ctx,PSO3_Nj_RotateZ_80387920,0,angle);
            }
            guest_call(ctx,PSO3_Nj_ScaleV_80388228,transform+PROPNODE_SCALE);
            if(shadow_scale){
                set_fpr(ctx,2,g_f32(ctx,F32_SHADOW_SCALE_XZ));set_fpr(ctx,1,g_f32(ctx,F32_SHADOW_SCALE_Y));set_fpr(ctx,3,ctx->fpr[2]);
                guest_call(ctx,PSO3_Nj_Scale_803871E0,0);
            }
            guest_call(ctx,0x8038701C,0,sp+STK_ORIGIN);
            u32 model=g_u32(ctx,node+PROPNODE_MODEL);ctx->gpr[3]=model;
            if(node_visible103(ctx,model,sp+STK_ORIGIN)){
                guest_call(ctx,PSO3_Shadow_SetupSpotProjection,sp+STK_POS,transform+PROPNODE_ROTATION);
                guest_call(ctx,PSO3_Nj_DrawModel_80389BF0,g_u32(ctx,node+PROPNODE_MODEL));guest_call(ctx,PSO3_Shadow_Disable);
            }
            guest_call(ctx,PSO3_Nj_PopMatrix_80388200);guest_call(ctx,PSO3_NjStateSave_Dtor_80221934,sp+STK_NJSTATE,0xffffffffu);
        }
        node=g_u32(ctx,node+PROPNODE_SIBLING);++index;
    }
    guest_call(ctx,PSO3_Nj_PopMatrix_80388200);port_frame_leave(ctx,0x80);
}
/* PSO3_Tex_ReleaseInfoDsp (80228D70,11 instructions).
 * No arguments: delete the information display object, then release its shared
 * texture list. Return registers are supplied by the release call. Writes GX. */
void port_Tex_ReleaseInfoDsp(CPUState* ctx){
    port_frame_enter(ctx,0x10);guest_call(ctx,PSO3_Object_MarkForDelete_Thunk19);guest_call(ctx,PSO3_Nj_ReleaseTexture_803887F4,INFO_DSP_TEXLIST);port_frame_leave(ctx,0x10);
}
