/* Battle3h: effect allocation, texture ARAM cache, battle cameras and rewards. */
#include "port.h"
#include "leafops.h"
#define SD3H(x) (0x80581F20u+(u32)(s32)(x))
/* ---- layouts and constants (names only; values unchanged) ---- */
#define TEXCACHE_PTR   SD3H(-0x3CA0)  /* the card texture ARAM cache object */
#define ARAM_LIMIT     SD3H(-0x3CA4)  /* ARAM byte limit for the cache */
#define ARAM_BASE      SD3H(-0x3CA8)  /* ARAM base address of the cache */
#define ARAM_BUSY      SD3H(-0x3C9C)  /* set while an ARQ upload is in flight */
#define LOCAL_PLAYER_INDEX SD3H(-0x5BB8) /* slot of the local player (no label drawn for it) */
#define DEFAULT_TURNSTATE SD3H(-0x66F0) /* turn state returned for a null object */
#define CARD_DECK_PTR  SD3H(-0x3AD8)
#define REWARD_RANGE   SD3H(-0x3A8C)  /* upper bound handed to ItemDrop_RandScaled */
#define REWARD_RANK    SD3H(-0x3A90)  /* scene rank selecting the weight row */
#define CP_SCI_ZERO    (GUEST_R2-0x3298)  /* f32 0.0 */
#define CP_LABEL_A     (GUEST_R2-0x31C4)  /* f32 0.1794 */
#define CP_LABEL_NEG1  (GUEST_R2-0x31C8)  /* f32 -1.0 */
#define CP_LABEL_100K  (GUEST_R2-0x31C0)  /* f32 100000.0 */
#define CP_LABEL_1M    (GUEST_R2-0x31BC)  /* f32 1000000.0 */
#define CP_LABEL_ZERO  (GUEST_R2-0x31B8)  /* f32 0.0 */
#define CP_ONE         (GUEST_R2-0x2D10)  /* f32 1.0 */
#define CP_FADE_STEP   (GUEST_R2-0x2D0C)  /* f32 0.2: scroll bar fade step */
#define CP_ZERO_2D08   (GUEST_R2-0x2D08)  /* f32 0.0 */
#define CP_RAND_SCALE  (GUEST_R2-0x2D00)  /* f32 2^-15: scales rand() to 0..1 */
#define CP_HALF        (GUEST_R2-0x2CE8)  /* f32 0.5 */
#define CP_ANGLE_UNITS (GUEST_R2-0x2CE4)  /* f32 182.044: angle units per degree (65536/360) */
#define CP_ZERO_2CE0   (GUEST_R2-0x2CE0)  /* f32 0.0 */
#define CP_NEG_100     (GUEST_R2-0x2CD0)  /* f32 -100.0 */
#define CP_SIN_ONE     (GUEST_R2-0x2CA4)  /* f32 1.0 */
#define CP_SIN_NEG_ONE (GUEST_R2-0x2CA0)  /* f32 -1.0 */
#define DBL_I2F_MAGIC_A G_DBL_I2F_MAGIC_A  /* f64 0x4330000080000000: int-to-float magic */
#define DBL_SCROLL_EPS  G_DBL_SCROLL_EPS  /* f64 0.1: scroll easing threshold */
#define DBL_I2F_MAGIC_B G_INT_TO_DOUBLE_BIAS_8042CFD0  /* f64 0x4330000080000000: int-to-float magic */
#define DBL_YAW_TO_UNITS G_DBL_YAW_TO_UNITS /* f64 10430.38: radians to 16-bit angle units */
#define DBL_I2F_MAGIC_C G_DBL_I2F_MAGIC_C  /* f64 0x4330000080000000: int-to-float magic */
#define DBL_UNITS_TO_DEG G_DBL_UNITS_TO_DEG /* f64 0.00549316: 360/65536 */
#define RANDOM_ANGLE_TABLE G_RANDOM_ANGLE_TABLE /* 6 x {table ptr, count}, one per kind */
#define MOVER_PARAM_TEMPLATE G_MOVER_PARAM_TEMPLATE /* 7 floats copied as the mover parameter block */
#define CAMCARD_MOVER_CONFIGS G_CAMCARD_MOVER_CONFIGS /* 38 mover configs, 0x54 bytes each */
#define VT_AUTOELLILINK G_VT_AUTOELLILINK
#define VT_CAMERACARDMOVER G_VT_CAMERACARDMOVER
#define PLAYER_BATTLE_CTX_ARRAY G_PLAYER_BATTLE_CTX_ARRAY
#define TURNSTATE_ARRAY G_TURNSTATE_ARRAY  /* 0x11C-byte turn states */
#define TURNSTATE_DECODED G_TURNSTATE_DECODED /* scratch the delta-xor decode writes into */
#define REWARD_RNG G_REWARD_RNG
#define REWARD_TIERS G_REWARD_TIERS     /* 10 x 8 bytes; non-zero first word = tier enabled */
#define REWARD_RANKS_OFFLINE G_REWARD_RANKS_OFFLINE /* 0x28-byte rows of 10 u32 weights */
#define REWARD_RANKS_ONLINE G_REWARD_RANKS_ONLINE
#define ARQ_REQUEST G_ARQ_REQUEST
#define I2F_MAGIC_HI 0x43300000u     /* high word of the int-to-float magic double */
enum {
    OBJ_VTABLE = 0x18,               /* every object: -> vtable */
    SCI_MODEL_AUX = 0x24, SCI_MODEL_ENTRY = 0x34, SCI_VARIANT = 0x5C, /* TObjNpcHeroScientist */
    SCI_ATTACHMENT = 0x3B8, SCI_FLOAT_3BC = 0x3BC,
    TEXCACHE_COUNT = 4, TEXCACHE_RECORDS = 0xC,          /* CardTexAram: +0 bytes used */
    TEXREC_SIZE = 0xC, TEXREC_META = 0x10, TEXREC_STRIDE = 0x14,
    CAMPA_CONFIG = 0x1C, CAMPA_TARGET = 0x20, CAMPA_ANGLE_1 = 0x24, CAMPA_ANGLE_2 = 0x26, /* TCamCard_PreAttack */
    CAMPA_VEC_A = 0x28, CAMPA_VEC_B = 0x34, CAMPA_VEC_C = 0x40,
    PACONF_VEC_A = 4, PACONF_VEC_B = 0x10, PACONF_VEC_C = 0x1C, PACONF_ANGLE_1 = 0x28, PACONF_ANGLE_2 = 0x2A,
    LABEL_X = 0x10, LABEL_Y = 0x14, LABEL_SCALE = 0x38,  /* name-label widget */
    SCROLL_THUMB = 0x1C, SCROLL_THUMB2 = 0x20, SCROLL_X = 0x24, SCROLL_Y = 0x28, /* TAeScrollBar */
    SCROLL_TOTAL = 0x34, SCROLL_VISIBLE = 0x38, SCROLL_POS = 0x3C, SCROLL_TARGET = 0x40,
    SCROLL_STEP = 0x44, SCROLL_FADE = 0x4C, SCROLL_STATE = 0x5C,
    ELLI_KIND = 0x1C, ELLI_SEGMENT = 0x28, ELLI_VEC_A = 0x3C, ELLI_VEC_B = 0x48, ELLI_SEGMENTS = 0x8C, /* TCamCardAutoElliLink */
    SEG_STRIDE = 0x18, SEG_DURATION = 0x14, MOVERCFG_STRIDE = 0x54, MOVERCFG_COUNT = 38,
    MOVER_CONFIG = 0x1C, MOVER_PARAMS = 0x28, MOVER_TARGET = 0x44, MOVER_START = 0x48, MOVER_END = 0x54, /* TCameraCardMover */
    MOVER_FOCUS_A = 0x60, MOVER_FOCUS_B = 0x6C, MOVER_BASE_YAW = 0x78, MOVER_YAW = 0x7C,
    MOVER_SEPARATION = 0x80, MOVER_FOCUS_DIST = 0x84, MOVER_FLAGS = 0x94,
    SINBOARD_PHASE = 0x90, SINBOARD_FLAGS = 0x94, SINBOARD_END = 0xA0, /* TObjSinBoardCard */
    SINSRC_PHASE = 0x30, SINSRC_PACKED = 0x34,
    NPC_VF_INIT = 0x144,             /* NPC vtable slot: virtual init called from the ctors */
    MOVER_INTERVAL = 0x20, MOVER_GROUND = 0x24, MOVER_FRAMES = 0x88, MOVER_HEIGHT = 0x8C, MOVER_DONE = 0x90, TURNSTATE_NAME = 0xD8, TURNSTATE_NAME_LEN = 0xC /* TCameraCardMover, same names as card_draw.c */
};
static void set_fpr_single(CPUState* c,unsigned r,f64 x){c->fpr[r]=(f64)(f32)x;c->ps1[r]=c->fpr[r];}
static void store_fpr_f32(CPUState* c,u32 a,unsigned r){g_w32(c,a,lf_f32bits((f32)c->fpr[r]));}
static f64 read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
static void restore3h(CPUState* c,unsigned r,f64 v,f64 paired){union{f32 f;u32 u;}p={(f32)paired};
    if(!(p.u&0x7F800000)&&(p.u&0x7FFFFF))p.u=0;c->fpr[r]=v;c->ps1[r]=p.f;}
