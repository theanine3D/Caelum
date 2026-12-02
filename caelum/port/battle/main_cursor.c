/* Battle batch10: battle setup, rewards, card records and supporting UI.
 * One PAL execution path for every supported source disc. */
#include "port.h"
#include "leafops.h"
static void set_fpr(CPUState* ctx,float value){ctx->fpr[1]=value;ctx->ps1[1]=value;}
static void store_float10(CPUState* ctx,u32 address,float value){g_w32(ctx,address,lf_f32bits(value));}

/* ---- names (object stays byte-identical; see caelum/port/README.md "Names") ---- */
#define CARDMODE_CURRENT_SD       (-0x43E7)        /* r13 s8: current card mode, -1 = none */
#define CARDMODE_TABLE            G_CARDMODE_TABLE      /* 8-byte entries {?, leave callback} per mode */
#define CARDMODE_NONE             0xFF
#define MAPBIN_SCRATCH_PATH       G_MAPBIN_SCRATCH_PATH      /* sprintf output buffer for the default map-bin path */
#define PREDICE_POS_Y_POOL        0x36A0           /* r2-x: f32 185.0 */
#define PREDICE_POS_X_POOL        0x369C           /* r2-x: f32 0.0 */
#define FCM_POS_Y_POOL            0x3CD4           /* r2-x: f32 0.0 */
#define FCM_SCALE_POOL            0x3CCC           /* r2-x: f32 1.0 */
#define POSTBATTLE_LIGHT_SCALE    0x3988           /* r2-x: f32 -1.0 */
#define RULEWIDGET_SLOT_SD        (-0x4268)        /* r13: the rule-slot widget handle */
#define RULEWIDGET_Y_POOL         0x3B90           /* r2-x: f32 605.0 */
#define RULEWIDGET_PRIORITY_POOL  0x3B8C           /* r2-x: f32 31100.0 */
#define ACTIONPOOL_OWNER_SD       (-0x44A4)        /* r13: global owner = the live action pool */
#define BATTLEMODEL_HANDLE_SD     (-0x4910)        /* r13: common battle model */
#define BATTLEMODEL_TEXTURES_SD   (-0x490C)        /* r13: its texture list */
#define BATTLEMODEL_BUFFERS_SD    (-0x4908)        /* r13: its 0x8C buffers object */
#define GUIDEBTN_SINGLETON_SD     (-0x4B54)        /* r13: the one guide button */
#define CARDBATTLE_FLAGS_SD       (-0x55EC)        /* r13: global flags, bit 0 = card battle active */
#define PENDING_TRANSITION_SD     (-0x5950)        /* r13: pending battle-transition window */
#define BATTLEMODEL_BIN_ALLOC     0x444            /* size of one TBinModel */
#define TCODE_LOCAL_SPECIAL       2                /* technique type (id >> 16) with a local effect model */
#define CURSOR_ACTION            0x60              /* TMainCursor: embedded action record */
#define ACTION_REC_SIZE          0x15C             /* ActionPool record stride */
#define ACTION_REC_COUNT         0x80
enum {
    /* TAeViewCardImage children */
    CARDIMG_CHILD0 = 0x20, CARDIMG_CHILD_LAST = 0x2C,
    /* animated bar (AnimBar_SetTarget) */
    ANIMBAR_VALUE_A = 0x28, ANIMBAR_VALUE_B = 0x30, ANIMBAR_MAX = 0x34,
    ANIMBAR_PREV = 0x3C, ANIMBAR_SCALED = 0x40, ANIMBAR_STEP = 0x44, ANIMBAR_TARGET = 0x48,
    /* stack slots of AnimBar_SetTarget: two int->double conversion scratch words */
    STK_CVT_TARGET_HI = 8, STK_CVT_TARGET_LO = 0xC, STK_CVT_MAX_HI = 0x10, STK_CVT_MAX_LO = 0x14,
    /* stack slots of TAeLayer_SetCardSprite */
    STK_TEXT_PTR = 8, STK_TEXT_ARG = 0xC,
    /* guild-card record copy */
    GCREC_FIRST_CARD = 0x114, GCREC_LAST_CARD = 0xD68, GCREC_CARD_STRIDE = 0x41C,
    /* WinScroll_CreateWithSysAlloc: window fields */
    WINDOW_ROWCOUNT = 0x20, WINDOW_FLAGS = 0x30, WINDOW_SCROLL = 0x7C, WINDOW_FLAG_SCROLL = 0x40,
    /* TObjPlayer */
    PLAYER_LOCKON_TARGET = 0x424, PLAYER_ACTION_ID = 0x94,
    /* ActionPool */
    ACTIONPOOL_RECORDS = 0x24,
    ACTPOOL_VTABLE = 0x2C,
    AQ_STEP = 0x0, AQ_DELAY = 0x4, AQ_STEPS_DONE = 0x8, AQ_WINDOWS = 0xC, AQ_PENDING = 0x10, AQ_FIELD_14 = 0x14,
    AQ_SUBSTEPS = 0x18, AQ_NEXT_STEP = 0x1C, AQ_FIELD_20 = 0x20, AQ_COUNT = 0x28,
    AQ_LIST_COUNT = 0x3120, AQ_LIST_AUTO = 0x3124, AQ_EXEC_CTX = 0x312C, AQ_SPARE_REC = 0x3190, AQ_SPARE_TIMER = 0x32EC,
    /* object base: vtable pointer */
    OBJ_VTABLE = 0x18,
    /* TCAeLayPreDice(Unique) */
    PREDICE_VTABLE_SUB = 0x88, LAYER_STATE = 0x4C, LAYER_STATE_WAIT = 0x3D,
    PREDICE_SCALE_X = 0x40, PREDICE_SCALE_Y = 0x44, PREDICE_COLOR_A = 0x54, PREDICE_COLOR_B = 0x58,
    PREDICE_SCALE_X2 = 0x5C, PREDICE_SCALE_Y2 = 0x60, PREDICE_SLOT = 0xD8,
    /* TObj_FloatingCardMaterial */
    FLOATCARD_POS = 0x90, FLOATCARD_POS_SRC = 0xA0, FLOATCARD_ANIM_TIME = 0xA4, FLOATCARD_STEP_COUNT = 0xA8,
    FLOATCARD_SCALE_X = 0xAC, FLOATCARD_SCALE_Y = 0xB0, FLOATCARD_SCALE_Z = 0xB4, FLOATCARD_STATE = 0xCC,
    /* scenario */
    SCENARIO_VALUE_ALT3 = 0x7C, SCENARIO_DAT_DESC = 0x84,
    /* TAdScrollWinGC */
    ADSCROLL_MODE = 0x4C,
    /* online session record (time server) */
    SESS_START_TIME = 0x2114, SESS_EXPIRE_TIME = 0x211C,
    /* live card list */
    LCL_MODE = 0x40, LIST_VIEW = 0x1900
};

