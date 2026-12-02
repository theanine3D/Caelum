/* Battle batch5b: card requests, battle HUD, AI and texture-resource lifetimes. */
#include "port.h"
#include "leafops.h"
#define SD5B(x) (0x80581F20u+(u32)(s32)(x))
enum { OBJECT_VTABLE=0x18, REQUEST_VTABLE=8, HUD_SUBOBJECT=0x120, HUD_RESOURCE_COUNT=36 };
/* r2 constant-pool floats (values read with tools/port_peek.py) */
#define POOL_ZERO_A (GUEST_R2-0x4790) /* f32 0.0: request position start */
#define POOL_TARGET_LIFT (GUEST_R2-0x43B8) /* f32 10.0: vertical offset added to a figure's target point */
#define POOL_ZERO_B (GUEST_R2-0x3E44) /* f32 0.0: HUD transform reset value */
#define POOL_MINUS_ONE (GUEST_R2-0x3E08) /* f32 -1.0 */
#define POOL_HUD_SCALE (GUEST_R2-0x3E00) /* f32 0.993: HUD scale used when state 0x16 */
#define POOL_FADE_STEP (GUEST_R2-0x3B30) /* f32 0.38: fade-in increment per call */
#define POOL_FADE_MAX (GUEST_R2-0x3B3C) /* f32 1.0: fade-in target opacity */
/* small-data globals (SD5B(off) = 0x80581F20 + off) */
#define G_MODTEX_OWNER SD5B(-0x4488) /* global owner pointer of the card-mod texture object */
#define G_MODTEX_CACHE SD5B(-0x4490) /* pointer to 0x50-entry cache of objects */
#define G_MODTEX_TABLE_B SD5B(-0x448C) /* shared array released by FreeTables */
#define G_MODTEX_TABLE_A SD5B(-0x4494) /* shared array released by FreeTables */
#define G_HUD_INIT_FLAGS SD5B(-0x6C78) /* value copied into the HUD flags field (+0xD8) */
#define G_SCREEN_LAYER SD5B(-0x4078) /* global screen-layer parent object */
enum { FIG_POS=0x174 /* figure: position vec3 */, MT_WORK_BIG=0x120 /* TCardModTex: 0x1600-byte work area */, MT_WORK_SMALL=0x124 /* TCardModTex: 0x200-byte work area */, BCLIENT_OWNER_ID=0x1C /* battle client: u16 owner / player id sent in packets */, LAYBATTLE_LIST_B=0x90 /* TCAeLayBattle0: second effect pointer list */, CARDDETAIL_FADE=0xCC /* TCardDetailPage: f32 fade-in opacity */ };
enum { BATTLE_SLOT_TABLE=0x1C /* array of per-slot record pointers */ };
/* Request object fields (REQUEST_VTABLE=8 above) and the action record fields they copy. */
enum { REQ_LINK=0x1C /* cleared on construction */, REQ_ACTION_VALUE=0x20 /* copied from the active record */, REQ_POS_VALUE=0x24, REQ_POS_X=0x28, REQ_POS_Y=0x2C, REQ_POS_Z=0x30, REQ_POS_COPY=0x34 /* Vec3 copy of the position */ };
enum { ACTREC_VALUE_A=0x6C, ACTREC_VALUE_B=0x70, ACTREC_VALUE_C=0x74 };
/* Field-object target record fields checked by SubCmd_ValidateFieldObjTarget_Thunk8. */
enum { FOBJ_SIDE=4, FOBJ_TYPE=8, FOBJ_POSITION=0xC };
/* Battle packet stack layout of AllocSeqIdAndCopy (sp-relative). */
enum { STK_PACKET=8, STK_PKT_SEQ=0x10, STK_PKT_SLOT=0x18, STK_PKT_ARG_A=0x1A, STK_PKT_ARG_B=0x1C, STK_PKT_PAYLOAD=0x20 };
/* TCardAIAnalysis fields. */
enum { AIA_BOARD_SIM=0xC00 /* board simulation, released on destroy */, AIA_RULER=0x2DC /* embedded ruler object */ };
/* TCAeLayBattle0 (HUD frame) fields. */
enum { HUD_OWN_VTABLE=0x88, HUD_STATE=0x38, HUD_FLAGS=0xD8, HUD_ALPHA=0xDC, HUD_ALPHA2=0xE0 };
static void set_fpr_single(CPUState* c,unsigned r,f64 v){c->fpr[r]=(f64)(f32)v;c->ps1[r]=c->fpr[r];}
static void store_fpr_f32(CPUState* c,u32 a,unsigned r){g_w32(c,a,lf_f32bits((f32)c->fpr[r]));}
static void destroy5b(CPUState* c,u32 offset,u32 vt,u32 base,u32 release){
    u32 obj=c->gpr[3],flag=c->gpr[4];
    if(obj){g_w32(c,obj+offset,vt);guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,release,obj);}c->gpr[3]=obj;
}