static void destroy3h(CPUState* c,u32 vt,u32 base){u32 obj=c->gpr[3],flag=c->gpr[4];if(obj){g_w32(c,obj+OBJ_VTABLE,vt);
    guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,PSO3_Heap_Free,obj);}c->gpr[3]=obj;}
/** Allocate damage feedback, forwarding the optional offset via the original stack argument. */
/* 802D09EC PSO3_Effect_SpawnRandomClipPlayerWithAlloc: 30 original instructions. */
void port_Effect_SpawnRandomClipPlayerWithAlloc(CPUState* ctx){
    /* Keep all 8 argument registers: the 8th goes to the callee's stack slot (sp+8). */
    u32 a[8];for(unsigned i=0;i<8;i++)a[i]=ctx->gpr[3+i];u32 sp=port_frame_enter(ctx,0x30);
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x4C);if(obj){g_w32(ctx,sp+8,a[7]);guest_call(ctx,PSO3_Effect_SpawnRandomClipPlayer,obj,a[0],a[1],a[2],a[3],a[4],a[5],a[6]);}
    port_frame_leave(ctx,0x30);
}
/* 802DC208 PSO3_Field34_Equals_ThunkB: 25 original instructions. */
void port_Field34_Equals_ThunkB(CPUState* ctx){
    /* True when the object's field 0x34 equals 1 and the threshold at SD(-0x3DAC) is >= 72; otherwise fall back to field-equals-2. */
    u32 obj=ctx->gpr[3];if(guest_call(ctx,PSO3_Field34_Equals,obj,1)&&(s32)g_u32(ctx,SD3H(-0x3DAC))>=72)ctx->gpr[3]=1;
    else ctx->gpr[3]=guest_call(ctx,PSO3_Field34_Equals,obj,2)!=0;
}
/** Resolve the scientist's model variant and the nested special-model attachment. */
/* 802E09E8 PSO3_TObjNpcHeroScientist_SelectModelEntry: 45 original instructions. */
void port_TObjNpcHeroScientist_SelectModelEntry(CPUState* ctx){
    /* Variant index outside 0..3 falls back to 0. */
    u32 obj=ctx->gpr[3];s32 variant=(s32)ctx->gpr[4];if(variant<0||variant>=4)variant=0;
    u32 model=guest_call(ctx,PSO3_BinModel_GetEntry_8001B6B0,g_u32(ctx,SD3H(-0x3D58)),(u32)variant),attachment=0;
    if(!g_u32(ctx,SD3H(-0x4408))&&variant==0){
        static const unsigned path[]={0x2C,0x2C,0x2C,0x30,0x30,0x30,0x30,0x30,0x2C,0x2C,0x30,0x30,0x30,0x2C,0x2C,0x30,0x30};
    /* Variant 0 outside a special mode follows a fixed 17-hop pointer chain (0x2C / 0x30 child links) to the attachment. */
        attachment=model;for(unsigned i=0;i<17;i++)attachment=g_u32(ctx,attachment+path[i]);
    }g_w32(ctx,obj+SCI_ATTACHMENT,attachment);ctx->gpr[3]=model;
}
/* 802E0C04 PSO3_TObjNpcHeroScientist_Create: 26 original instructions. */
void port_TObjNpcHeroScientist_Create(CPUState* ctx){
    /* Allocate and build the 0x20-byte control object, then the 0x3C0-byte NPC itself. */
    u32 source=ctx->gpr[3],control=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x20);
    if(control)control=guest_call(ctx,PSO3_TObjControl_Ctor,control,g_u32(ctx,SD3H(-0x5058)));
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x3C0);if(obj)obj=guest_call(ctx,PSO3_TObjNpcHeroScientist_Ctor,obj,control,source);ctx->gpr[3]=obj;
}
/* 802E0D40 PSO3_TObjNpcHeroScientist_Dtor: 22 original instructions. */
void port_TObjNpcHeroScientist_Dtor(CPUState* ctx){destroy3h(ctx,VTABLE_TObjNpcHeroScientist,PSO3_TNpcGroupB_Dtor);}
/** Construct the scientist NPC, its model/auxiliary data and previous-position history. */
/* 802E0D98 PSO3_TObjNpcHeroScientist_Ctor: 38 original instructions. */
void port_TObjNpcHeroScientist_Ctor(CPUState* ctx){
    /* Base ctor, vtable, vtable slot 0x144 (init with source), reset position history, then model entry/aux for the variant. */
    u32 obj=ctx->gpr[3],source=ctx->gpr[5];guest_call(ctx,PSO3_TNpcGroupB_Ctor);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TObjNpcHeroScientist);
    g_w32(ctx,obj,g_u32(ctx,SD3H(-0x67B0)));guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+OBJ_VTABLE)+NPC_VF_INIT),obj,source);
    guest_call(ctx,PSO3_TObjEnemyBase_ResetPrevPositions,obj);g_w32(ctx,obj+SCI_MODEL_ENTRY,guest_call(ctx,PSO3_TObjNpcHeroScientist_SelectModelEntry,obj,g_u32(ctx,obj+SCI_VARIANT)));
    g_w32(ctx,obj+SCI_MODEL_AUX,guest_call(ctx,PSO3_TObjNpcHeroScientist_GetModelAux,obj,g_u32(ctx,obj+SCI_VARIANT)));guest_call(ctx,PSO3_TObjNpcBase_InitDefaults,obj);
    set_fpr_single(ctx,0,g_f32(ctx,CP_SCI_ZERO));store_fpr_f32(ctx,obj+SCI_FLOAT_3BC,0);ctx->gpr[3]=obj;
}
/** Find a texture cache key and optionally return its byte count and metadata. */
/* 802E5408 PSO3_CardTexAram_Find: 52 original instructions. */
void port_CardTexAram_Find(CPUState* ctx){
    /* No record array: not found. */
    u32 obj=ctx->gpr[3],key=ctx->gpr[4],size=ctx->gpr[5],meta=ctx->gpr[6];if(!g_u32(ctx,obj+TEXCACHE_RECORDS)){ctx->gpr[3]=0;return;}
    /* Linear search of the 0x14-byte records for the key; on a hit report size and metadata. */
    for(s32 i=0;i<(s32)g_u32(ctx,obj+TEXCACHE_COUNT);i++)if(guest_call(ctx,PSO3_MapKey_Equals,obj,key,g_u32(ctx,obj+TEXCACHE_RECORDS)+(u32)i*TEXREC_STRIDE)){
        u32 rec=g_u32(ctx,obj+TEXCACHE_RECORDS)+(u32)i*TEXREC_STRIDE;if(meta)g_w32(ctx,meta,g_u32(ctx,rec+TEXREC_META));if(size)g_w32(ctx,size,g_u32(ctx,rec+TEXREC_SIZE));ctx->gpr[3]=1;return;}
    ctx->gpr[3]=0;
}
/* 802E5544 PSO3_CardTexAram_Find_ThunkA: 27 original instructions. */
void port_CardTexAram_Find_ThunkA(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],d=ctx->gpr[6],sp=port_frame_enter(ctx,0x30);
    /* Wrap the two halfword key parts in a sentinel-initialised record and forward to the cache's Find. */
    if(!g_u32(ctx,TEXCACHE_PTR))ctx->gpr[3]=0;
    else{guest_call(ctx,PSO3_Record_InitSentinels2,sp+8);g_w16(ctx,sp+8,a);g_w16(ctx,sp+0xA,b);guest_call(ctx,PSO3_CardTexAram_Find,g_u32(ctx,TEXCACHE_PTR),sp+8,c,d);}
    port_frame_leave(ctx,0x30);
}
/** Store a new aligned texture in ARAM, preserving cache operations and async completion callback. */
/* 802E56EC PSO3_CardTexAram_StoreEntry: 96 original instructions. */
void port_CardTexAram_StoreEntry(CPUState* ctx){
    u32 obj=ctx->gpr[3],key=ctx->gpr[4],data=ctx->gpr[5],size=ctx->gpr[6],meta=ctx->gpr[7],sp=port_frame_enter(ctx,0x40);
    /* Fail when the cache has no record array, the key is already stored, 255 records are used, or ARAM is exhausted. */
    if(!g_u32(ctx,obj+TEXCACHE_RECORDS))goto fail;
    for(s32 i=0;i<(s32)g_u32(ctx,obj+TEXCACHE_COUNT);i++)if(guest_call(ctx,PSO3_MapKey_Equals,obj,key,g_u32(ctx,obj+TEXCACHE_RECORDS)+(u32)i*TEXREC_STRIDE))goto fail;
    if((s32)g_u32(ctx,obj+TEXCACHE_COUNT)>=255)goto fail;
    u32 aligned=(size+31)&~31u;if(g_u32(ctx,obj)+aligned>g_u32(ctx,ARAM_LIMIT))goto fail;
    /* Flush the CPU cache for the texture, then queue the ARAM upload (ARQ) with a completion callback that clears the busy flag. */
    guest_call(ctx,SDK_DCFlushRange,data,aligned);guest_call(ctx,SDK_DCStoreRange,data,aligned);guest_call(ctx,SDK_DCInvalidateRange,data,aligned);
    g_w32(ctx,ARAM_BUSY,1);guest_call(ctx,SDK_ARQPostRequest,ARQ_REQUEST,6,0,1,data,g_u32(ctx,obj)+g_u32(ctx,ARAM_BASE),aligned,PSO3_Global_Clear3c9c);
    /* Build the new record on the stack and copy it into the next free slot, then advance count and used bytes. */
    u32 second=g_u16(ctx,key+2),first=g_u16(ctx,key),word=g_u32(ctx,key+4);
    g_w16(ctx,sp+0xA,second);g_w16(ctx,sp+8,first);g_w32(ctx,sp+0xC,word);
    g_w32(ctx,sp+0x10,g_u32(ctx,obj));g_w32(ctx,sp+0x14,size);g_w32(ctx,sp+0x18,meta);
    guest_call(ctx,PSO3_Struct14_CopyMixed2,g_u32(ctx,obj+TEXCACHE_RECORDS)+g_u32(ctx,obj+TEXCACHE_COUNT)*TEXREC_STRIDE,sp+8);
    g_w32(ctx,obj+TEXCACHE_COUNT,g_u32(ctx,obj+TEXCACHE_COUNT)+1);g_w32(ctx,obj,g_u32(ctx,obj)+aligned);ctx->gpr[3]=1;port_frame_leave(ctx,0x40);return;
fail:ctx->gpr[3]=0;port_frame_leave(ctx,0x40);
}
/* 802E5914 PSO3_CardTexAram_StoreEntry_ThunkA: 29 original instructions. */
void port_CardTexAram_StoreEntry_ThunkA(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],c=ctx->gpr[5],d=ctx->gpr[6],e=ctx->gpr[7],sp=port_frame_enter(ctx,0x40);
    if(!g_u32(ctx,TEXCACHE_PTR))ctx->gpr[3]=0;
    else{guest_call(ctx,PSO3_Record_InitSentinels2,sp+8);g_w16(ctx,sp+8,a);g_w16(ctx,sp+0xA,b);guest_call(ctx,PSO3_CardTexAram_StoreEntry,g_u32(ctx,TEXCACHE_PTR),sp+8,c,d,e);}
    port_frame_leave(ctx,0x40);
}
/* 802E7588 PSO3_TCamCard_PreAttack_Dtor: 22 original instructions. */
void port_TCamCard_PreAttack_Dtor(CPUState* ctx){destroy3h(ctx,VTABLE_TCamCard_PreAttack,PSO3_TObject_Dtor);}
/** Construct a pre-attack camera from three vectors and two signed angle fields. */
/* 802E75E0 PSO3_TCamCard_PreAttack_Ctor: 37 original instructions. */
void port_TCamCard_PreAttack_Ctor(CPUState* ctx){
    /* Base object ctor, vtable and the config-driven fields: target, config pointer, three vectors and two angles; then precompute the camera path. */
    u32 obj=ctx->gpr[3],target=ctx->gpr[5],config=ctx->gpr[6];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TCamCard_PreAttack);
    g_w32(ctx,obj,g_u32(ctx,SD3H(-0x6758)));g_w32(ctx,obj+CAMPA_TARGET,target);g_w32(ctx,obj+CAMPA_CONFIG,g_u32(ctx,config));
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+CAMPA_VEC_A,config+PACONF_VEC_A);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+CAMPA_VEC_B,config+PACONF_VEC_B);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+CAMPA_VEC_C,config+PACONF_VEC_C);
    g_w16(ctx,obj+CAMPA_ANGLE_1,g_u16(ctx,config+PACONF_ANGLE_1));g_w16(ctx,obj+CAMPA_ANGLE_2,g_u16(ctx,config+PACONF_ANGLE_2));guest_call(ctx,PSO3_TCamCard_PreAttack_ComputeCameraPath,obj);ctx->gpr[3]=obj;
}
/** Render remote player labels, compacting layout offsets only for labels actually drawn. */
/* 802E7674 PSO3_Battle_DrawPlayerNameLabel: 73 original instructions. */
void port_Battle_DrawPlayerNameLabel(CPUState* ctx){
    /* Set up the label layout from the pool constants, draw the heading text, then one name per other active player. */
    u32 widget=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    set_fpr_single(ctx,1,g_f32(ctx,CP_LABEL_A));set_fpr_single(ctx,3,g_f32(ctx,CP_LABEL_NEG1));set_fpr_single(ctx,2,g_f32(ctx,CP_LABEL_100K));
    set_fpr_single(ctx,0,g_f32(ctx,widget+LABEL_SCALE));set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);set_fpr_single(ctx,1,ctx->fpr[3]/ctx->fpr[0]);guest_call(ctx,PSO3_UI_SetPending4F98_801599CC,widget,0,0);
    set_fpr_single(ctx,0,g_f32(ctx,widget+LABEL_X));store_fpr_f32(ctx,sp+8,0);set_fpr_single(ctx,0,g_f32(ctx,widget+LABEL_Y));store_fpr_f32(ctx,sp+0xC,0);
    u32 text=guest_call(ctx,PSO3_Text_GetGroup2,0x2D);set_fpr_single(ctx,1,g_f32(ctx,CP_LABEL_1M));set_fpr_single(ctx,2,g_f32(ctx,CP_LABEL_ZERO));guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+8,text,0xFFFFFFFF,0);
    /* Skip the local player (and slots 0..3 in team mode); each drawn label advances the per-label table offset by 8. */
    unsigned offset=0;for(unsigned i=0;i<12;i++){
        if(i==g_u32(ctx,LOCAL_PLAYER_INDEX)||(g_u32(ctx,SD3H(-0x440C))==4&&i<4))continue;
        u32 player=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,i);if(!player)continue;
        set_fpr_single(ctx,2,g_f32(ctx,widget+LABEL_X));set_fpr_single(ctx,1,g_f32(ctx,0x80484954+offset));set_fpr_single(ctx,0,g_f32(ctx,0x80484958+offset));
        set_fpr_single(ctx,1,ctx->fpr[2]+ctx->fpr[1]);store_fpr_f32(ctx,sp+8,1);set_fpr_single(ctx,1,g_f32(ctx,widget+LABEL_Y));set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);store_fpr_f32(ctx,sp+0xC,0);
        u32 color=guest_call(ctx,PSO3_Object_Get28,player),name=guest_call(ctx,PSO3_PlayerBattleCtx_GetName,player);
        set_fpr_single(ctx,1,g_f32(ctx,CP_LABEL_1M));set_fpr_single(ctx,2,g_f32(ctx,CP_LABEL_ZERO));guest_call(ctx,PSO3_Font_DrawText_8015961C,sp+8,name,color,0);offset+=8;
    }port_frame_leave(ctx,0x30);
}
/* 802EA2F4 PSO3_PlayerBattleCtx_Destroy: 19 original instructions. */
void port_PlayerBattleCtx_Destroy(CPUState* ctx){
    u32 at=PLAYER_BATTLE_CTX_ARRAY+ctx->gpr[3]*4,obj=g_u32(ctx,at);if(obj){guest_call(ctx,PSO3_SysFree_Thunk20,obj,1);g_w32(ctx,at,0);}
}
/* 802EA828 PSO3_GetTurnStatePtr_Thunk: 14 original instructions. */
void port_GetTurnStatePtr_Thunk(CPUState* ctx){guest_call(ctx,PSO3_GetTurnStatePtr,TURNSTATE_ARRAY+g_u32(ctx,ctx->gpr[3]+4)*0x11C);}
/* 802ECBA4 PSO3_GetTurnStatePtr: 18 original instructions. */
void port_GetTurnStatePtr(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(!obj)ctx->gpr[3]=DEFAULT_TURNSTATE;else{guest_call(ctx,PSO3_Codec_DecodeXor7fDelta,TURNSTATE_DECODED,obj+TURNSTATE_NAME,TURNSTATE_NAME_LEN);ctx->gpr[3]=TURNSTATE_DECODED;}
}
/* 80305BFC PSO3_CardRef_ToDeckCardIdAndCopy_Thunk: 29 original instructions. */
void port_CardRef_ToDeckCardIdAndCopy_Thunk(CPUState* ctx){
    u32 packet=ctx->gpr[3];if(!g_u32(ctx,CARD_DECK_PTR))return;
    for(s32 i=0;i<(s8)g_u8(ctx,packet+9);i++)guest_call(ctx,PSO3_CardRef_ToDeckCardIdAndCopy,g_u32(ctx,CARD_DECK_PTR),(u32)(s8)g_u8(ctx,packet+8),(u32)g_s16(ctx,packet+0xA),(u32)g_s16(ctx,packet+0xC+(u32)i*2));
}
/* 80305C70 PSO3_CardRef_ToDeckCardIdAndCopy: 25 original instructions. */
void port_CardRef_ToDeckCardIdAndCopy(CPUState* ctx){
    u32 obj=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],card=guest_call(ctx,PSO3_CardRef_ToDeckCardId,ctx->gpr[6]);
    guest_call(ctx,PSO3_Nj_MemCopy_8038CED4,obj,obj+6,0x2FA);guest_call(ctx,PSO3_Struct_Set3Halfwords,obj+0x2FA,a,b,card);
}
/* TAeScrollBar fields (named in readability round 3). */
enum {
    SCROLL_ELEM_CARDOBJ = 0x1C,   /* embedded card object of a linked element (scale/xy/ctrl target) */
};