/** 80230500 PSO3_CardMode_LeaveCurrent (43 instructions).
 * No arguments: leave current card mode, run reverse cleanup, stop movie. No result. */
void port_CardMode_LeaveCurrent(CPUState* ctx){
    /* table of per-mode leave callbacks; mode -1 means no mode active */
    const u32 table=CARDMODE_TABLE;
    s32 mode=g_s8(ctx,SMALL_DATA(CARDMODE_CURRENT_SD));
    if(mode>=0){
        /* run the mode's own leave callback first */
        u32 entry=table+(u32)mode*8,callback=g_u32(ctx,entry+4);
        if(callback)guest_call(ctx,callback,entry,(u32)mode);
        /* then clear the mode's init table (modes 0x1B and 0x18 have their own) */
        mode=g_s8(ctx,SMALL_DATA(CARDMODE_CURRENT_SD));
        u32 offset=mode==0x1B?0x130:mode==0x18?0x150:0xE0;
        u32 size=mode==0x1B?0x20:mode==0x18?0x18:0x50;
        guest_call(ctx,PSO3_InitTable_RunReverse,table+offset,size);
        g_w8(ctx,SMALL_DATA(CARDMODE_CURRENT_SD),CARDMODE_NONE);
    }
    guest_call(ctx,PSO3_Movie_StopAndEndFrame);
}

/** 8012F400 PSO3_CardModule_ToolRandom_Start (43 instructions).
 * No arguments: load random-item data and allocate one pool, or four for split screen. No result. */
void port_CardModule_ToolRandom_Start(CPUState* ctx){
    g_w32(ctx,G_TOOL_RANDOM_FILE,guest_call(ctx,PSO3_FileEntry_Create,G_STR_TOOL_RANDOM_REL));
    for(u32 i=0;i<4;i++)g_w32(ctx,G_TOOL_RANDOM_INSTANCES+4*i,0);
    u32 count=guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)==1?4:1;
    for(u32 i=0;i<count;i++)g_w32(ctx,G_TOOL_RANDOM_INSTANCES+4*i,guest_call(ctx,PSO3_OperatorNew_800A5494,0x168));
    g_w32(ctx,SMALL_DATA(-20820),0);
}

/** 80126460 PSO3_CardModule_ArmorRandom_Start (44 instructions).
 * No arguments: load random-item data and allocate one pool, or four for split screen. No result. */
void port_CardModule_ArmorRandom_Start(CPUState* ctx){
    g_w32(ctx,G_ARMOR_RANDOM_FILE,guest_call(ctx,PSO3_FileEntry_Create,G_STR_ARMOR_RANDOM_REL));
    for(u32 i=0;i<4;i++)g_w32(ctx,G_ARMOR_RANDOM_INSTANCES+4*i,0);
    u32 count=guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)==1?4:1;
    for(u32 i=0;i<count;i++)g_w32(ctx,G_ARMOR_RANDOM_INSTANCES+4*i,guest_call(ctx,PSO3_OperatorNew_800A5494,0x1A4));
    g_w32(ctx,SMALL_DATA(-20996),0);
}

/** 802CBBD8 PSO3_Scenario_HasMapBinForScene (45 instructions).
 * No arguments: return whether the active battle scene has a scenario map-bin filename. */
void port_Scenario_HasMapBinForScene(CPUState* ctx){
    if(!guest_call(ctx,PSO3_Battle_Is440cEq2)){ctx->gpr[3]=0;return;}
    u32 scenario=guest_call(ctx,PSO3_Scenario_GetCurrent),scene=guest_call(ctx,PSO3_Scene_GetCurrentId_802304C4),path=0;
    if(scene==0x1C||scene==0x15)path=guest_call(ctx,PSO3_MapData_BuildBinFilename,0);
    else if(scene==0x16)path=guest_call(ctx,PSO3_MapData_BuildBinFilename,g_u32(ctx,scenario+SCENARIO_VALUE_ALT3)?0:1);
    ctx->gpr[3]=path!=0;
}

/** 802CBB1C PSO3_Scenario_GetMapBinPath (47 instructions).
 * No arguments: return localized default map-bin path, or the scenario-owned path in story mode. */
void port_Scenario_GetMapBinPath(CPUState* ctx){
    if(!guest_call(ctx,PSO3_Battle_Is440cEq2)){
        u32 suffix=guest_call(ctx,PSO3_Lang_GetFileSuffix,5);
        u32 directory=guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)?G_STR_SCENARIO_BATTLE_ON_MAP_CITY_ON_BATTL_2420:G_STR_SCENARIO_BATTLE_OFF_MAP_CITY_OFF_BAT_2448;
        ctx->cr &= ~(1u<<25); /* Integer-only sprintf arguments (cr1eq). */
        guest_call(ctx,SDK_sprintf,MAPBIN_SCRATCH_PATH,G_STR_FMT_SSS,directory,suffix,G_STR_DOT_BIN);
        ctx->gpr[3]=MAPBIN_SCRATCH_PATH;
    }else{
        u32 scenario=guest_call(ctx,PSO3_Scenario_GetCurrent);
        u32 path=scenario?g_u32(ctx,scenario+SCENARIO_DAT_DESC):0;
        ctx->gpr[3]=path?guest_call(ctx,PSO3_Scenario_BuildLangBinPath,path):0;
    }
}

