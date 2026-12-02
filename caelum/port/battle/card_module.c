/* Battle batch7b: resource cleanup, card rewards and pre-dice request UI.
 * PAL guest-memory implementation shared by all source-disc regions. */
#include "port.h"
#include "leafops.h"
#define SD7B(x) (0x80581F20u+(u32)(s32)(x))
enum { VTABLE7B=0x18, FRAME_VTABLE7B=0x88, REQUEST_VTABLE7B=8,
       REQUEST_DONE7B=0x14, REQUEST_TIMEOUT7B=0x7C };
/* Object field offsets used below (names by function/class). */
enum {
    PLAYER_FLAGS=0x30,          /* TObjPlayer flag word */
    PLAYER_ANIM_PTR=0x60,       /* TObjPlayer animation pointer */
    PLAYER_MOTION=0x5F0,        /* TObjPlayer embedded motion record */
    OBJECT_FIELD20=0x20,        /* u16 field set by Object_SetField20 */
    ANONWIN_WINDOW=0x1C,        /* owned window of TAnonVt18489fc8 */
    DICECHARGE_EFFECT=0xD8,     /* owned effect object of TCAeLayDiceCharge */
    GETCARD_PLAYER_CHOICE=0x168,/* rule-menu object used to pick the player */
    SCENARIO_DAT_DESC=0x84,     /* scenario map-DAT descriptor */
    CARDLIST_CHILD=0x24,        /* child card list object */
    UIOBJ_CHILD=0x68,           /* child UI object checked for field28 flag */
    CARDMAP_UI_OBJ=0x5A18,      /* UI sub-object of TCardMapData marked for deletion */
    ACTION_RULE_ID=5,           /* s8 rule id (type 0 action) */
    ACTION_TYPE=9               /* s8 action type */
};
/* Stack slots. */
enum {
    STK_DESC_ID=8, STK_DESC_KEY=0xC,    /* descriptor built for the ARAM texture manager */
    STK_PANEL=8,                        /* out pointer: created pre-dice panel */
    STK_CONV_HI=8, STK_CONV_LO=0xC      /* int->double conversion magic words */
};
/* Constants. */
#define PLAYER_FLAG_MOTION_SET 0x10000   /* bit set when the motion record is initialised */
#define MOTION_SET_U16_2_VALUE 0x10
#define CARD_DROP_MAX_RAND_ID 1000       /* valid ids are 0..999 */
#define BGM_DECK_COUNT 10                /* stage BGM table entries */
#define CONVERT_MAGIC_HI 0x43300000      /* high word of the 2^52 int->double conversion constant */
static void set_fpr(CPUState* c,unsigned r,float v){c->fpr[r]=v;c->ps1[r]=v;}
static double read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
static void finish_destroy7b(CPUState* c,u32 obj,u32 flag,u32 base,u32 freefn){
    guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,freefn,obj);
}
// Module arrays own four per-player resources; destruction is descending slot order.
static void end_random7b(CPUState* c,u32 table,u32 owner){
    for(int i=3;i>=0;i--){u32 slot=table+(u32)i*4,obj=g_u32(c,slot);
        if(obj){guest_call(c,PSO3_OperatorDelete_800A546C,obj);g_w32(c,slot,0);}}
    u32 file=g_u32(c,owner);if(file){guest_call(c,PSO3_FileCache_ReleaseByOwner,file);g_w32(c,owner,0);}
}

/** 8012F4DC PSO3_CardModule_WeaponRandom_End (40 instructions): delete four random-module resources then release cached owner file; no return value. */
void port_CardModule_WeaponRandom_End(CPUState* ctx){

    /* Delete the four weapon-random resources, then release the cached owner file. */
    end_random7b(ctx,G_BUFFERS,SD7B(-20816));
}

/** 8012F390 PSO3_CardModule_ToolRandom_End (28 instructions): delete four random-module resources then release cached owner file; no return value. */
void port_CardModule_ToolRandom_End(CPUState* ctx){

    /* Same teardown for the tool-random module. */
    end_random7b(ctx,G_TOOL_RANDOM_INSTANCES,SD7B(-20824));
}

/** 801263F0 PSO3_CardModule_ArmorRandom_End (28 instructions): delete four random-module resources then release cached owner file; no return value. */
void port_CardModule_ArmorRandom_End(CPUState* ctx){

    /* Same teardown for the armor-random module. */
    end_random7b(ctx,G_ARMOR_RANDOM_INSTANCES,SD7B(-21000));
}