/** Animate scroll position, thumb scale and fade for both linked AE elements. */
/* 80306E48 PSO3_TAeScrollBar_Update: 99 original instructions. */
void port_TAeScrollBar_Update(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),thumb=g_u32(ctx,obj+SCROLL_THUMB);
    /* Delete the bar when either linked element is gone. */
    if(!thumb||!g_u32(ctx,obj+SCROLL_THUMB2)){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,obj);port_frame_leave(ctx,0x20);return;}
    u32 total=g_u32(ctx,obj+SCROLL_TOTAL),visible=g_u32(ctx,obj+SCROLL_VISIBLE);
    /* Thumb scale = visible / total, or 1.0 when everything fits. */
    if((s32)total<=(s32)visible)set_fpr_single(ctx,2,g_f32(ctx,CP_ONE));
    else{
        g_w32(ctx,sp+0xC,visible^0x80000000);g_w32(ctx,sp+8,I2F_MAGIC_HI);ctx->fpr[2]=read_f64(ctx,DBL_I2F_MAGIC_A);
        ctx->fpr[0]=read_f64(ctx,sp+8);g_w32(ctx,sp+0x14,total^0x80000000);set_fpr_single(ctx,1,ctx->fpr[0]-ctx->fpr[2]);
        g_w32(ctx,sp+0x10,I2F_MAGIC_HI);ctx->fpr[0]=read_f64(ctx,sp+0x10);set_fpr_single(ctx,0,ctx->fpr[0]-ctx->fpr[2]);set_fpr_single(ctx,2,ctx->fpr[1]/ctx->fpr[0]);
    }
    set_fpr_single(ctx,1,g_f32(ctx,CP_ONE));guest_call(ctx,PSO3_CardObj_SetScale28_8024F2CC,thumb+SCROLL_ELEM_CARDOBJ);
    /* Ease the scroll position toward its target once it is farther than 0.1 away. */
    set_fpr_single(ctx,1,g_f32(ctx,obj+SCROLL_TARGET));set_fpr_single(ctx,0,g_f32(ctx,obj+SCROLL_POS));set_fpr_single(ctx,1,ctx->fpr[1]-ctx->fpr[0]);guest_call(ctx,PSO3_fabs);
    ctx->fpr[0]=read_f64(ctx,DBL_SCROLL_EPS);
    if(!(ctx->fpr[1]<=ctx->fpr[0])){set_fpr_single(ctx,1,g_f32(ctx,obj+SCROLL_POS));set_fpr_single(ctx,0,g_f32(ctx,obj+SCROLL_STEP));set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);store_fpr_f32(ctx,obj+SCROLL_POS,0);}
    set_fpr_single(ctx,1,g_f32(ctx,obj+SCROLL_Y));set_fpr_single(ctx,0,g_f32(ctx,obj+SCROLL_POS));set_fpr_single(ctx,2,ctx->fpr[1]+ctx->fpr[0]);set_fpr_single(ctx,1,g_f32(ctx,obj+SCROLL_X));guest_call(ctx,PSO3_CardObj_SetXY18_8024F2E0,g_u32(ctx,obj+SCROLL_THUMB)+SCROLL_ELEM_CARDOBJ);
    /* Fade state 1 fades in (-0.2 per step to 0.0 then state 2); state 3 fades out (+0.2 to 1.0 then state 0). */
    if(g_u32(ctx,obj+SCROLL_STATE)==1){set_fpr_single(ctx,2,g_f32(ctx,obj+SCROLL_FADE));set_fpr_single(ctx,1,g_f32(ctx,CP_FADE_STEP));set_fpr_single(ctx,0,g_f32(ctx,CP_ZERO_2D08));
        set_fpr_single(ctx,1,ctx->fpr[2]-ctx->fpr[1]);store_fpr_f32(ctx,obj+SCROLL_FADE,1);set_fpr_single(ctx,1,g_f32(ctx,obj+SCROLL_FADE));
        if(ctx->fpr[1]<=ctx->fpr[0]){store_fpr_f32(ctx,obj+SCROLL_FADE,0);g_w32(ctx,obj+SCROLL_STATE,2);}}
    if(g_u32(ctx,obj+SCROLL_STATE)==3){set_fpr_single(ctx,2,g_f32(ctx,obj+SCROLL_FADE));set_fpr_single(ctx,1,g_f32(ctx,CP_FADE_STEP));set_fpr_single(ctx,0,g_f32(ctx,CP_ONE));
        set_fpr_single(ctx,1,ctx->fpr[2]+ctx->fpr[1]);store_fpr_f32(ctx,obj+SCROLL_FADE,1);set_fpr_single(ctx,1,g_f32(ctx,obj+SCROLL_FADE));
        if(ctx->fpr[1]>=ctx->fpr[0]){store_fpr_f32(ctx,obj+SCROLL_FADE,0);g_w32(ctx,obj+SCROLL_STATE,0);}}
    /* Push the fade value to both linked elements. */
    guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,g_u32(ctx,obj+SCROLL_THUMB)+SCROLL_ELEM_CARDOBJ,obj+SCROLL_FADE);guest_call(ctx,PSO3_AeObj_UpdateParticleCtrl34_8024F2A0,g_u32(ctx,obj+SCROLL_THUMB2)+SCROLL_ELEM_CARDOBJ,obj+SCROLL_FADE);port_frame_leave(ctx,0x20);
}
/** Pick one of the kind's random angle slots from the stack-local range table. */
/* 80307648 PSO3_TCamCardAutoElliLink_RandomAngleForKind: 53 original instructions. */
void port_TCamCardAutoElliLink_RandomAngleForKind(CPUState* ctx){
    s32 kind=(s32)ctx->gpr[4];u32 sp=port_frame_enter(ctx,0x70);
    /* Copy the six {table, count} range records (8 bytes each) to the stack. */
    for(unsigned off=0;off<64;off+=8){u32 a=g_u32(ctx,RANDOM_ANGLE_TABLE+off),b=g_u32(ctx,0x8042CF94+off);g_w32(ctx,sp+8+off,a);g_w32(ctx,sp+12+off,b);}
    /* Kinds outside 0..5 return null. */
    if(kind<0||kind>=6){ctx->gpr[3]=0;port_frame_leave(ctx,0x70);return;}
    /* random * 2^-15 * count, converted to an int index; each range entry is 0x48 bytes. */
    u32 rec=sp+8+(u32)kind*8,count=g_u32(ctx,rec+4),random=guest_call(ctx,SDK_rand);
    g_w32(ctx,sp+0x4C,random^0x80000000);g_w32(ctx,sp+0x48,I2F_MAGIC_HI);ctx->fpr[3]=read_f64(ctx,DBL_I2F_MAGIC_B);
    set_fpr_single(ctx,1,g_f32(ctx,CP_RAND_SCALE));ctx->fpr[0]=read_f64(ctx,sp+0x48);g_w32(ctx,sp+0x54,count^0x80000000);
    set_fpr_single(ctx,2,ctx->fpr[0]-ctx->fpr[3]);g_w32(ctx,sp+0x50,I2F_MAGIC_HI);ctx->fpr[0]=read_f64(ctx,sp+0x50);
    set_fpr_single(ctx,1,ctx->fpr[1]*ctx->fpr[2]);set_fpr_single(ctx,0,ctx->fpr[0]-ctx->fpr[3]);set_fpr_single(ctx,0,ctx->fpr[0]*ctx->fpr[1]);lf_fctiw(ctx,0,0,1);
    u64 bits=lf_f64bits(ctx->fpr[0]);g_w32(ctx,sp+0x58,(u32)(bits>>32));g_w32(ctx,sp+0x5C,(u32)bits);
    ctx->gpr[3]=g_u32(ctx,rec)+(u32)bits*0x48;port_frame_leave(ctx,0x70);
}
/* TCamCardAutoElliLink fields (named in readability round 3). */
enum {
    ELLI_ARG = 0x24,   /* u32 constructor argument 5 */
};