/** 802C017C PSO3_TCAeLayPreDiceUnique_Ctor (42 instructions).
 * Construct pre-dice layer r3, passing r4/r5 to its base. Return layer; initialize sprite/color fields. */
void port_TCAeLayPreDiceUnique_Ctor(CPUState* ctx){
    u32 layer=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor);
    g_w32(ctx,layer+PREDICE_VTABLE_SUB,G_VT_TCAELAYPREDICEUNIQUE);
    guest_call(ctx,PSO3_TCFrameItem_SetClassName,layer,layer,G_STR_TCAE_LAY_PRE_DICE_UNIQUE);
    guest_call(ctx,PSO3_TCAeFrm_SetHighlight,layer,0,0);
    if(g_u32(ctx,layer+LAYER_STATE)==LAYER_STATE_WAIT){
        /* f32 185.0 / 0.0: position written to both the frame and its twin fields */
        float y=g_f32(ctx,GUEST_R2-PREDICE_POS_Y_POOL),x=g_f32(ctx,GUEST_R2-PREDICE_POS_X_POOL);
        store_float10(ctx,layer+PREDICE_SCALE_Y,y);store_float10(ctx,layer+PREDICE_SCALE_Y2,y);
        store_float10(ctx,layer+PREDICE_SCALE_X,x);store_float10(ctx,layer+PREDICE_SCALE_X2,x);
        guest_call(ctx,PSO3_TCAeFrm_RebuildSprite_8021DFF4,layer,0x10);
    }
    g_w32(ctx,layer+PREDICE_COLOR_B,0xFFFFFF);g_w32(ctx,layer+PREDICE_COLOR_A,0xFFFFFF);
    g_w32(ctx,layer+PREDICE_SLOT,0);ctx->gpr[3]=layer;
}

/* TObj_FloatingCardMaterial fields (named in readability round 3). */
enum {
    FLOATCARD_TARGET_PTR = 0x9C,   /* pointer to the target position vec3 */
};

/** 80271190 PSO3_TObj_FloatingCardMaterial_Ctor (45 instructions).
 * Construct floating card material r3 with parent r4 and material r5. Return object. */
void port_TObj_FloatingCardMaterial_Ctor(CPUState* ctx){
    u32 object=ctx->gpr[3],material=ctx->gpr[5];
    guest_call(ctx,PSO3_TObjRootBase_Ctor);
    g_w32(ctx,object+OBJ_VTABLE,VTABLE_TObj_FloatingCardMaterial);g_w32(ctx,object,g_u32(ctx,G_CLASSNAME_TOBJ_FLOATINGCARDMATERIAL));
    guest_call(ctx,g_u32(ctx,g_u32(ctx,object+OBJ_VTABLE)+0x1C),object,material);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+FLOATCARD_POS,G_FLOATINGCARD_POS_INIT_VEC3);
    g_w32(ctx,object+FLOATCARD_POS_SRC,G_FLOATINGCARD_POS_INIT_VEC3);g_w32(ctx,object+FLOATCARD_TARGET_PTR,G_FLOATINGCARD_TARGET_VEC3);
    g_w32(ctx,object+FLOATCARD_STATE,0);store_float10(ctx,object+FLOATCARD_ANIM_TIME,g_f32(ctx,GUEST_R2-FCM_POS_Y_POOL));
    g_w32(ctx,object+FLOATCARD_STEP_COUNT,0);
    float scale=g_f32(ctx,GUEST_R2-FCM_SCALE_POOL);
    store_float10(ctx,object+FLOATCARD_SCALE_Z,scale);store_float10(ctx,object+FLOATCARD_SCALE_Y,scale);store_float10(ctx,object+FLOATCARD_SCALE_X,scale);
    g_w32(ctx,object+0xC8,0xFFFFFFFF);g_w32(ctx,object+0xC4,0);ctx->gpr[3]=object;
}

/** 80313454 PSO3_TAeViewCardImage_Dtor (47 instructions).
 * Destroy card-image view r3 and its four children; signed r4>0 frees storage. Return original object. */
void port_TAeViewCardImage_Dtor(CPUState* ctx){
    u32 object=ctx->gpr[3],deleting=ctx->gpr[4];
    if(object){
        g_w32(ctx,object+OBJ_VTABLE,VTABLE_TAeViewCardImage);
        /* free the four child views */
        for(u32 off=CARDIMG_CHILD0;off<=CARDIMG_CHILD_LAST;off+=4){u32 child=g_u32(ctx,object+off);if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,object+off,0);}}
        guest_call(ctx,PSO3_TObject_Dtor,object,0);
        if((s16)deleting>0)guest_call(ctx,PSO3_Heap_Free,object);
    }
    ctx->gpr[3]=object;
}

/** 8030D55C PSO3_CardReward_GetRankScore (42 instructions).
 * For player r3 return recorded team score, falling back to the win/loss display rating; invalid player returns0. */