/** 801883D8 PSO3_Table_Sort3Ascending (34): map r3 direction to three priorities at r4 and sort signed values. */
void port_Table_Sort3Ascending(CPUState* ctx){
    u32 direction=ctx->gpr[3],out=ctx->gpr[4];guest_call(ctx,PSO3_Vec2_ClampCheck,direction);u32 sector=guest_call(ctx,PSO3_Angle_GetSector8,direction);guest_call(ctx,PSO3_Table_MapTriple,sector,out);
    for(u32 pass=0;pass<2;pass++)for(u32 j=2;j>pass;j--){u32 at=out+j*4;s32 a=g_s32(ctx,at),b=g_s32(ctx,at-4);if(a<b){g_w32(ctx,at-4,(u32)a);g_w32(ctx,at,(u32)b);}}
    ctx->gpr[3]=4;
}
/** 801D6C94 PSO3_TFieldItemRendererA_Dtor (22): destroy r3 renderer; positive r4 frees the allocation. */
void port_TFieldItemRendererA_Dtor(CPUState* ctx){destroy5b(ctx,OBJECT_VTABLE,G_TFIELDITEMRENDERERA_VTABLE,PSO3_TObject_Dtor,PSO3_Heap_Free);}
/** 801D6F54 PSO3_TFieldItemRendererB_Dtor (22): destroy r3 alternate renderer with optional freeing. */
void port_TFieldItemRendererB_Dtor(CPUState* ctx){destroy5b(ctx,OBJECT_VTABLE,G_TFIELDITEMRENDERERB_VTABLE,PSO3_TObject_Dtor,PSO3_Heap_Free);}
/** 801DA890 PSO3_SubCmd_ValidateFieldObjTarget_Thunk8 (31): validate target, side0/1, signed type<=18 and position. */
void port_SubCmd_ValidateFieldObjTarget_Thunk8(CPUState* ctx){
    u32 record=ctx->gpr[3];if(!guest_call(ctx,PSO3_SubCmd_ValidateFieldObjTarget,record)){ctx->gpr[3]=0;return;}
    s32 side=g_s16(ctx,record+FOBJ_SIDE);if(side<0||side>=2||g_s16(ctx,record+FOBJ_TYPE)>0x12){ctx->gpr[3]=0;return;}
    ctx->gpr[3]=!guest_call(ctx,PSO3_Vec3_AnyComponentBad,record+FOBJ_POSITION);
}
/** 801F0818 PSO3_ActionList_GetActiveRecord_Thunk2 (19): allocate a24-byte-hex request owned by r3. */
void port_ActionList_GetActiveRecord_Thunk2(CPUState* ctx){u32 owner=ctx->gpr[3],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0x24);if(obj)obj=guest_call(ctx,PSO3_ActionList_GetActiveRecord_Thunk,obj,owner);ctx->gpr[3]=obj;}
/** 801F0AD4 PSO3_ActionList_GetActiveRecord_Thunk (23): construct request and capture active action field6C. */
void port_ActionList_GetActiveRecord_Thunk(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Create);g_w32(ctx,obj+REQUEST_VTABLE,G_TDIRECTIONSELECT_VTABLE);g_w32(ctx,obj+REQ_LINK,0);u32 record=guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,obj);g_w32(ctx,obj+REQ_ACTION_VALUE,g_u32(ctx,record+ACTREC_VALUE_A));ctx->gpr[3]=obj;
}
/** 801F0EDC PSO3_ActionList_GetActiveRecordPosForA (18): allocate and construct a40-byte-hex position request. */
void port_ActionList_GetActiveRecordPosForA(CPUState* ctx){u32 owner=ctx->gpr[3],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0x40);if(obj)obj=guest_call(ctx,PSO3_ActionList_GetActiveRecordPos,obj,owner);ctx->gpr[3]=obj;}
/** 801F1690 PSO3_TMapGrid16_Dtor (22): destroy r3 request, optionally freeing its system allocation. */
void port_TMapGrid16_Dtor(CPUState* ctx){destroy5b(ctx,REQUEST_VTABLE,G_TMAPGRID16_VTABLE,PSO3_TCardRequestBase_Dtor,PSO3_SysFree_8002C634);}
/** 801F16E8 PSO3_ActionList_GetActiveRecordPos (34): capture active action fields70/74 and initialize two positions. */
void port_ActionList_GetActiveRecordPos(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_OwnedTask_Create);g_w32(ctx,obj+REQUEST_VTABLE,G_TMAPGRID16_VTABLE);g_w32(ctx,obj+REQ_LINK,0);
    u32 record=guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,obj);g_w32(ctx,obj+REQ_ACTION_VALUE,g_u32(ctx,record+ACTREC_VALUE_B));record=guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,obj);
    set_fpr_single(ctx,0,g_f32(ctx,POOL_ZERO_A));g_w32(ctx,obj+REQ_POS_VALUE,g_u32(ctx,record+ACTREC_VALUE_C));store_fpr_f32(ctx,obj+REQ_POS_X,0);store_fpr_f32(ctx,obj+REQ_POS_Y,0);store_fpr_f32(ctx,obj+REQ_POS_Z,0);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+REQ_POS_COPY,obj+REQ_POS_X);ctx->gpr[3]=obj;
}
/** 8020E6D8 PSO3_CFigure_GetTargetPoint (37): copy r3 figure's target point to optional r4 and add vertical offset. */
void port_CFigure_GetTargetPoint(CPUState* ctx){
    u32 obj=ctx->gpr[3],out=ctx->gpr[4];if(out){guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,out,obj+FIG_POS);set_fpr_single(ctx,1,g_f32(ctx,out+4));set_fpr_single(ctx,0,g_f32(ctx,POOL_TARGET_LIFT));set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);store_fpr_f32(ctx,out+4,0);}
}
/** 802273D0 PSO3_TCardModTex_Dtor (34): release texture arrays/cache, clear global owner and destroy r3 object. */
void port_TCardModTex_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+OBJECT_VTABLE,VTABLE_TCardModTex);guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,obj+MT_WORK_BIG));guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,obj+MT_WORK_SMALL));guest_call(ctx,PSO3_TCardModTex_FreeTables);if(g_u32(ctx,G_MODTEX_OWNER)==obj)g_w32(ctx,G_MODTEX_OWNER,0);guest_call(ctx,PSO3_Object_ProcessTime);guest_call(ctx,PSO3_TObject_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);}ctx->gpr[3]=obj;
}
/** 80227700 PSO3_TCardModTex_FreeTables (47): destroy eighty cached objects and release three shared arrays. */
void port_TCardModTex_FreeTables(CPUState* ctx){
    if(g_u32(ctx,G_MODTEX_CACHE)){
        for(u32 i=0;i<0x50;i++){u32 obj=g_u32(ctx,g_u32(ctx,G_MODTEX_CACHE)+i*4);ctx->gpr[3]=obj;if(obj){guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+OBJECT_VTABLE)+8),obj,1);g_w32(ctx,g_u32(ctx,G_MODTEX_CACHE)+i*4,0);}}
        guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,G_MODTEX_CACHE));g_w32(ctx,G_MODTEX_CACHE,0);
    }
    u32 table=g_u32(ctx,G_MODTEX_TABLE_B);ctx->gpr[3]=table;if(table){guest_call(ctx,PSO3_OperatorDelete_800A546C,table);g_w32(ctx,G_MODTEX_TABLE_B,0);}
    table=g_u32(ctx,G_MODTEX_TABLE_A);ctx->gpr[3]=table;if(table){guest_call(ctx,PSO3_OperatorDelete_800A546C,table);g_w32(ctx,G_MODTEX_TABLE_A,0);}
}
/** 8022CAF8 PSO3_Battle_AllocSeqIdAndCopy (29): send owner/r4/r5 and four-byte r6 payload; return sequence ID. */
void port_Battle_AllocSeqIdAndCopy(CPUState* ctx){
    u32 obj=ctx->gpr[3],a=ctx->gpr[4],b=ctx->gpr[5],payload=ctx->gpr[6],sp=port_frame_enter(ctx,0x40);
    guest_call(ctx,PSO3_Stub_Nop_AC,obj);guest_call(ctx,PSO3_Packet_Init_Thunk,sp+STK_PACKET);u32 seq=guest_call(ctx,PSO3_Battle_AllocSeqId4430);g_w32(ctx,sp+STK_PKT_SEQ,seq);g_w16(ctx,sp+STK_PKT_SLOT,g_u16(ctx,obj+BCLIENT_OWNER_ID));g_w16(ctx,sp+STK_PKT_ARG_A,a);g_w16(ctx,sp+STK_PKT_ARG_B,b);guest_call(ctx,PSO3_Copy4Bytes_8022F170,sp+STK_PKT_PAYLOAD,payload);guest_call(ctx,PSO3_ByteSwap16At2And16Alt11_Send,sp+STK_PACKET);ctx->gpr[3]=seq;port_frame_leave(ctx,0x40);
}
/** 80257754 PSO3_Battle_IsPlayerSlotLive_ThunkB (29): spend r5 points from r4 live slot's signed byte3 if sufficient. */
void port_Battle_IsPlayerSlotLive_ThunkB(CPUState* ctx){
    u32 obj=ctx->gpr[3],slot=ctx->gpr[4],cost=ctx->gpr[5];if(!guest_call(ctx,PSO3_Battle_IsPlayerSlotLive,obj,slot)){ctx->gpr[3]=0;return;}
    u32 record=g_u32(ctx,obj+BATTLE_SLOT_TABLE+(u32)(s32)(s16)slot*4),remaining=(u32)g_s8(ctx,record+3)-cost;
    if((s32)remaining<0)ctx->gpr[3]=0;else {g_w8(ctx,record+3,remaining);ctx->gpr[3]=1;}
}
/** 8025B1D4 PSO3_TCardAI_Dtor (22): destroy r3 AI object and optionally free it. */
void port_TCardAI_Dtor(CPUState* ctx){destroy5b(ctx,OBJECT_VTABLE,G_AIB4_VTABLE_PLANNER,PSO3_TObject_Dtor,PSO3_Heap_Free);}
/** 8025FC2C PSO3_TCardAIAnalysis_Dtor (33): release board simulation/embedded ruler, then destroy AI base. */
void port_TCardAIAnalysis_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+OBJECT_VTABLE,G_CTX_VTABLE);u32 board=g_u32(ctx,obj+AIA_BOARD_SIM);if(board){guest_call(ctx,PSO3_AI_BoardSim_Release,board,1);g_w32(ctx,obj+AIA_BOARD_SIM,0);}guest_call(ctx,PSO3_SysFreeAndFree,obj+AIA_RULER,0xFFFFFFFF);guest_call(ctx,PSO3_TCardAI_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);}ctx->gpr[3]=obj;
}
/** 80264228 PSO3_TCAeLayBattle0_Dtor (18): release HUD subobject resources, optionally free its allocation. */
void port_TCAeLayBattle0_Dtor(CPUState* ctx){u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){guest_call(ctx,PSO3_TCAeLayBattle0_ReleaseAll_8026417C,obj);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}ctx->gpr[3]=obj;}
/** 80264270 PSO3_TCAeLayBattle0_Init (20): clear two36-entry HUD resource arrays and initial transform fields. */
void port_TCAeLayBattle0_Init(CPUState* ctx){
    u32 obj=ctx->gpr[3];for(u32 i=0;i<HUD_RESOURCE_COUNT;i++){g_w32(ctx,obj+i*4,0);g_w32(ctx,obj+LAYBATTLE_LIST_B+i*4,0);}set_fpr_single(ctx,0,g_f32(ctx,POOL_ZERO_B));g_w32(ctx,obj+HUD_SUBOBJECT,0);
    static const u32 offsets[]={0x130,0x124,0x134,0x128,0x138,0x12C};for(unsigned i=0;i<6;i++)store_fpr_f32(ctx,obj+offsets[i],0);
}
/** 80265F50 PSO3_TCAeLayBattle0_Create (20): allocate HUD frame with r3 owner and r4 configuration. */
void port_TCAeLayBattle0_Create(CPUState* ctx){u32 owner=ctx->gpr[3],config=ctx->gpr[4],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0x274);if(obj)obj=guest_call(ctx,PSO3_TCAeLayBattle0_Ctor,obj,owner,config);ctx->gpr[3]=obj;}
/** 80267A5C PSO3_TCAeLayBattle0_DtorFrame (26): release HUD member/frame and optionally free r3 allocation. */
void port_TCAeLayBattle0_DtorFrame(CPUState* ctx){u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+HUD_OWN_VTABLE,G_TCAELAYBATTLE0_VTABLE);guest_call(ctx,PSO3_TCAeLayBattle0_Dtor,obj+HUD_SUBOBJECT,0xFFFFFFFF);guest_call(ctx,PSO3_TCAeFrm_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}ctx->gpr[3]=obj;}
/** 80267AC4 PSO3_TCAeLayBattle0_Ctor (57): construct battle HUD, initial transforms and action-dependent visibility. */
void port_TCAeLayBattle0_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3],owner=ctx->gpr[4];guest_call(ctx,PSO3_TCAeFrm_Ctor);g_w32(ctx,obj+HUD_OWN_VTABLE,G_TCAELAYBATTLE0_VTABLE);guest_call(ctx,PSO3_TCAeLayBattle0_Init,obj+HUD_SUBOBJECT);guest_call(ctx,PSO3_TCFrameItem_SetClassName,obj,obj,G_STR_TCAE_LAY_BATTLE0);
    set_fpr_single(ctx,1,g_f32(ctx,POOL_MINUS_ONE));set_fpr_single(ctx,0,g_f32(ctx,POOL_ZERO_B));g_w32(ctx,obj+HUD_FLAGS,0);store_fpr_f32(ctx,obj+HUD_ALPHA,1);store_fpr_f32(ctx,obj+HUD_ALPHA2,1);g_w32(ctx,obj+0xE8,0);store_fpr_f32(ctx,obj+0xF4,0);store_fpr_f32(ctx,obj+0xF0,0);
    static const u32 zeros[]={0x108,0xEC,0x10C,0x114,0x118,0x11C,0x110};for(unsigned i=0;i<7;i++)g_w32(ctx,obj+zeros[i],0);
    u32 pool=guest_call(ctx,PSO3_Obj_GetSub20_801DEA0C,owner);if(guest_call(ctx,PSO3_ActionPool_CheckFirstState,pool)){if(g_u32(ctx,obj+HUD_STATE)>=0x19)g_w32(ctx,obj+HUD_FLAGS,g_u32(ctx,G_HUD_INIT_FLAGS));g_w32(ctx,obj+0x110,1);}
    if(g_u32(ctx,obj+HUD_STATE)==0x16){set_fpr_single(ctx,0,g_f32(ctx,POOL_HUD_SCALE));store_fpr_f32(ctx,obj+0x64,0);store_fpr_f32(ctx,obj+0x48,0);}ctx->gpr[3]=obj;
}
/** 80269C98 PSO3_Map_CpuGroupIndex (40): map r3 player to its CPU-only group index, otherwise-1. */
void port_Map_CpuGroupIndex(CPUState* ctx){
    s32 player=(s32)ctx->gpr[3];if(player<0||player>=4){ctx->gpr[3]=0xFFFFFFFF;return;}s32 slot=(s32)guest_call(ctx,PSO3_TCCRuleSelectMenu_IsDeckCheckEnabledViaThunk,(u32)player);const u32 map=G_GAME_STATE;
    if(guest_call(ctx,PSO3_Map_GetSlotType,map,(u32)slot)!=3){ctx->gpr[3]=0xFFFFFFFF;return;}u32 count=0;for(s32 i=0;i<slot;i++)if(guest_call(ctx,PSO3_Map_GetSlotType,map,(u32)i)==3)count++;ctx->gpr[3]=count;
}
/* TCardRulerStat fields (named in readability round 3). */
enum {
    RULERSTAT_SNAPSHOT = 0xE50,   /* ptr: snapshot made for the AI's current action */
};