/** Advance the linked camera's segment list and instantiate its configured mover. */
/* 8030771C PSO3_TCamCardAutoElliLink_StartNextSegment: 58 original instructions. */
void port_TCamCardAutoElliLink_StartNextSegment(CPUState* ctx){
    /* Step to the next segment; type 0xFFFFFFFF or >= 38 ends the list. */
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),index=g_u32(ctx,obj+ELLI_SEGMENT)+1;g_w32(ctx,obj+ELLI_SEGMENT,index);
    u32 entry=g_u32(ctx,obj+ELLI_SEGMENTS)+index*SEG_STRIDE,type=g_u32(ctx,entry);if(type==0xFFFFFFFF||(s32)type>=MOVERCFG_COUNT){ctx->gpr[3]=0;port_frame_leave(ctx,0x20);return;}
    /* Allocate the 0x98-byte mover and construct it from the segment type's config row (0x54 bytes each). */
    u32 config=CAMCARD_MOVER_CONFIGS+type*MOVERCFG_STRIDE,mover=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x98);
    if(mover){g_w32(ctx,sp+8,I2F_MAGIC_HI);g_w32(ctx,sp+0xC,g_u32(ctx,entry+SEG_DURATION)^0x80000000);ctx->fpr[1]=read_f64(ctx,DBL_I2F_MAGIC_B);
        ctx->fpr[0]=read_f64(ctx,sp+8);set_fpr_single(ctx,2,g_f32(ctx,obj+0x54));set_fpr_single(ctx,1,ctx->fpr[0]-ctx->fpr[1]);
        mover=guest_call(ctx,PSO3_TObject_CtorWithPositionB,mover,obj,g_u32(ctx,obj+ELLI_ARG),config,obj+ELLI_VEC_A,obj+ELLI_VEC_B);}
    /* Kind 5 marks the mover with flag bit 0; then refresh its focus and distance. */
    if(mover){if(g_u32(ctx,obj+ELLI_KIND)==5)guest_call(ctx,PSO3_Object_Set94Bit0,mover);guest_call(ctx,PSO3_CamCard_UpdateFocusAndDistance,mover);}
    ctx->gpr[3]=mover;port_frame_leave(ctx,0x20);
}
/* 803079C8 PSO3_TCamCardAutoElliLink_Dtor: 22 original instructions. */
void port_TCamCardAutoElliLink_Dtor(CPUState* ctx){destroy3h(ctx,VT_AUTOELLILINK,PSO3_TObject_Dtor);}
/* CameraCardMoverConfig fields (named in readability round 3). */
enum {
    MOVERCFG_FOCUS_A_MODE = 0x24,   /* s32 focus A mode: 0 start, 1 end, 2 midpoint */
};