void port_CardReward_GetRankScore(CPUState* ctx){
    u32 player=ctx->gpr[3];
    s32 choice=(s32)guest_call(ctx,PSO3_RuleMenu_GetPlayerChoice,player);
    if(choice<0){ctx->gpr[3]=0;return;}
    u32 stats=guest_call(ctx,PSO3_GetBattleStats,(u32)choice);
    if(!stats){ctx->gpr[3]=0;return;}
    u32 team=guest_call(ctx,PSO3_TCCAdBattleResult_Team_GetPlayerTeam,player);
    s32 score=g_s32(ctx,team?G_CARD_REWARD_SCORE_TEAM:G_CARD_REWARD_SCORE_SINGLE);
    if(score>=0){ctx->gpr[3]=(u32)score;return;}
    u32 battle=guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C);
    guest_call(ctx,battle?PSO3_WinRating_Get_Thunk:PSO3_LossRating_GetDisplay,stats);
}

/** 80306D90 PSO3_AnimBar_SetTarget (46 instructions).
 * Set animated bar r3 to target r4 at speed f1. No result; retain conversion scratch words and single rounding. */
void port_AnimBar_SetTarget(CPUState* ctx){
    u32 bar=ctx->gpr[3],target=ctx->gpr[4];float speed=(float)ctx->fpr[1];
    if(g_u32(ctx,bar+ANIMBAR_TARGET)==target)return;
    u32 sp=port_frame_enter(ctx,0x30);
    /* distance = |B - A| */
    set_fpr(ctx,(float)(g_f32(ctx,bar+ANIMBAR_VALUE_B)-g_f32(ctx,bar+ANIMBAR_VALUE_A)));
    guest_call(ctx,PSO3_fabsf_80013FE8);float distance=(float)ctx->fpr[1];
    /* int->double conversion scratch words (0x43300000 = high word of 2^52) */
    g_w32(ctx,sp+STK_CVT_TARGET_HI,0x43300000);g_w32(ctx,sp+STK_CVT_TARGET_LO,target^0x80000000);
    g_w32(ctx,sp+STK_CVT_MAX_LO,g_u32(ctx,bar+ANIMBAR_MAX)^0x80000000);g_w32(ctx,sp+STK_CVT_MAX_HI,0x43300000);
    float ratio=(float)((float)(s32)target/(float)g_s32(ctx,bar+ANIMBAR_MAX));
    store_float10(ctx,bar+ANIMBAR_SCALED,(float)(distance*ratio));
    float delta=(float)(g_f32(ctx,bar+ANIMBAR_SCALED)-g_f32(ctx,bar+ANIMBAR_PREV));
    store_float10(ctx,bar+ANIMBAR_STEP,(float)(speed*delta));g_w32(ctx,bar+ANIMBAR_TARGET,target);
    port_frame_leave(ctx,0x30);
}

/** 802CB15C PSO3_Card_RemoveByKindIfOwned (41 instructions).
 * No arguments: scan prerequisite card groups; remove their reward cards only if all prerequisites are owned. No result. */
void port_Card_RemoveByKindIfOwned(CPUState* ctx){
    for(u32 entry=G_CARD_REMOVE_KIND_PTR_TABLE;g_u32(ctx,entry);entry+=4){
        u32 list=g_u32(ctx,entry);int owned=1;
        while(g_s16(ctx,list)>0){
            if(!guest_call(ctx,PSO3_HasCard_ByKind,(u32)g_s16(ctx,list),2)){owned=0;break;}
            list+=2;
        }
        if(owned)for(list+=2;g_s16(ctx,list)>0;list+=2)
            guest_call(ctx,PSO3_Card_RemoveOrReturnByKind,(u32)g_s16(ctx,list),0,1);
    }
}

/* CardReward fields (named in readability round 3). */
enum {
    REWARDLIST_COUNT = 0x3C,   /* s32 number of s16 card ids in the slot list */
};

/** 802C1F78 PSO3_CardReward_GivePlayerCardIfDroppable (45 instructions).
 * Give owner r3 its active reward cards; clear output r4 and count r5, stop at first undroppable card. No result. */
void port_CardReward_GivePlayerCardIfDroppable(CPUState* ctx){
    u32 owner=ctx->gpr[3],output=ctx->gpr[4],count=ctx->gpr[5];
    g_w32(ctx,count,0);guest_call(ctx,SDK_memset,output,0,0x3C);
    u32 list=guest_call(ctx,PSO3_Table_FindActiveSlot,owner,g_u32(ctx,owner+0x16C));
    if(list)for(s32 i=0;i<g_s32(ctx,list+REWARDLIST_COUNT);i++){
        s32 card=g_s16(ctx,list+(u32)i*2);
        u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)card);
        if(!guest_call(ctx,PSO3_CardReward_IsCardDroppable,record))break;
        guest_call(ctx,PSO3_GetCard_GivePlayerCard,owner,(u32)card);
        u32 n=g_u32(ctx,count);g_w32(ctx,count,n+1);g_w16(ctx,output+2*n,(u32)card);
    }
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element / card object (ptr passed to LayoutElem_*) */
};

/** 802B8B94 PSO3_TAeLayer_SetCardSprite (42 instructions).
 * Initialize card sprite layer for owner r3, link its layout, fetch and attach title text. No result. */
void port_TAeLayer_SetCardSprite(CPUState* ctx){
    u32 owner=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);
    g_w32(ctx,owner+0xB8,0);g_w32(ctx,owner+0xBC,0xFFFFFFFF);
    u32 layer=guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,owner+0x64),0xD8,1);
    g_w32(ctx,owner+0x30,layer);guest_call(ctx,PSO3_CardObjFlags_Set80,layer+AELAYER_ELEM);
    layer=g_u32(ctx,owner+0x30);
    guest_call(ctx,PSO3_LayoutElem_SetKind4,g_u32(ctx,owner+0x2C)+AELAYER_ELEM,0x39,layer?layer+AELAYER_ELEM:0,0);
    guest_call(ctx,PSO3_AeLayer_GetElement10_8024FC64,g_u32(ctx,owner+0x68),0,sp+STK_TEXT_ARG,sp+STK_TEXT_PTR);
    guest_call(ctx,PSO3_LayoutElem_SetText_8024F038,g_u32(ctx,owner+0x30)+AELAYER_ELEM,0x161,sp+STK_TEXT_ARG,g_u32(ctx,sp+STK_TEXT_PTR));
    port_frame_leave(ctx,0x30);
}