/** 80120054 PSO3_Area_GetVariantIndexForScene (20 instructions): return true only for scene sub0F and area variant13 or14. */
void port_Area_GetVariantIndexForScene(CPUState* ctx){

    u32 yes=0;if(guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)==0xF){s32 variant=(s32)guest_call(ctx,PSO3_Area_GetVariantIndex);yes=variant>=13&&variant<15;}
    ctx->gpr[3]=yes;
}

/** 800D44C4 PSO3_TObjPlayer_SetMotionWeaponFields (27 instructions): set r3 player motion record flags, weapon kind and animation pointer through original helpers. */
void port_TObjPlayer_SetMotionWeaponFields(CPUState* ctx){

    /* Mark the motion record as set, then fill its u16/u32 fields through the original helpers. */
    u32 obj=ctx->gpr[3],motion=obj+PLAYER_MOTION;g_w32(ctx,obj+PLAYER_FLAGS,g_u32(ctx,obj+PLAYER_FLAGS)|PLAYER_FLAG_MOTION_SET);
    guest_call(ctx,PSO3_TObjPlayer_SetU16At2_b,motion,MOTION_SET_U16_2_VALUE);u32 weapon=guest_call(ctx,PSO3_TObjPlayer_GetWeaponMotionKind,obj);
    guest_call(ctx,PSO3_TObjPlayer_SetU16At8,motion,weapon);guest_call(ctx,PSO3_TObjPlayer_SetU16At0,motion,0);
    guest_call(ctx,PSO3_TObjPlayer_SetU32At4,motion,g_u32(ctx,obj+PLAYER_ANIM_PTR));
}

/** 8002700C PSO3_Object_SetField20 (13 instructions): store byte-swapped low16 of r4 at r3 object+20; return helper result. */
void port_Object_SetField20(CPUState* ctx){

    /* Byte-swap the low 16 bits of r4 and store them in the object. */
    u32 obj=ctx->gpr[3],v=guest_call(ctx,PSO3_ByteSwap16B,ctx->gpr[4]&0xFFFF);g_w16(ctx,obj+OBJECT_FIELD20,v);
}

/** 8001A48C PSO3_MemPool_Coalesce (34 instructions): coalesce adjacent free blocks in r3 memory pool list; preserve sentinel and clear removed records. */
void port_MemPool_Coalesce(CPUState* ctx){

    enum { POOL_LIST=0x2C, NEXT=0, PREVIOUS=4, START=8, SIZE=0xC };
    /* Walk the free list: merge a block into its predecessor when it starts where the predecessor ends. */
    u32 current=g_u32(ctx,g_u32(ctx,ctx->gpr[3]+POOL_LIST));
    for(;;){
        u32 next=g_u32(ctx,current+NEXT);if(!next)break;
        if(g_u32(ctx,next+START)==g_u32(ctx,current+START)+g_u32(ctx,current+SIZE)){
            g_w32(ctx,current+NEXT,g_u32(ctx,next+NEXT));
            g_w32(ctx,current+SIZE,g_u32(ctx,current+SIZE)+g_u32(ctx,next+SIZE));
            u32 after=g_u32(ctx,next+NEXT);if(after)g_w32(ctx,after+PREVIOUS,current);
            guest_call(ctx,PSO3_Struct_Clear4Words2,next);
        }else current=next;
    }
    ctx->gpr[3]=0;
}

/** 8030C2F8 PSO3_TAnonVt18489fc8_Dtor (29 instructions): close r3 owned window before object destruction; r4 signed deletion flag; return object. */
void port_TAnonVt18489fc8_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+VTABLE7B,0x80489FC8);u32 window=g_u32(ctx,obj+ANONWIN_WINDOW);
        if(window){guest_call(ctx,PSO3_Window_Close,window);g_w32(ctx,obj+ANONWIN_WINDOW,0);}finish_destroy7b(ctx,obj,flag,PSO3_TObject_Dtor,PSO3_Heap_Free);}
    ctx->gpr[3]=obj;
}