/** Resolve a camera focus endpoint or midpoint and optionally rotate/add its offset vector. */
/* 80307D4C PSO3_CamCard_GetFocusPoint: 129 original instructions. */
void port_CamCard_GetFocusPoint(CPUState* ctx){
    u32 obj=ctx->gpr[3],mode=ctx->gpr[4],out=ctx->gpr[5],offset=ctx->gpr[6],sp=port_frame_enter(ctx,0x40);
    /* Save f31, keep the f32 argument in it; modes 0/1 use an endpoint, mode 2 the midpoint, others zero. */
    f64 saved=ctx->fpr[31],paired=ctx->ps1[31];ctx->fpr[31]=ctx->fpr[1];int valid=mode<=2;
    if(mode==0||mode==1){guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,out,obj+(mode==0?MOVER_START:MOVER_END));
        if(g_u32(ctx,obj+MOVER_FLAGS)&1){
            set_fpr_single(ctx,2,g_f32(ctx,GUEST_R2-(mode==0?0x2CEC:0x2CF0)));set_fpr_single(ctx,3,g_f32(ctx,GUEST_R2-(mode==0?0x2CF0:0x2CEC)));
            for(unsigned off=0;off<12;off+=4){set_fpr_single(ctx,0,g_f32(ctx,obj+MOVER_END+off));set_fpr_single(ctx,1,g_f32(ctx,obj+MOVER_START+off));
                set_fpr_single(ctx,0,ctx->fpr[2]*ctx->fpr[0]);lf_fma(ctx,0,3,1,0,1,0,0);store_fpr_f32(ctx,obj+(mode==0?MOVER_END:MOVER_START)+off,0);}
        }
    }else if(mode==2){
        if(g_u32(ctx,obj+MOVER_FLAGS)&1){u32 owner=g_u32(ctx,obj+MOVER_CONFIG);
            if(!g_u32(ctx,owner+MOVERCFG_FOCUS_A_MODE))guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+MOVER_END,obj+MOVER_START);else guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+MOVER_START,obj+MOVER_END);}
        set_fpr_single(ctx,2,g_f32(ctx,CP_HALF));
        for(unsigned off=0;off<12;off+=4){set_fpr_single(ctx,1,g_f32(ctx,obj+MOVER_START+off));set_fpr_single(ctx,0,g_f32(ctx,obj+MOVER_END+off));
            set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);set_fpr_single(ctx,0,ctx->fpr[2]*ctx->fpr[0]);store_fpr_f32(ctx,out+off,0);}
    }else guest_call(ctx,SDK_memset,out,0,12);
    /* With an offset vector: rotate it by yaw * 182.04 (65536/360) around Y and add it to the result. */
    if(valid&&offset){guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);guest_call(ctx,PSO3_Nj_UnitMatrix_80387358,0);
        set_fpr_single(ctx,0,g_f32(ctx,CP_ANGLE_UNITS));set_fpr_single(ctx,0,ctx->fpr[0]*ctx->fpr[31]);lf_fctiw(ctx,0,0,1);
        u64 bits=lf_f64bits(ctx->fpr[0]);g_w32(ctx,sp+0x18,(u32)(bits>>32));g_w32(ctx,sp+0x1C,(u32)bits);
        guest_call(ctx,PSO3_Nj_RotateY_80387898,0,(u32)bits);guest_call(ctx,PSO3_Nj_CalcPointCur_80387F0C,offset,sp+8);guest_call(ctx,PSO3_Nj_PopMatrix_80388200);guest_call(ctx,PSO3_Nj_Vec3_Add_80386F6C,out,sp+8);
    }restore3h(ctx,31,saved,paired);port_frame_leave(ctx,0x40);
}
/* CameraCardMoverConfig fields (named in readability round 3). */
enum {
    MOVERCFG_FOCUS_A_OFFSET = 0x28,   /* vec3 offset rotated by yaw and added to focus A */
    MOVERCFG_FOCUS_B_MODE = 0x34,   /* s32 focus B mode: 0 start, 1 end, 2 midpoint */
    MOVERCFG_FOCUS_B_OFFSET = 0x38,   /* vec3 offset rotated by yaw and added to focus B */
};