/** 802A7308 PSO3_TPostBattleOutcome_State0_SetupLighting (45 instructions).
 * Set result-screen lighting for r3, then advance state to5. No result; trigonometric calls preserve order. */
void port_TPostBattleOutcome_State0_SetupLighting(CPUState* ctx){
    u32 outcome=ctx->gpr[3];guest_call(ctx,PSO3_Light_SetAreaLight,G_POSTBATTLE_AREA_LIGHT_PARAMS,4);
    /* light direction from angle units 0x1555 (elevation) and 0x9000 (heading) */
    guest_call(ctx,PSO3_Nj_Sin_80384780,0x1555);
    store_float10(ctx,G_GAME_LIGHT_DIR_Y,(float)(g_f32(ctx,GUEST_R2-POSTBATTLE_LIGHT_SCALE)*(float)ctx->fpr[1]));
    guest_call(ctx,PSO3_Nj_Cos_8038479C,0x1555);float elevation=(float)ctx->fpr[1];
    guest_call(ctx,PSO3_Nj_Sin_80384780,0x9000);store_float10(ctx,G_GAME_LIGHT_PARAMS,(float)(elevation*(float)ctx->fpr[1]));
    guest_call(ctx,PSO3_Nj_Cos_8038479C,0x9000);store_float10(ctx,G_GAME_LIGHT_DIR_Z,(float)(elevation*(float)ctx->fpr[1]));
    guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,outcome,5);
}

/** 802A0F48 PSO3_CardRegenTimer_Check (43 instructions).
 * Update next card-regeneration deadline of r3 when expired. No result; use original signed64 clock division. */
void port_CardRegenTimer_Check(CPUState* ctx){
    u32 owner=ctx->gpr[3];guest_call(ctx,SDK_OSGetTime);
    guest_call(ctx,SDK___div2i,ctx->gpr[3],ctx->gpr[4],0,g_u32(ctx,0x800000F8)>>2);
    u32 hi=ctx->gpr[3],lo=ctx->gpr[4];
    s64 now=(s64)(((u64)hi<<32)|lo);
    if(now>=(s64)g_s32(ctx,owner+SESS_EXPIRE_TIME)){
        u32 start=g_u32(ctx,owner+SESS_START_TIME);
        u64 elapsed=((u64)hi<<32)|lo;elapsed-=start;
        guest_call(ctx,SDK___div2i,(u32)(elapsed>>32),(u32)elapsed,0,0x127500);
        g_w32(ctx,owner+SESS_EXPIRE_TIME,start+(ctx->gpr[4]+1)*0x127500u);
    }
}

/* BattleEventPairs fields (named in readability round 3). */
enum {
    EVENT_PAIRS_B = 0x30,   /* second 0x28-byte pair array (copied to 0x804F2570) */
    EVENT_PAIR_A_VALUE = 0xA,   /* s16 value of pair (array at +8, entry+2), bounded to 100 */
    EVENT_PAIR_B_VALUE = 0x32,   /* s16 value of pair (array at +0x30, entry+2), bounded to 100 */
};

/** 802A0CD4 PSO3_BattleEvent_ApplyBoundedPairs (45 instructions).
 * Decode event r3 into two global pair arrays; reset them on any magnitude greater than100. No result. */
void port_BattleEvent_ApplyBoundedPairs(CPUState* ctx){
    u32 event=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And16Alt2,event);
    guest_call(ctx,SDK_memmove,G_THRESHOLD_TABLE,event+8,0x28);
    guest_call(ctx,SDK_memmove,G_RANK_TABLE,event+EVENT_PAIRS_B,0x28);
    for(u32 offset=0;offset<0x28;offset+=4){
        s32 a=g_s16(ctx,event+offset+EVENT_PAIR_A_VALUE),b=g_s16(ctx,event+offset+EVENT_PAIR_B_VALUE);
        if((a<0?-a:a)>100){guest_call(ctx,PSO3_Mem_MoveThunk2,offset,(u32)a,event+offset);break;}
        if((b<0?-b:b)>100){guest_call(ctx,PSO3_Mem_MoveThunk2,offset,(u32)b,event+offset);break;}
    }
}

/** 8028AC98 PSO3_BattlePrep_BuildRuleSlotWidget (41 instructions).
 * No arguments: build four preparation slot texts and rule widget, set size and priority, return widget. */
void port_BattlePrep_BuildRuleSlotWidget(CPUState* ctx){
    for(u32 player=0;player<4;player++)guest_call(ctx,PSO3_BattlePrep_BuildSlotText,player);
    guest_call(ctx,PSO3_Global_Store3At4,9);u32 widget=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x8C);
    if(widget){u32 text=guest_call(ctx,PSO3_RuleText_Get,0x17);widget=guest_call(ctx,PSO3_DeckSlotWidget_BuildWithRuleText,widget,9,G_RULE_SLOT_WIDGET_POS,text);}
    g_w32(ctx,SMALL_DATA(RULEWIDGET_SLOT_SD),widget);guest_call(ctx,PSO3_Object_SetField7c,widget,1);
    set_fpr(ctx,g_f32(ctx,GUEST_R2-RULEWIDGET_Y_POOL));guest_call(ctx,PSO3_TWindow_SyncRectFromTarget_Thunk,g_u32(ctx,SMALL_DATA(RULEWIDGET_SLOT_SD)));
    set_fpr(ctx,g_f32(ctx,GUEST_R2-RULEWIDGET_PRIORITY_POOL));guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,g_u32(ctx,SMALL_DATA(RULEWIDGET_SLOT_SD)));
    ctx->gpr[3]=g_u32(ctx,SMALL_DATA(RULEWIDGET_SLOT_SD));
}