/** 802F0AE8 PSO3_LiveCard_CreateAction (35 instructions): ensure live-card UI, allocate action object and forward r3..r9 to its constructor; return object. */
void port_LiveCard_CreateAction(CPUState* ctx){

    /* Save r3..r9 first: the calls below clobber them. */
    u32 args[7];for(unsigned i=0;i<7;i++)args[i]=ctx->gpr[3+i];
    if(!guest_call(ctx,PSO3_AuctionUi_EnsureLayers)){ctx->gpr[3]=0;return;}
    /* Allocate the 0x4C-byte action object and construct it with the saved arguments. */
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x4C);
    if(obj)obj=guest_call(ctx,PSO3_LiveCard_ActionInit,obj,args[0],args[1],args[2],args[3],args[4],args[5],args[6]);
    ctx->gpr[3]=obj;
}

/** 802E58A0 PSO3_CardTexAram_StoreEntry_ThunkB (29 instructions): store ARAM texture using descriptor built from r3/r4 and original r5/r6/r7; null manager returns0. */
void port_CardTexAram_StoreEntry_ThunkB(CPUState* ctx){

    u32 id=ctx->gpr[3],key=ctx->gpr[4],a=ctx->gpr[5],b=ctx->gpr[6],d=ctx->gpr[7];
    u32 sp=port_frame_enter(ctx,0x40);
    if(!g_u32(ctx,SD7B(-0x3CA0)))ctx->gpr[3]=0;
    else{guest_call(ctx,PSO3_Record_InitSentinels2,sp+STK_DESC_ID);g_w16(ctx,sp+STK_DESC_ID,id);g_w32(ctx,sp+STK_DESC_KEY,key);
        guest_call(ctx,PSO3_CardTexAram_StoreEntry,g_u32(ctx,SD7B(-0x3CA0)),sp+STK_DESC_ID,a,b,d);}
    port_frame_leave(ctx,0x40);
}

/** 802E54D8 PSO3_CardTexAram_Find_ThunkB (27 instructions): find ARAM texture using descriptor r3/r4 and arguments r5/r6; null manager returns0. */
void port_CardTexAram_Find_ThunkB(CPUState* ctx){

    u32 id=ctx->gpr[3],key=ctx->gpr[4],a=ctx->gpr[5],b=ctx->gpr[6],sp=port_frame_enter(ctx,0x30);
    if(!g_u32(ctx,SD7B(-0x3CA0)))ctx->gpr[3]=0;
    else{guest_call(ctx,PSO3_Record_InitSentinels2,sp+STK_DESC_ID);g_w16(ctx,sp+STK_DESC_ID,id);g_w32(ctx,sp+STK_DESC_KEY,key);
        guest_call(ctx,PSO3_CardTexAram_Find,g_u32(ctx,SD7B(-0x3CA0)),sp+STK_DESC_ID,a,b);}
    port_frame_leave(ctx,0x30);
}

/** 802E0C6C PSO3_TObjNpcHeroScientist_ReleaseModel (14 instructions): release the cached scientist NPC model and clear global handle. */
void port_TObjNpcHeroScientist_ReleaseModel(CPUState* ctx){

    u32 model=g_u32(ctx,SD7B(-0x3D58));if(model){guest_call(ctx,PSO3_TBinModel_Release,model,1);g_w32(ctx,SD7B(-0x3D58),0);}
}

/** 802D003C PSO3_TCAeLayPreDice_FillPlayerPanelFromCard (39 instructions): create and position pre-dice player panel for r3 figure card, fill it when player object exists. */
void port_TCAeLayPreDice_FillPlayerPanelFromCard(CPUState* ctx){

    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),slot=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,obj,-1);
    u32 clip=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,slot);
    guest_call(ctx,PSO3_Effect_CreateClipPlayerFromBattleResAltWithAlloc,obj,clip,0x39,0,0x46,sp+STK_PANEL);
    u32 panel=g_u32(ctx,sp+STK_PANEL);
    if(panel){/* f1 = f32 0.0 (x), f2 = f32 332.5 (y) */ set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x3558));set_fpr(ctx,2,g_f32(ctx,GUEST_R2-0x34F0));guest_call(ctx,PSO3_CardObj_SetXY18_8024F2E0,panel);
        u32 sub=guest_call(ctx,PSO3_CardSlot_GetSubD8_80144FA0,slot),player=guest_call(ctx,PSO3_Battle_GetPlayerObj_801EC080,(u32)g_s8(ctx,sub));
        if(player)guest_call(ctx,PSO3_TCAeLayPreDice_FillPlayerPanel_802AB144,g_u32(ctx,sp+STK_PANEL),player,-1,-1);
    }
    port_frame_leave(ctx,0x20);
}