/** Update the focus separation, quantized yaw and mover's seven-float configuration. */
/* 80307F50 PSO3_CamCard_UpdateFocusAndDistance: 121 original instructions. */
void port_CamCard_UpdateFocusAndDistance(CPUState* ctx){
    /* Focus point at the midpoint, then end-start vector and its length. */
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x60);set_fpr_single(ctx,1,g_f32(ctx,CP_ZERO_2CE0));guest_call(ctx,PSO3_CamCard_GetFocusPoint,obj,2,sp+0x14,0);
    for(unsigned off=0;off<12;off+=4)g_w32(ctx,sp+8+off,g_u32(ctx,obj+MOVER_END+off));
    guest_call(ctx,PSO3_Nj_Vec3_Sub_803879F4,sp+8,obj+MOVER_START);guest_call(ctx,PSO3_Nj_Vec3_Length_8038725C,sp+8);store_fpr_f32(ctx,obj+MOVER_SEPARATION,1);
    set_fpr_single(ctx,1,g_f32(ctx,sp+8));u32 flat=guest_call(ctx,PSO3_Float_InOpenRange);
    if(flat){set_fpr_single(ctx,1,g_f32(ctx,sp+0x10));flat=guest_call(ctx,PSO3_Float_InOpenRange);}
    /* Flat (both x and z near zero): reuse the base yaw; otherwise quantise atan2 into the mover's yaw. */
    if(flat){set_fpr_single(ctx,0,g_f32(ctx,obj+MOVER_BASE_YAW));store_fpr_f32(ctx,obj+MOVER_YAW,0);}
    else{
        set_fpr_single(ctx,1,g_f32(ctx,sp+8));set_fpr_single(ctx,2,g_f32(ctx,sp+0x10));guest_call(ctx,PSO3_atan2f_8001594C);
        set_fpr_single(ctx,0,g_f32(ctx,sp+0x10));ctx->fpr[4]=read_f64(ctx,DBL_YAW_TO_UNITS);ctx->fpr[2]=-ctx->fpr[0];
        set_fpr_single(ctx,3,g_f32(ctx,sp+8));ctx->fpr[0]=ctx->fpr[4]*ctx->fpr[1];ctx->fpr[1]=-ctx->fpr[3];lf_fctiw(ctx,0,0,1);
        u64 bits=lf_f64bits(ctx->fpr[0]);g_w32(ctx,sp+0x40,(u32)(bits>>32));g_w32(ctx,sp+0x44,(u32)bits);u32 angle=(u32)bits;
        guest_call(ctx,PSO3_atan2f_8001594C);g_w32(ctx,sp+0x4C,angle^0x80000000);g_w32(ctx,sp+0x48,I2F_MAGIC_HI);
        ctx->fpr[1]=read_f64(ctx,DBL_I2F_MAGIC_C);ctx->fpr[0]=read_f64(ctx,sp+0x48);ctx->fpr[2]=read_f64(ctx,DBL_UNITS_TO_DEG);
        ctx->fpr[0]-=ctx->fpr[1];ctx->fpr[0]*=ctx->fpr[2];set_fpr_single(ctx,0,ctx->fpr[0]);store_fpr_f32(ctx,obj+MOVER_YAW,0);
    }
    /* Resolve both focus points from the config, then the seven-float mover parameter block. */
    u32 config=g_u32(ctx,obj+MOVER_CONFIG);set_fpr_single(ctx,1,g_f32(ctx,obj+MOVER_YAW));guest_call(ctx,PSO3_CamCard_GetFocusPoint,obj,g_u32(ctx,config+MOVERCFG_FOCUS_A_MODE),obj+MOVER_FOCUS_A,config+MOVERCFG_FOCUS_A_OFFSET);
    config=g_u32(ctx,obj+MOVER_CONFIG);set_fpr_single(ctx,1,g_f32(ctx,obj+MOVER_YAW));guest_call(ctx,PSO3_CamCard_GetFocusPoint,obj,g_u32(ctx,config+MOVERCFG_FOCUS_B_MODE),obj+MOVER_FOCUS_B,config+MOVERCFG_FOCUS_B_OFFSET);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+8,obj+MOVER_FOCUS_B);guest_call(ctx,PSO3_Nj_Vec3_Sub_803879F4,sp+8,obj+MOVER_FOCUS_A);guest_call(ctx,PSO3_Nj_Vec3_Length_8038725C,sp+8);
    store_fpr_f32(ctx,obj+MOVER_FOCUS_DIST,1);for(unsigned off=0;off<28;off+=4)g_w32(ctx,sp+0x20+off,g_u32(ctx,MOVER_PARAM_TEMPLATE+off));
    set_fpr_single(ctx,3,g_f32(ctx,CP_HALF));set_fpr_single(ctx,1,g_f32(ctx,sp+0x14));config=g_u32(ctx,obj+MOVER_CONFIG);
    set_fpr_single(ctx,4,g_f32(ctx,obj+MOVER_SEPARATION));set_fpr_single(ctx,2,g_f32(ctx,config+4));set_fpr_single(ctx,0,g_f32(ctx,sp+0x1C));
    lf_fma(ctx,2,4,3,2,1,0,0);store_fpr_f32(ctx,sp+0x20,2);set_fpr_single(ctx,2,g_f32(ctx,obj+MOVER_YAW));store_fpr_f32(ctx,sp+0x24,2);
    store_fpr_f32(ctx,sp+0x28,1);set_fpr_single(ctx,1,g_f32(ctx,config));store_fpr_f32(ctx,sp+0x2C,1);store_fpr_f32(ctx,sp+0x30,0);
    set_fpr_single(ctx,0,g_f32(ctx,config+0x10));store_fpr_f32(ctx,sp+0x34,0);guest_call(ctx,PSO3_Struct1c_CopyFloats,obj+MOVER_PARAMS,sp+0x20);port_frame_leave(ctx,0x60);
}
/* 8030857C PSO3_TCameraCardMover_Dtor: 22 original instructions. */
void port_TCameraCardMover_Dtor(CPUState* ctx){destroy3h(ctx,VT_CAMERACARDMOVER,PSO3_TObject_Dtor);}
/** Initialize a camera mover with endpoint vectors, duration and angle. */
/* 803085D4 PSO3_TObject_CtorWithPositionB: 48 original instructions. */
void port_TObject_CtorWithPositionB(CPUState* ctx){
    u32 obj=ctx->gpr[3],target=ctx->gpr[5],config=ctx->gpr[6],a=ctx->gpr[7],b=ctx->gpr[8];
    f64 s30=ctx->fpr[30],p30=ctx->ps1[30],s31=ctx->fpr[31],p31=ctx->ps1[31];ctx->fpr[30]=ctx->fpr[1];ctx->fpr[31]=ctx->fpr[2];
    /* Base ctor and vtable; store config, target, endpoints, and angle/time floats from f1/f2. */
    guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+OBJ_VTABLE,VT_CAMERACARDMOVER);g_w32(ctx,obj+MOVER_DONE,0);g_w32(ctx,obj+MOVER_CONFIG,config);
    store_fpr_f32(ctx,obj+MOVER_INTERVAL,30);g_w32(ctx,obj+MOVER_TARGET,target);g_w32(ctx,obj+MOVER_FRAMES,0);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+MOVER_START,a);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+MOVER_END,b);
    store_fpr_f32(ctx,obj+MOVER_BASE_YAW,31);set_fpr_single(ctx,1,g_f32(ctx,CP_ZERO_2CE0));set_fpr_single(ctx,0,g_f32(ctx,CP_NEG_100));store_fpr_f32(ctx,obj+MOVER_HEIGHT,1);
    g_w32(ctx,obj+MOVER_FLAGS,0);store_fpr_f32(ctx,obj+MOVER_GROUND,0);ctx->gpr[3]=obj;restore3h(ctx,31,s31,p31);restore3h(ctx,30,s30,p30);
}
/* 8030A0FC PSO3_TObjSinBoardCard_Dtor: 22 original instructions. */
void port_TObjSinBoardCard_Dtor(CPUState* ctx){destroy3h(ctx,VTABLE_TObjSinBoardCard,PSO3_TObjRootBase_Dtor);}
/** Construct a sinusoidal board card, clamping its phase and decoding three signed nibbles. */
/* 8030A154 PSO3_TObjSinBoardCard_Ctor: 60 original instructions. */
void port_TObjSinBoardCard_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3],source=ctx->gpr[5];guest_call(ctx,PSO3_TObjRootBase_Ctor);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TObjSinBoardCard);g_w32(ctx,obj,g_u32(ctx,SD3H(-0x6548)));
    /* Virtual init (slot 0x1C), clamp phase from source to 0..31. */
    guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+OBJ_VTABLE)+0x1C),obj,source);s32 phase=(s32)g_u32(ctx,source+SINSRC_PHASE);if(phase<0)phase=0;if(phase>=32)phase=31;g_w32(ctx,obj+SINBOARD_PHASE,(u32)phase);
    s32 packed=(s32)g_u32(ctx,source+SINSRC_PACKED);set_fpr_single(ctx,1,g_f32(ctx,CP_SIN_ONE));set_fpr_single(ctx,0,g_f32(ctx,CP_SIN_NEG_ONE));
    /* Decode three base-16 digits of the packed word: digit==1 gives 0.0, otherwise 1.0. */
    for(int off=8;off>=0;off-=4){store_fpr_f32(ctx,obj+SINBOARD_FLAGS+(u32)off,packed%16==1?0:1);packed/=16;}g_w32(ctx,obj+SINBOARD_END,0);ctx->gpr[3]=obj;
}
/* 8030A244 PSO3_TObjSinBoardCard_Create: 19 original instructions. */
void port_TObjSinBoardCard_Create(CPUState* ctx){
    u32 source=ctx->gpr[3],obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xA4);if(obj)obj=guest_call(ctx,PSO3_TObjSinBoardCard_Ctor,obj,g_u32(ctx,SD3H(-0x5054)),source);ctx->gpr[3]=obj;
}
/** Draw one rarity threshold using the scene-specific rank table, skipping disabled tiers. */
/* 8030D604 PSO3_CardReward_PickRarityTier: 51 original instructions. */
void port_CardReward_PickRarityTier(CPUState* ctx){
    /* Roll a scaled random value, then walk the enabled tiers summing their rank-table weights until the roll falls below the sum. */
    u32 random=guest_call(ctx,PSO3_ItemDrop_RandScaled,REWARD_RNG,g_u32(ctx,REWARD_RANGE)),sum=0;
    for(unsigned i=0;i<10;i++)if(g_u32(ctx,REWARD_TIERS+i*8)){
        u32 online=guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C),rank=g_u32(ctx,REWARD_RANK);
        sum+=g_u32(ctx,(online?REWARD_RANKS_OFFLINE:REWARD_RANKS_ONLINE)+rank*0x28+i*4);
        if(random<sum){ctx->gpr[3]=i;return;}
    }ctx->gpr[3]=0;
}