/** 80281850 PSO3_LiveCardList_BuildFromRecords_Thunk (44 instructions).
 * Build live-card list r3 from table or records selected by mode and optional card view. No result. */
void port_LiveCardList_BuildFromRecords_Thunk(CPUState* ctx){
    u32 list=ctx->gpr[3];s32 mode=g_s32(ctx,list+LCL_MODE);
    if(mode==1||mode==4){
        u32 view=g_u32(ctx,list+LIST_VIEW);
        if(view){u32 count=guest_call(ctx,PSO3_Object_GetAc,view);u32 table=guest_call(ctx,PSO3_Object_GetAt44,g_u32(ctx,list+LIST_VIEW));guest_call(ctx,PSO3_LiveCardList_AddFromTable,list,table,count);}
        else guest_call(ctx,PSO3_LiveCardList_AddFromTable,list,list+0xC38,g_u32(ctx,list+0xC9C));
    }else guest_call(ctx,PSO3_LiveCardList_BuildFromRecords,list,list+((mode==0||mode==3)?0x50:0xD3C),g_u32(ctx,list+0x44));
}

/** 802174F8 PSO3_ActionPool_Ctor (47 instructions).
 * Construct action pool r3, initialize embedded records and128 allocated records, publish global owner; return pool. */
void port_ActionPool_Ctor(CPUState* ctx){
    u32 pool=ctx->gpr[3];g_w32(ctx,pool+ACTPOOL_VTABLE,G_ACTIONPOOL_VTABLE);
    guest_call(ctx,PSO3_ActionCtx_PrepareExec_801E50A4,pool+AQ_EXEC_CTX);
    g_w32(ctx,pool+AQ_NEXT_STEP,0xFFFFFFFF);
    const u32 clear[]={AQ_COUNT,AQ_STEP,AQ_DELAY,AQ_WINDOWS,AQ_PENDING,AQ_STEPS_DONE,AQ_LIST_COUNT,AQ_LIST_AUTO,AQ_FIELD_14};
    for(u32 i=0;i<sizeof(clear)/sizeof(clear[0]);i++)g_w32(ctx,pool+clear[i],0);
    g_w32(ctx,pool+AQ_FIELD_20,0xFFFFFFFF);g_w32(ctx,pool+AQ_SPARE_TIMER,0);g_w32(ctx,pool+AQ_SUBSTEPS,0);
    guest_call(ctx,PSO3_ActionRecord_Init,pool+AQ_SPARE_REC);g_w32(ctx,SMALL_DATA(ACTIONPOOL_OWNER_SD),pool);
    g_w32(ctx,pool+ACTIONPOOL_RECORDS,guest_call(ctx,PSO3_SysAlloc2_8002C6BC,0xBE00));
    for(u32 i=0;i<ACTION_REC_COUNT;i++)guest_call(ctx,PSO3_ActionRecord_Init,g_u32(ctx,pool+ACTIONPOOL_RECORDS)+i*ACTION_REC_SIZE);
    ctx->gpr[3]=pool;
}

/* TCFigureHumor fields (named in readability round 3). */
enum {
    HUMOR_PENDING = 0x540,   /* pending entrance resource flag (0 = none) */
    HUMOR_ENTERED = 0x544,   /* 1 once the entrance started */
};

/** 801FFC0C PSO3_TCFigureHumor_SpawnTechniqueEffect (47 instructions).
 * Spawn technique r4 for figure r3. Type2 uses the local special-effect model; otherwise delegate. Return success. */
void port_TCFigureHumor_SpawnTechniqueEffect(CPUState* ctx){
    u32 figure=ctx->gpr[3],technique=ctx->gpr[4];
    if((technique>>16)!=TCODE_LOCAL_SPECIAL){guest_call(ctx,PSO3_TCFigureCreatureBase_SpawnTechniqueEffect);return;}
    g_w32(ctx,figure+0x53C,technique);
    u32 card=guest_call(ctx,PSO3_TCFigureCreatureBase_GetOwnerCardData_80210960,figure);
    if(guest_call(ctx,PSO3_TAeObject_Get_1C_Thunk2,card)&&g_u32(ctx,G_TCFIGURE_HUMOR_EFFECT_FIGURE)==figure&&!g_u32(ctx,G_HUMOR_RESOURCE_READY)){
        u32 model=guest_call(ctx,PSO3_SysAlloc_8002C654,BATTLEMODEL_BIN_ALLOC);
        if(model)model=guest_call(ctx,PSO3_TBinModel_LoadByName_8001C990,model,2,G_PTR_STR_PM_MDL_A_BML,0,0,0,0,0);
        g_w32(ctx,G_HUMOR_RESOURCE_READY,model);
        if(model){g_w32(ctx,figure+HUMOR_PENDING,1);g_w32(ctx,figure+HUMOR_ENTERED,0);}
    }
    ctx->gpr[3]=1;
}

/** 801DEFD4 PSO3_CardModule_BattleModel_Start (22 instructions).
 * No arguments: allocate/load common battle model and store its global handle. No result. */
void port_CardModule_BattleModel_Start(CPUState* ctx){
    u32 model=guest_call(ctx,PSO3_SysAlloc_8002C654,BATTLEMODEL_BIN_ALLOC);
    if(model)model=guest_call(ctx,PSO3_TBinModel_LoadByName_8001C990,model,1,G_PTR_STR_MAP_EFF_SPOTLIGHT1_BML,0,0,0,0,0);
    g_w32(ctx,SMALL_DATA(BATTLEMODEL_HANDLE_SD),model);
}

/** 801DEF60 PSO3_CardModule_BattleModel_End (29 instructions).
 * No arguments: release common battle model, textures and buffers; clear each global handle. No result. */