/** 802CFFD4 PSO3_Effect_CreateClipPlayerFromBattleResAltWithAlloc (26 instructions): allocate clip-player wrapper and forward r3..r8 (including output pointer) to constructor; return object. */
void port_Effect_CreateClipPlayerFromBattleResAltWithAlloc(CPUState* ctx){

    u32 args[6];for(unsigned i=0;i<6;i++)args[i]=ctx->gpr[3+i];
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x2C);
    if(obj)obj=guest_call(ctx,PSO3_Effect_CreateClipPlayerFromBattleResAlt,obj,args[0],args[1],args[2],args[3],args[4],args[5]);ctx->gpr[3]=obj;
}

/** 802CBAA8 PSO3_Scenario_GetMapDatPath (29 instructions): return default map DAT path or build scenario-specific path when scenario mode is enabled. */
void port_Scenario_GetMapDatPath(CPUState* ctx){

    if(!guest_call(ctx,PSO3_Battle_Is440cEq2)){ctx->gpr[3]=guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)?G_STR_SCENARIO_BATTLE_ON_MAP_CITY_ON_BATTL:G_STR_SCENARIO_BATTLE_OFF_MAP_CITY_OFF_BAT;return;}
    u32 scenario=guest_call(ctx,PSO3_Scenario_GetCurrent);if(!scenario){ctx->gpr[3]=0;return;}
    u32 descriptor=g_u32(ctx,scenario+SCENARIO_DAT_DESC);if(descriptor)guest_call(ctx,PSO3_Scenario_BuildDatPath14,descriptor);else ctx->gpr[3]=0;
}

/** 802CB5D0 PSO3_Battle_GetStageBgmFile (28 instructions): return stage BGM path selected by scenario state, story side and deck ID (invalid ID uses0). */
void port_Battle_GetStageBgmFile(CPUState* ctx){

    if(!guest_call(ctx,PSO3_Battle_Is440cEq2)){ctx->gpr[3]=G_STR_KENKYU_C_ADX;return;}
    u32 deck=guest_call(ctx,PSO3_DeckID_Get,g_s32(ctx,SD7B(-0x4408))==0?0x28:0x29);if((s32)deck<0||deck>=BGM_DECK_COUNT)deck=0;
    ctx->gpr[3]=g_u32(ctx,G_PTR_STR_KENKYU_C_ADX_11A8+deck*4);
}

/** 802CB520 PSO3_Card_RemoveOrReturnByKind (19 instructions): assign r3 card-kind global flag selected by r4 bank, value r5, for valid IDs0..999. */
void port_Card_RemoveOrReturnByKind(CPUState* ctx){

    u32 id=ctx->gpr[3],kind=ctx->gpr[4],value=ctx->gpr[5];
    if((s32)id>=0&&(s32)id<CARD_DROP_MAX_RAND_ID)guest_call(ctx,PSO3_GlobalFlag_Assign,id+g_u32(ctx,G_CARD_FLAG_BASE_BY_KIND+kind*4),value);
}

/** 802C1EB4 PSO3_GetCard_GivePlayerCard (32 instructions): grant card r4 to r3 selected player: decode inventory, process first copy, add and re-encode. */
void port_GetCard_GivePlayerCard(CPUState* ctx){

    u32 obj=ctx->gpr[3],card=ctx->gpr[4];s32 player=(s16)guest_call(ctx,PSO3_RuleMenu_GetPlayerChoice,g_u32(ctx,obj+GETCARD_PLAYER_CHOICE));
    if(player<0)return;u32 stats=guest_call(ctx,PSO3_GetBattleStats,(u32)player);if(!stats)return;
    guest_call(ctx,PSO3_BattleStats_Unscramble,stats);
    if(!guest_call(ctx,PSO3_CardCount_Get,stats,card))guest_call(ctx,PSO3_Slot_ValidateAndProcess2,(u32)player,card);
    guest_call(ctx,PSO3_CardCount_Add,stats,card);guest_call(ctx,PSO3_BattleStats_Scramble,stats);
}