/** 8026E060 PSO3_TCardRulerStat_CreateAndSnapshot_Thunk (14): create a snapshot for r3 AI's current action. */
void port_TCardRulerStat_CreateAndSnapshot_Thunk(CPUState* ctx){u32 obj=ctx->gpr[3],action=guest_call(ctx,PSO3_ActionList_FindActive_Thunk2,obj);g_w32(ctx,obj+RULERSTAT_SNAPSHOT,guest_call(ctx,PSO3_TCardRulerStat_CreateAndSnapshot,action,0));}
/** 80289B24 PSO3_BattlePrep_CheckStartableThunk (21): update Decide entry8 using the battle's readiness. */
void port_BattlePrep_CheckStartableThunk(CPUState* ctx){u32 obj=ctx->gpr[3];if(!guest_call(ctx,PSO3_BattlePrep_CheckStartable,obj))guest_call(ctx,PSO3_TWindow_Entry_IsSelectableA,obj,8,(u32)(s32)-0x7F80);else guest_call(ctx,PSO3_TWindow_Entry_IsSelectableB,obj,8);}
/** 80290CE0 PSO3_TCardDetailPage_State5_FadeInPage (18): advance fade and enter page state2 after reaching opacity. */
void port_TCardDetailPage_State5_FadeInPage(CPUState* ctx){u32 obj=ctx->gpr[3];set_fpr_single(ctx,1,g_f32(ctx,POOL_FADE_STEP));set_fpr_single(ctx,0,g_f32(ctx,POOL_FADE_MAX));set_fpr_single(ctx,2,g_f32(ctx,obj+CARDDETAIL_FADE));set_fpr_single(ctx,1,ctx->fpr[2]+ctx->fpr[1]);store_fpr_f32(ctx,obj+CARDDETAIL_FADE,1);set_fpr_single(ctx,1,g_f32(ctx,obj+CARDDETAIL_FADE));if(!(ctx->fpr[1]<=ctx->fpr[0])){store_fpr_f32(ctx,obj+CARDDETAIL_FADE,0);guest_call(ctx,PSO3_TCardDetailPage_Set_EC,obj,2);}}
/** 802B95DC PSO3_Field28_Bit1_Thunk6 (16): return whether r3's child64 is alive. */
void port_Field28_Bit1_Thunk6(CPUState* ctx){u32 child=g_u32(ctx,ctx->gpr[3]+0x64);ctx->gpr[3]=child&&guest_call(ctx,PSO3_Field28_Bit1_8024F884,child)?1:0;}
/** 802C7480 PSO3_Eff2DScreenLayer_Create (32): allocate global screen-layer parent once, returning0 if it exists. */
void port_Eff2DScreenLayer_Create(CPUState* ctx){u32 owner=ctx->gpr[3];if(g_u32(ctx,G_SCREEN_LAYER)){ctx->gpr[3]=0;return;}u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x1C);if(obj)obj=guest_call(ctx,PSO3_TObject_Ctor_80134A60,obj,owner);g_w32(ctx,G_SCREEN_LAYER,obj);ctx->gpr[3]=obj;}
/** 802F3F54 PSO3_Field28_Bit1_Thunk (24): return live layer's r4-indexed3C-byte entry, or0. */
void port_Field28_Bit1_Thunk(CPUState* ctx){u32 obj=ctx->gpr[3],index=ctx->gpr[4];if(!guest_call(ctx,PSO3_Field28_Bit1_8024F884,obj)){ctx->gpr[3]=0;return;}u32 data=g_u32(ctx,g_u32(ctx,obj+0x20)+4);ctx->gpr[3]=data?data+index*0x3C:0;}
/** 802F8350 PSO3_Field20_IsZero_Thunk (18): return whether child20 exists and is not in its zero-field state. */
void port_Field20_IsZero_Thunk(CPUState* ctx){u32 child=g_u32(ctx,ctx->gpr[3]+0x20);ctx->gpr[3]=child&&!guest_call(ctx,PSO3_Field20_IsZero,child)?1:0;}
/* TCCAeOptionBack fields (named in readability round 3). */
enum {
    OPTBACK_AE_PACKAGE = 0x1C,   /* -> AE package (0x5C bytes) created by TryCreateLayers */
};

/** 802F8398 PSO3_Field28_Bit1_Thunk5 (16): return whether child1C exists and is alive. */
void port_Field28_Bit1_Thunk5(CPUState* ctx){u32 child=g_u32(ctx,ctx->gpr[3]+OPTBACK_AE_PACKAGE);ctx->gpr[3]=child&&guest_call(ctx,PSO3_Field28_Bit1_8024F884,child)?1:0;}