void port_CardModule_BattleModel_End(CPUState* ctx){
    u32 model=g_u32(ctx,SMALL_DATA(BATTLEMODEL_HANDLE_SD));
    if(model){guest_call(ctx,PSO3_TBinModel_Release,model,1);g_w32(ctx,SMALL_DATA(BATTLEMODEL_HANDLE_SD),0);}
    u32 textures=g_u32(ctx,SMALL_DATA(BATTLEMODEL_TEXTURES_SD));
    if(textures){guest_call(ctx,PSO3_Nj_ReleaseTexture_803887F4,textures);guest_call(ctx,PSO3_SysFreeIfNotNull_8002C674,g_u32(ctx,SMALL_DATA(BATTLEMODEL_TEXTURES_SD)));g_w32(ctx,SMALL_DATA(BATTLEMODEL_TEXTURES_SD),0);}
    u32 buffers=g_u32(ctx,SMALL_DATA(BATTLEMODEL_BUFFERS_SD));
    if(buffers){guest_call(ctx,PSO3_Buffers8C_Dtor,buffers,1);g_w32(ctx,SMALL_DATA(BATTLEMODEL_BUFFERS_SD),0);}
}

/** 801B8AD0 PSO3_TAdGuideButtonGC_CreateWithPos (27 instructions).
 * Create singleton guide button with owner r3 and position r4 if absent. No result. */
void port_TAdGuideButtonGC_CreateWithPos(CPUState* ctx){
    u32 owner=ctx->gpr[3],position=ctx->gpr[4];
    if(!g_u32(ctx,SMALL_DATA(GUIDEBTN_SINGLETON_SD))){
        u32 button=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x1A8);
        if(button)button=guest_call(ctx,PSO3_TAdGuideButtonGC_Ctor,button,owner);
        g_w32(ctx,SMALL_DATA(GUIDEBTN_SINGLETON_SD),button);
        if(button)guest_call(ctx,PSO3_Vec2_GetCopyAlt,button,position);
    }
}

/** 801B3140 PSO3_TAdScrollWinGC_CloseAndFinish (13 instructions).
 * Close scroll window r3 and set its finished field. No result. */
void port_TAdScrollWinGC_CloseAndFinish(CPUState* ctx){
    u32 window=ctx->gpr[3];guest_call(ctx,PSO3_TAdScrollWinGC_CloseWindow,window);g_w32(ctx,window+ADSCROLL_MODE,1);
}

/** 80170BF4 PSO3_MsgLog_PushPendingLine (39 instructions).
 * Append player r3 message r4 with optional name prefix to history and visible log. No result. */
void port_MsgLog_PushPendingLine(CPUState* ctx){
    u32 player=ctx->gpr[3],text=ctx->gpr[4];
    if((player&0xFFFF)==g_u32(ctx,G_GAME_HUD_SEAT))guest_call(ctx,PSO3_MsgLog_SetPendingText,text);
    u32 name=guest_call(ctx,PSO3_PlayerBattleCtx_GetNameIfNotInBattle,player);guest_call(ctx,PSO3_StrBuf_Reset);
    if(name){guest_call(ctx,PSO3_StrBuf_Append,name);guest_call(ctx,PSO3_StrBuf_AppendSpace);guest_call(ctx,PSO3_StrBuf_Append,GUEST_R2-0x5BA8);guest_call(ctx,PSO3_StrBuf_AppendSpace);}
    guest_call(ctx,PSO3_StrBuf_Append,text);u32 line=guest_call(ctx,PSO3_StrBuf_GetBase);
    guest_call(ctx,PSO3_MsgLog_PushLine,line);u32 window=guest_call(ctx,PSO3_Object_Get48OrNull);
    if(window)guest_call(ctx,PSO3_TWindowMessageLog_AddAndClamp,window,line);
}

/** 801706C8 PSO3_PlayerBattleCtx_GetNameIfNotInBattle (14 instructions).
 * Return nonbattle name for low16 bits of player r3, or0 if unavailable. */
void port_PlayerBattleCtx_GetNameIfNotInBattle(CPUState* ctx){
    u32 player=guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,ctx->gpr[3]&0xFFFF);
    ctx->gpr[3]=player?guest_call(ctx,PSO3_PlayerBattleCtx_GetName,player):0;
}

/** 8016EF28 PSO3_WinScroll_CreateWithSysAlloc (26 instructions).
 * Create missing scroll helper for window r3 using description r4 and signed row count; mark flag40. No result. */
void port_WinScroll_CreateWithSysAlloc(CPUState* ctx){
    u32 window=ctx->gpr[3],description=ctx->gpr[4];
    if(!g_u32(ctx,window+WINDOW_SCROLL)){
        u32 scroll=guest_call(ctx,PSO3_SysAlloc_8002C654,0x24);
        if(scroll)scroll=guest_call(ctx,PSO3_WinScroll_Ctor,scroll,description,(u32)g_s16(ctx,window+WINDOW_ROWCOUNT));
        g_w32(ctx,window+WINDOW_SCROLL,scroll);g_w32(ctx,window+WINDOW_FLAGS,g_u32(ctx,window+WINDOW_FLAGS)|WINDOW_FLAG_SCROLL);
    }
}

/** 80152E68 PSO3_WinEntries_BuildFromDescViaThunk (11 instructions).
 * Build window r3 entries using fixed descriptor and original r4 as third argument. Return callee result. */
void port_WinEntries_BuildFromDescViaThunk(CPUState* ctx){
    guest_call(ctx,PSO3_WinEntries_BuildFromDesc,ctx->gpr[3],G_WINENTRIES_BUILD_DESC_THUNK,ctx->gpr[4]);
}

/** 800F7970 PSO3_GuildCardRec_Copy_Thunk (25 instructions).
 * Copy player guild-card record r4 into r3, including four nested guild cards. Return destination. */