/** 802C143C PSO3_GetCard_RollDrop (35 instructions): return whether RNG falls below r3 card drop rate; preserve f32 rounding and conversion stack words. */
void port_GetCard_RollDrop(CPUState* ctx){

    /* Roll: random int -> double via the 2^52 magic trick, scale by 2^-15, compare with the drop rate. */
    u32 sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_GetCard_GetDropRate);double rate=ctx->fpr[1];
    /* f32 0.0: no drop when rate <= 0 */ if(rate<=g_f32(ctx,GUEST_R2-0x3674)){ctx->gpr[3]=0;port_frame_leave(ctx,0x20);return;}
    u32 random=guest_call(ctx,SDK_rand)^0x80000000u;
    g_w32(ctx,sp+STK_CONV_LO,random);g_w32(ctx,sp+STK_CONV_HI,CONVERT_MAGIC_HI);
    float converted=(float)(read_f64(ctx,sp+STK_CONV_HI)-read_f64(ctx,G_BIAS_DOUBLE_TRADE));
    /* f32 3.0517578125e-05 (2^-15) scales the random number to a roll */ float roll=(float)(g_f32(ctx,GUEST_R2-0x367C)*converted);ctx->gpr[3]=roll<rate;
    port_frame_leave(ctx,0x20);
}

/** 802C0124 PSO3_TCAeLayPreDiceUnique_Dtor (22 instructions): destroy r3 pre-dice unique frame; r4 signed deletion flag; return object. */
void port_TCAeLayPreDiceUnique_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+FRAME_VTABLE7B,G_VT_TCAELAYPREDICEUNIQUE);finish_destroy7b(ctx,obj,flag,PSO3_TCAeFrm_Dtor,PSO3_SysFree_8002C634);}ctx->gpr[3]=obj;
}

/** 802BFE78 PSO3_TCAeLayPreDiceUnique_Create (20 instructions): allocate UI frame using original r3/r4 constructor arguments; return frame or null. */
void port_TCAeLayPreDiceUnique_Create(CPUState* ctx){

    u32 parent=ctx->gpr[3],argument=ctx->gpr[4],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0xDC);
    if(obj)obj=guest_call(ctx,PSO3_TCAeLayPreDiceUnique_Ctor,obj,parent,argument);ctx->gpr[3]=obj;
}

/** 802BCC50 PSO3_TCAeLayDiceCharge_Create (20 instructions): allocate UI frame using original r3/r4 constructor arguments; return frame or null. */
void port_TCAeLayDiceCharge_Create(CPUState* ctx){

    u32 parent=ctx->gpr[3],argument=ctx->gpr[4],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,0x10C);
    if(obj)obj=guest_call(ctx,PSO3_TCAeLayDiceCharge_Ctor,obj,parent,argument);ctx->gpr[3]=obj;
}

/** 802BD22C PSO3_TCAeLayDiceCharge_Dtor (34 instructions): destroy r3 dice-charge owned effect through virtual destructor before base; r4 delete flag; return object. */
void port_TCAeLayDiceCharge_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+FRAME_VTABLE7B,G_VT_TCAELAYDICECHARGE);u32 child=g_u32(ctx,obj+DICECHARGE_EFFECT);
        if(child){u32 callback=g_u32(ctx,g_u32(ctx,child)+8);ctx->gpr[12]=callback;guest_call(ctx,callback,child,1);g_w32(ctx,obj+DICECHARGE_EFFECT,0);}
        finish_destroy7b(ctx,obj,flag,PSO3_TCAeFrm_Dtor,PSO3_SysFree_8002C634);}
    ctx->gpr[3]=obj;
}

/** 802B9580 PSO3_Field28AndWord0Check (23 instructions): return true if r3 child+68 has field28 flag and parent word0 flag10. */
void port_Field28AndWord0Check(CPUState* ctx){

    u32 obj=ctx->gpr[3],child=g_u32(ctx,obj+UIOBJ_CHILD);u32 yes=0;
    if(child&&guest_call(ctx,PSO3_Field28_Bit1_8024F884,child)&&guest_call(ctx,PSO3_Word0_TestBit10_Thunk,obj))yes=1;ctx->gpr[3]=yes;
}