void port_GuildCardRec_Copy_Thunk(CPUState* ctx){
    u32 destination=ctx->gpr[3],source=ctx->gpr[4];guest_call(ctx,PSO3_Rec8_Copy_bViaThunk18,destination,source);
    /* four nested guild cards */
    for(u32 offset=GCREC_FIRST_CARD;offset<=GCREC_LAST_CARD;offset+=GCREC_CARD_STRIDE)guest_call(ctx,PSO3_GuildCardRec_Copy,destination+offset,source+offset);
    ctx->gpr[3]=destination;
}

/** 800D1214 PSO3_TObjPlayer_CanLockOnAttack (37 instructions).
 * Return whether player r3 has an available lock-on attack after checking object/action flags. */
void port_TObjPlayer_CanLockOnAttack(CPUState* ctx){
    u32 player=ctx->gpr[3];int allowed=0;
    if(g_u32(ctx,player+PLAYER_LOCKON_TARGET)&&g_u16(ctx,player+PLAYER_ACTION_ID)==0xFFFF&&
       !guest_call(ctx,PSO3_TObj_HasFlag334_100,player)&&guest_call(ctx,PSO3_Bits32_Test_Thunk5,g_u32(ctx,player+PLAYER_LOCKON_TARGET))&&
       !guest_call(ctx,PSO3_Object_Get334Bit29,player)&&guest_call(ctx,PSO3_TObjPlayer_ActionMaskTest,player,0x1E))allowed=1;
    ctx->gpr[3]=allowed;
}

/** 800C7350 PSO3_CardBattle_SetActive (13 instructions).
 * No arguments: mark card battle active in global flags and the shared object. No result. */
void port_CardBattle_SetActive(CPUState* ctx){
    g_w32(ctx,SMALL_DATA(CARDBATTLE_FLAGS_SD),g_u32(ctx,SMALL_DATA(CARDBATTLE_FLAGS_SD))|1);guest_call(ctx,PSO3_Object_Set20Bit0,G_AREA_REF);
}

/** 8009AEF4 PSO3_TMainCursor_SetTargetObj (9 instructions).
 * Set cursor r3 target object to r4. Return callee result. */
void port_TMainCursor_SetTargetObj(CPUState* ctx){
    guest_call(ctx,PSO3_TLOC_Start_SetCardId,ctx->gpr[3]+CURSOR_ACTION,ctx->gpr[4]);
}

/** 8009AEC4 PSO3_TMainCursor_SetActionKind (10 instructions).
 * Set cursor r3 action kind to low8 bits of r4. Return callee result. */
void port_TMainCursor_SetActionKind(CPUState* ctx){
    guest_call(ctx,PSO3_Object_SetHalf6,ctx->gpr[3]+CURSOR_ACTION,ctx->gpr[4]&0xFF);
}

/** 8009AE70 PSO3_TMainCursor_SetActionId (9 instructions).
 * Set cursor r3 action ID to r4. Return callee result. */
void port_TMainCursor_SetActionId(CPUState* ctx){
    guest_call(ctx,PSO3_Record_SetByte0_Thunk,ctx->gpr[3]+CURSOR_ACTION,ctx->gpr[4]);
}

/** 8009AE24 PSO3_TMainCursor_SetTargetSphere (9 instructions).
 * Set cursor r3 target sphere to r4. Return callee result. */
void port_TMainCursor_SetTargetSphere(CPUState* ctx){
    guest_call(ctx,PSO3_Record_SetByte1_Thunk,ctx->gpr[3]+CURSOR_ACTION,ctx->gpr[4]);
}

/** 8009ABB8 PSO3_TMainCursor_GetActionKind (9 instructions).
 * Return cursor r3 action kind. */
void port_TMainCursor_GetActionKind(CPUState* ctx){
    guest_call(ctx,PSO3_TMainCursor_Action_GetKind,ctx->gpr[3]+CURSOR_ACTION);
}

/** 8009AB94 PSO3_TMainCursor_GetActionId (9 instructions).
 * Return cursor r3 action ID. */
void port_TMainCursor_GetActionId(CPUState* ctx){
    guest_call(ctx,PSO3_TMainCursor_Action_GetId,ctx->gpr[3]+CURSOR_ACTION);
}

/** 8009A584 PSO3_TMainCursor_Action_GetId (8 instructions).
 * Return action record r3 ID byte. */
void port_TMainCursor_Action_GetId(CPUState* ctx){
    guest_call(ctx,PSO3_Object_GetByte1D,ctx->gpr[3]+0x0);
}

/** 8009A1EC PSO3_TMainCursor_IsTargetPickupBlocked (31 instructions).
 * Return true only when cursor r3 targets an item its owner cannot pick up. */
void port_TMainCursor_IsTargetPickupBlocked(CPUState* ctx){
    u32 cursor=ctx->gpr[3];u32 id=guest_call(ctx,PSO3_Object_GetHalf4,cursor+CURSOR_ACTION);
    u32 item=guest_call(ctx,PSO3_FieldObj_FindById_800B0D30,id);int blocked=0;
    if(item&&guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,item,0x80000000)==0x80000000){
        u32 owner=guest_call(ctx,PSO3_TMainCursor_GetOwnerPlayer,cursor);
        if(owner&&!guest_call(ctx,PSO3_TObjPlayer_CanPickUpItem,owner,item))blocked=1;
    }
    ctx->gpr[3]=blocked;
}

/** 8009882C PSO3_Battle_ClearPendingTransition (13 instructions).
 * No arguments: close pending battle-transition window and clear handle. No result. */
void port_Battle_ClearPendingTransition(CPUState* ctx){
    u32 window=g_u32(ctx,SMALL_DATA(PENDING_TRANSITION_SD));
    if(window){guest_call(ctx,PSO3_Window_Close,window);g_w32(ctx,SMALL_DATA(PENDING_TRANSITION_SD),0);}
}