/** 802B6CE8 PSO3_CardList_GetEntry88ViaThunk10 (19 instructions): return child list entry88 when its field34 is set; otherwise return null. */
void port_CardList_GetEntry88ViaThunk10(CPUState* ctx){

    u32 obj=ctx->gpr[3];if(guest_call(ctx,PSO3_Object_Get34B,g_u32(ctx,obj+CARDLIST_CHILD)))guest_call(ctx,PSO3_CardList_GetEntry88_Thunk10,g_u32(ctx,obj+CARDLIST_CHILD),-1);
    else ctx->gpr[3]=0;
}

/** 802B6C90 PSO3_TCardMapData_Create (22 instructions): mark old global map UI for deletion, create replacement under scene parent and store global result. */
void port_TCardMapData_Create(CPUState* ctx){

    u32 old=g_u32(ctx,SD7B(-0x4150));if(old){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,old+CARDMAP_UI_OBJ);g_w32(ctx,SD7B(-0x4150),0);}
    u32 obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x5A4C);if(obj)obj=guest_call(ctx,PSO3_TCardMapData_Ctor,obj,g_u32(ctx,SD7B(-0x506C)));
    g_w32(ctx,SD7B(-0x4150),obj);ctx->gpr[3]=obj;
}

/** 802B5868 PSO3_TCardReqMarkDone_Dtor (22 instructions): destroy r3 mark-done request base; r4 signed deletion flag; return object. */
void port_TCardReqMarkDone_Dtor(CPUState* ctx){

    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];
    if(obj){g_w32(ctx,obj+REQUEST_VTABLE7B,G_OWNEDTASK4_VTABLE);finish_destroy7b(ctx,obj,flag,PSO3_TCardRequestBase2_Dtor,PSO3_SysFree_8002C634);}ctx->gpr[3]=obj;
}

/** 802B5744 PSO3_TCardReqMarkDone_BeginKind10 (34 instructions): start r3 kind10 request; timeout30 for participating/card-battle player, otherwise300; set event. */
void port_TCardReqMarkDone_BeginKind10(CPUState* ctx){

    u32 obj=ctx->gpr[3];g_w32(ctx,guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,obj),10);
    u32 player=guest_call(ctx,PSO3_ActionList_FindActive,obj);u32 active=guest_call(ctx,PSO3_Battle_IsPlayerParticipating_801EB3B0,player);
    if(!active){player=guest_call(ctx,PSO3_ActionList_FindActive,obj);active=guest_call(ctx,PSO3_Battle_GetPlayerSub8CIfCardBattle_Thunk,player);}
    g_w32(ctx,guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,obj)+REQUEST_TIMEOUT7B,active?30:300);
    guest_call(ctx,PSO3_CardReq_Req8046dc68_SetEventCode,obj);
}

/** 802B56F0 PSO3_TCardReqMarkDone_OnReplyMarkDone (21 instructions): mark r3 request done when active kind matches reply kind, then forward to child. */
void port_TCardReqMarkDone_OnReplyMarkDone(CPUState* ctx){

    u32 obj=ctx->gpr[3],active=guest_call(ctx,PSO3_ActionList_GetActiveRecord_801E5F24,obj),kind=g_u32(ctx,active);
    u32 reply=guest_call(ctx,PSO3_ActionList_GetActiveField194_801E5E20,obj);if(g_u32(ctx,reply)==kind)g_w32(ctx,obj+REQUEST_DONE7B,1);
    guest_call(ctx,PSO3_TCardRequestBase_ForwardSlot3ToChild,obj);
}

/** 802A95A4 PSO3_RuleFlags_Test_Thunk3 (39 instructions): return action rule permission for signed type byte9: cases0/1 invert test, case2 normal, case3 allowed. */
void port_RuleFlags_Test_Thunk3(CPUState* ctx){

    u32 obj=ctx->gpr[3],yes=0;
    switch(g_s8(ctx,obj+ACTION_TYPE)){
    case 0:yes=!guest_call(ctx,PSO3_RuleFlags_Test_Thunk,(u32)g_s8(ctx,obj+ACTION_RULE_ID));break;
    case 1:yes=!guest_call(ctx,PSO3_RuleFlags_TestViaThunk,obj);break;
    case 2:yes=guest_call(ctx,PSO3_RuleFlags_TestViaThunk,obj)!=0;break;
    case 3:yes=1;break;
    default:break;
    }
    ctx->gpr[3]=yes;
}
