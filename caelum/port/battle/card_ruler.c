/* Battle3g: ruler/assist objects, card help pages, rewards and random damage feedback. */
#include "port.h"
#include "leafops.h"
#define SD3G(x) (0x80581F20u+(u32)(s32)(x))
#define SIGN_FLIP 0x80000000  /* flips the sign bit: int -> double conversion trick */
/* Field offsets of the objects handled here (names by meaning; a class prefix per object kind). */
enum {
    OBJ_VTABLE = 0x18,            /* every game object: -> its vtable */
    ACTOBJ_VTABLE = 0x8,          /* action-pool objects: -> their vtable (as OBJ_VTABLE in battle/action_pool.c) */
    ENVTINT_REC_COLOR = 0x42,     /* material record: three s16 colour halves (as in render/misc.c) */
    /* TCardRuler (the ability/assist ruler) */
    RULER_ASSIST_LIST = 0x74,     /* -> the assist list */
    RULER_CARD_BY_PLAYER = 0x2C,  /* -> field-card object per player (+ player * 4) */
    RULER_TIMER_A = 0x438,        /* phase timer value cleared by the PhaseTimerReset thunks */
    RULER_TIMER_B = 0x43C,        /* second timer value (cleared by Thunk3 only) */
    RULER_TIMER_SIZE = 0xB4,      /* size of one of the six phase timers at the ruler start */
    /* field card object */
    FCARD_ENTRIES = 0x70,         /* 8 ability entries of 0x10 bytes each */
    FCARD_ENTRY_SIZE = 0x10,
    /* card record */
    CREC_TYPE = 0x44,             /* s8 record type (non-zero: no group-B attack) */
    /* AI slot / player object */
    PLAYER_LIVE_FLAG = 0x3F,      /* u8, non-zero while the player's slot is live */
    /* TCardHelpPanel (deck help panel) */
    HELP_ENABLED = 0xC18,
    HELP_DETAIL_PAGE = 0x20,      /* -> the TCardDetailPage child */
    HELP_FRAME = 0x38,            /* -> the frame child object */
    HELP_MODE = 0x40,             /* 3 = wheel view */
    HELP_NO_ENTRY_FLAG = 0x1900,
    HELP_LAYOUT_ELEM = 0x24D4,    /* layout element holding the sprite slot */
    HELP_AE_FLAGS_ELEM = 0x24D8,  /* element whose flags are set / cleared */
    HELP_STATE_FLAGS = 0x2558,    /* bits 0x3000: deck-edit sub-state */
    HELP_SPRITE_SLOT = 0x46,      /* sprite slot id in the layout element */
    /* TCardDetailPage */
    DPAGE_PAGE = 0x2C,            /* s32 current page (1-based) */
    DPAGE_PAGE_COUNT = 0x30,      /* s32 number of pages */
    DPAGE_CUR = 0x34,             /* record of the shown card (byte +0 = mode, s16 +6 = card) */
    DPAGE_CUR_CARD = 0x3A,
    DPAGE_NEXT = 0x80,            /* record of the pending card (same layout as DPAGE_CUR) */
    DPAGE_NEXT_CARD = 0x86,
    DPAGE_MODE_SRC = 0xD8,        /* value copied into the record's mode byte */
    DPAGE_PAD = 0xDC,             /* controller index */
    DPAGE_INPUT = 0xE8,           /* requested input: 1 next page, 2 previous page, 3 card changed */
    DPAGE_STATE = 0xEC,           /* animation state 0..6 */
    DPAGE_FLAGS = 0xF0,           /* bit 8: input locked */
    DPAGE_FLOAT_CC = 0xCC,        /* f32 reset on first open */
    /* card list / slot / battle stats */
    CLIST_IDS = 0x14,             /* s16 card ids */
    CLIST_MAX = 50,
    CARD_ID_LAST = 0x2F0,         /* highest valid card id */
    CSLOT_NEXT_INDEX = 0xCFC,
    CSLOT_INDEX_LIMIT = 0x2F1,
    BSTATS_ENTRIES = 0x12E0,
    BSTATS_ENTRY_SIZE = 0x84,
    BSTATS_ENTRY_MAX = 50,
    /* result menu (TPostBattleOutcome) */
    RESULT_FRAMES = 0x44,         /* s32 elapsed frames */
    RESULT_CHILD = 0x88,          /* -> the result window object */
    /* TCardReqMarkDone */
    MARKDONE_STATE = 0x14,
    MARKDONE_DELAY = 0x18,
    MARKDONE_DELAY_LIMIT = 13,    /* updates to wait in state 1 */
    /* file browser list */
    FBL_LIST = 0x5C,
    FBL_BUSY = 0x60,
    FBL_CLOSE_WAIT = 0x6C,        /* frames spent waiting for the close */
    FBL_WAIT_FLAGGED = 45,
    FBL_WAIT_PLAIN = 10,
    /* random damage feedback effect */
    FX_DATA = 0x1C,
    FX_POS = 0x20,                /* vec3 start position (jittered) */
    FX_OFFSET = 0x2C,             /* vec3 drift offset */
    FX_KIND = 0x38,
    FX_VALUE_A = 0x3C,            /* base + random(0..8) */
    FX_VALUE_B = 0x40,
    FX_MODE = 0x44,
    FX_CLIP = 0x48,               /* -> the animation clip player */
    /* stack slots */
    STK_HELP_ENTRY = 8,           /* RefreshForEntry: the current deck entry out value */
    STK_ENV_SCALE = 8,            /* DrawEnvMapped: constant-material header (f32 alpha) */
    STK_ENV_RGB = 0xC,            /* 3 x f32 colour */
    STK_ENV_CVT = 0x18,           /* 3 x f64 int-to-float conversion scratch */
    STK_FX_RAND_HI = 0x18,        /* SpawnRandomClipPlayer int-to-float scratch (+0x1C low word) */
    STK_FX_RAND_LO = 0x1C,
    STK_FX_OFFSET_IN = 8,         /* caller stack: the optional drift offset pointer */
    STK_FX_CVT_FCTIW = 0x10,
    STK_FX_JIT_X = 8, STK_FX_JIT_Y = 0x10, STK_FX_JIT_Z = 0x18,
    /* constants */
    F64_INT_BIAS_HI = 0x43300000,  /* high word of 2^52: int -> double conversion trick */
    CP_F32_0 = 0x3B34,             /* GUEST_R2 - x : f32 0.0 */
    CP_F32_1 = 0x39E4,             /* f32 1.0 */
    CP_F32_1_255 = 0x39E0,         /* f32 1/255 (colour channel scale) */
    CP_F32_2POW_M15 = 0x3548,      /* f32 3.0517578125e-05 (random s32 -> +-0.5 scale) */
    CP_F32_15 = 0x3564,            /* f32 15.0 */
    CP_F32_HALF = 0x355C,          /* f32 0.5 */
    CP_F32_10 = 0x3550,            /* f32 10.0 */
    CP_F32_M1 = 0x34D0,            /* f32 -1.0 */
    CP_F32_5 = 0x34F8,             /* f32 5.0 */
    CP_F32_8 = 0x34F4,             /* f32 8.0 */
    SOUND_PAGE_EDGE = 0x5143A,     /* SE id played when a page change hits an edge */
};
static void set_fpr_single(CPUState* c,unsigned r,f64 x){c->fpr[r]=(f64)(f32)x;c->ps1[r]=c->fpr[r];}
static void store_fpr_f32(CPUState* c,u32 a,unsigned r){g_w32(c,a,lf_f32bits((f32)c->fpr[r]));}
static f64 read_f64(CPUState* c,u32 a){return lf_f64(((u64)g_u32(c,a)<<32)|g_u32(c,a+4));}
static void destroy3g(CPUState* c,u32 vt,u32 base){u32 obj=c->gpr[3],flag=c->gpr[4];if(obj){g_w32(c,obj+OBJ_VTABLE,vt);
    guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,PSO3_Heap_Free,obj);}c->gpr[3]=obj;}
/** Base constructor, then the client vtable and its data pointer. */
/* 8026B83C PSO3_TCardAssistClient_Ctor: 17 original instructions. */
void port_TCardAssistClient_Ctor(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCardAssistBase_Ctor);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TCardAssistClient);
    g_w32(ctx,obj,g_u32(ctx,SD3G(-0x6C18)));ctx->gpr[3]=obj;}
/** Notify the appropriate live AI slot that its analysis flags have changed. */
/* 8026C464 PSO3_TCardAIAnalysis_SetFlags3C_Thunk2: 31 original instructions. */
void port_TCardAIAnalysis_SetFlags3C_Thunk2(CPUState* ctx){
    u32 player=(u32)(s16)ctx->gpr[3];if(!g_u32(ctx,SD3G(-0x42D8)))return;
    u32 obj=g_u32(ctx,G_PLAYER_TABLE+player*4);if(!obj)return;
    if((s32)guest_call(ctx,PSO3_Object_Get20D,obj)==-1||!g_u8(ctx,obj+PLAYER_LIVE_FLAG))return;
    guest_call(ctx,PSO3_TCardAIAnalysis_SetFlags3C_Thunk,g_u32(ctx,g_u32(ctx,SD3G(-0x42D8))+player*4+0x1C));
}
static void timer3g(CPUState* c,int both){u32 obj=c->gpr[3];g_w32(c,obj+RULER_TIMER_A,0);if(both)g_w32(c,obj+RULER_TIMER_B,0);
    for(unsigned i=0;i<6;i++)guest_call(c,PSO3_TCardRuler_PhaseTimerReset_Thunk,obj+i*RULER_TIMER_SIZE);}
/** Reset the six phase timers and clear both ruler timer values. */
/* 8026D394 PSO3_TCardRuler_PhaseTimerReset_Thunk3: 20 original instructions. */
void port_TCardRuler_PhaseTimerReset_Thunk3(CPUState* ctx){timer3g(ctx,1);}
/** Reset the six phase timers and clear only the first ruler timer value. */
/* 8026D3E4 PSO3_TCardRuler_PhaseTimerReset_Thunk2: 19 original instructions. */
void port_TCardRuler_PhaseTimerReset_Thunk2(CPUState* ctx){timer3g(ctx,0);}
/** Destroy the client through the ruler destructor; free it if the delete flag is positive. */
/* 80272AA8 PSO3_TCardRulerClient_Dtor: 22 original instructions. */
void port_TCardRulerClient_Dtor(CPUState* ctx){destroy3g(ctx,VTABLE_TCardRulerClient,PSO3_TCardRuler_Dtor);}
/** Ruler constructor, then the client vtable and its data pointer. */
/* 80272B00 PSO3_TCardRulerClient_Ctor: 17 original instructions. */
void port_TCardRulerClient_Ctor(CPUState* ctx){u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCardRuler_Ctor);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TCardRulerClient);
    g_w32(ctx,obj,g_u32(ctx,SD3G(-0x6B98)));ctx->gpr[3]=obj;}
/** Test whether assist effect25 has a live field-card entry for the selected player. */
/* 80274308 PSO3_AssistList_GetLiveEffectCode: 48 original instructions. */
void port_AssistList_GetLiveEffectCode(CPUState* ctx){
    u32 obj=ctx->gpr[3],player=ctx->gpr[4];if((s16)player==-1){ctx->gpr[3]=0;return;}
    s32 count=(s32)guest_call(ctx,PSO3_AssistList_Rebuild_802695A4,g_u32(ctx,obj+RULER_ASSIST_LIST));
    for(s32 i=0;i<count;i++)if(guest_call(ctx,PSO3_AssistList_GetEffectCodeAt_8026925C,g_u32(ctx,obj+RULER_ASSIST_LIST),(u32)i)==25){
        u32 base=g_u32(ctx,obj+RULER_CARD_BY_PLAYER+(u32)(s16)player*4);
        for(unsigned k=0;k<8;k++)if(guest_call(ctx,PSO3_AbilityCtx_IsEntryLive,obj,base+FCARD_ENTRIES+k*FCARD_ENTRY_SIZE)){ctx->gpr[3]=1;return;}}
    ctx->gpr[3]=0;
}
/** Count live field cards satisfying group-B attack constraints for the selected SC. */
/* 802777FC PSO3_Attack_TestGroupB: 57 original instructions. */
void port_Attack_TestGroupB(CPUState* ctx){
    u32 obj=ctx->gpr[3],attack=ctx->gpr[4],player=ctx->gpr[5];if((s16)player==-1){ctx->gpr[3]=0;return;}
    u32 base=g_u32(ctx,obj+RULER_CARD_BY_PLAYER+(u32)(s16)player*4);
    if(!base||!guest_call(ctx,PSO3_AbilityCtx_IsEntryLive,obj,base)){ctx->gpr[3]=0;return;}
    u32 rec=guest_call(ctx,PSO3_AbilityCtx_GetRecordById,obj,(u32)g_s16(ctx,base));if(g_u8(ctx,rec+CREC_TYPE)){ctx->gpr[3]=0;return;}
    u32 count=0;for(unsigned i=0;i<8;i++){u32 entry=base+FCARD_ENTRIES+i*FCARD_ENTRY_SIZE;
        if(guest_call(ctx,PSO3_AbilityCtx_IsEntryLive,obj,entry)&&guest_call(ctx,PSO3_Attack_ScanGroupB,obj,attack,(u32)g_s16(ctx,entry)))count++;}
    ctx->gpr[3]=count;
}
/** Destroy the ruler through the object destructor; free it if the delete flag is positive. */
/* 8027927C PSO3_TCardRuler_Dtor: 22 original instructions. */
void port_TCardRuler_Dtor(CPUState* ctx){destroy3g(ctx,VTABLE_TCardRuler,PSO3_TObject_Dtor);}
/** Construct the ruler and clear its five per-player pointer arrays. */
/* 802792D4 PSO3_TCardRuler_Ctor: 35 original instructions. */
void port_TCardRuler_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TCardRuler);g_w32(ctx,obj,g_u32(ctx,SD3G(-0x6B90)));
    const unsigned fields[]={0x1C,0x2C,0x3C,0x4C,0x5C};
    for(unsigned i=0;i<4;i++)for(unsigned k=0;k<5;k++)g_w32(ctx,obj+fields[k]+i*4,0);g_w32(ctx,obj+0x6C,0);ctx->gpr[3]=obj;
}
/* 802810F8 PSO3_CardSlot_IsNextPlayable: 19 original instructions. */
void port_CardSlot_IsNextPlayable(CPUState* ctx){
    u32 obj=ctx->gpr[3],index=g_u32(ctx,obj+CSLOT_NEXT_INDEX)+8,result=0;
    if((s32)index<CSLOT_INDEX_LIMIT)result=guest_call(ctx,PSO3_Table1904_GetByCardIndex,obj,index)!=0;ctx->gpr[3]=result;
}
/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element / card object */
};

/** Refresh the deck help panel's visibility, card text and linked sprite. */
/* 80281980 PSO3_TCardHelpPanel_RefreshForEntry: 95 original instructions. */
void port_TCardHelpPanel_RefreshForEntry(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    if(g_u32(ctx,obj+HELP_ENABLED)){
        guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,g_u32(ctx,obj+HELP_AE_FLAGS_ELEM)+AELAYER_ELEM);
        u32 child=g_u32(ctx,obj+HELP_FRAME);if(child)guest_call(ctx,PSO3_Object_Set130Bit1,child);
        g_w32(ctx,sp+STK_HELP_ENTRY,0);u32 found=guest_call(ctx,PSO3_TCDeckEdit_GetCurrentEntry,obj,sp+STK_HELP_ENTRY);
        if(!found&&(g_u32(ctx,obj+HELP_STATE_FLAGS)&0x3000)){
            child=g_u32(ctx,obj+HELP_DETAIL_PAGE);if(child)guest_call(ctx,PSO3_Object_SetF0Bit4,child);
            child=g_u32(ctx,obj+HELP_LAYOUT_ELEM);if(child)guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,child+AELAYER_ELEM,HELP_SPRITE_SLOT);
        }else if(g_u32(ctx,sp+STK_HELP_ENTRY)&&g_u32(ctx,obj+HELP_DETAIL_PAGE)){
            if(g_u32(ctx,obj+HELP_MODE)==3){s32 pos=(s32)guest_call(ctx,PSO3_LiveCard_GetWheelPosition,g_u32(ctx,sp+STK_HELP_ENTRY));
                guest_call(ctx,pos>0?PSO3_Object_SetFlags40:PSO3_Object_SetFlags20,g_u32(ctx,obj+HELP_DETAIL_PAGE));}
            u32 id=guest_call(ctx,PSO3_Object_GetSignedHalf1cB,g_u32(ctx,sp+STK_HELP_ENTRY));guest_call(ctx,PSO3_TCardHelpPanel_ShowCard,g_u32(ctx,obj+HELP_DETAIL_PAGE),id);
            guest_call(ctx,PSO3_Object_ClearF0Bits,g_u32(ctx,obj+HELP_DETAIL_PAGE));u32 sprite=guest_call(ctx,PSO3_Object_GetField24IfFlag,g_u32(ctx,obj+HELP_DETAIL_PAGE));
            if(sprite)sprite+=0x1C;guest_call(ctx,PSO3_LayoutElem_SetAeSprite,g_u32(ctx,obj+HELP_LAYOUT_ELEM)+AELAYER_ELEM,HELP_SPRITE_SLOT,sprite,0);
        }
    }else{
        if(g_u32(ctx,obj+HELP_NO_ENTRY_FLAG)){
            u32 child=g_u32(ctx,obj+HELP_DETAIL_PAGE);if(child)guest_call(ctx,PSO3_Object_SetF0Bit4,child);
            child=g_u32(ctx,obj+HELP_FRAME);if(child)guest_call(ctx,PSO3_Object_Clear130Bit0,child);
            guest_call(ctx,PSO3_LayoutElem_Clear_8024EEE4,g_u32(ctx,obj+HELP_LAYOUT_ELEM)+AELAYER_ELEM,HELP_SPRITE_SLOT);
        }guest_call(ctx,PSO3_AeFlags4_ClearE0,g_u32(ctx,obj+HELP_AE_FLAGS_ELEM)+AELAYER_ELEM);
    }port_frame_leave(ctx,0x20);
}
/** Copy the 0x100-byte default grid when the first byte is still 0xFF (empty). */
/* 80285F24 PSO3_MapData_FillGridIfEmpty: 13 original instructions. */
void port_MapData_FillGridIfEmpty(CPUState* ctx){if(g_u8(ctx,ctx->gpr[3])==255)guest_call(ctx,SDK_memmove,ctx->gpr[3],ctx->gpr[4],0x100);}
/** Copy the default camera block when all 0x48 bytes are still 0xFF (empty). */
/* 80285F58 PSO3_MapData_FillCameraIfEmpty: 22 original instructions. */
void port_MapData_FillCameraIfEmpty(CPUState* ctx){
    u32 dst=ctx->gpr[3];for(unsigned i=0;i<0x48;i++)if(g_u8(ctx,dst+i)!=255)return;guest_call(ctx,PSO3_Struct48_Copy);
}
/** Clear r9 and run the deck validation. */
/* 8028FBBC PSO3_Deck_Validate_Thunk: 9 original instructions. */
void port_Deck_Validate_Thunk(CPUState* ctx){ctx->gpr[9]=0;guest_call(ctx,PSO3_Deck_Validate);}
/** Update the compact card detail's page count, retaining a minimum of one. */
/* 802908CC PSO3_TCardDetailPage_RefreshPageCount: 24 original instructions. */
void port_TCardDetailPage_RefreshPageCount(CPUState* ctx){
    u32 obj=ctx->gpr[3],card=ctx->gpr[4],count=guest_call(ctx,PSO3_CardInfoPanel_FillCompact,card,0,0);if(!count)count=1;
    g_w32(ctx,obj+DPAGE_PAGE_COUNT,count);if((s32)g_u32(ctx,obj+DPAGE_PAGE)>(s32)count)g_w32(ctx,obj+DPAGE_PAGE,count);ctx->gpr[3]=count;
}
static void play_sound(CPUState* c){guest_call(c,PSO3_SE_Play_80130608,SOUND_PAGE_EDGE,0,0,0);}
/** Change pages with clamping, initiating a flip and sound only at an edge. */
/* 80290ECC PSO3_TCardDetailPage_State2_HandlePageInput: 53 original instructions. */
void port_TCardDetailPage_State2_HandlePageInput(CPUState* ctx){
    u32 obj=ctx->gpr[3],input=g_u32(ctx,obj+DPAGE_INPUT);
    if(input==1){u32 page=g_u32(ctx,obj+DPAGE_PAGE)+1;g_w32(ctx,obj+DPAGE_PAGE,page);
        if((s32)page>(s32)g_u32(ctx,obj+DPAGE_PAGE_COUNT)){g_w32(ctx,obj+DPAGE_PAGE,page-1);guest_call(ctx,PSO3_TCardDetailPage_Set_EC,obj,6);play_sound(ctx);}
        g_w32(ctx,obj+DPAGE_INPUT,0);
    }else if(input==2){u32 page=g_u32(ctx,obj+DPAGE_PAGE)-1;g_w32(ctx,obj+DPAGE_PAGE,page);
        if((s32)page<=0){g_w32(ctx,obj+DPAGE_PAGE,1);guest_call(ctx,PSO3_TCardDetailPage_Set_EC,obj,6);play_sound(ctx);}g_w32(ctx,obj+DPAGE_INPUT,0);}
}
/* 80290FA0 PSO3_TCardDetailPage_State1_HandleOpenInput: 25 original instructions. */
void port_TCardDetailPage_State1_HandleOpenInput(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(g_u32(ctx,obj+DPAGE_INPUT)==1){guest_call(ctx,PSO3_Object_Clear2cSetFloat,obj);guest_call(ctx,PSO3_TCardDetailPage_Set_EC,obj,4);
        g_w32(ctx,obj+DPAGE_INPUT,0);play_sound(ctx);}
}
/** Handle detail-page input and dispatch its current animation state before recounting pages. */
/* 80291004 PSO3_TCardDetailPage_Update: 80 original instructions. */
void port_TCardDetailPage_Update(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(!g_u32(ctx,obj+DPAGE_STATE))return;
    if(!(g_u32(ctx,obj+DPAGE_FLAGS)&8)){
        u32 pad=g_u32(ctx,obj+DPAGE_PAD),next=0;
        if(!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_MAIN+pad*0x50,0x10000)){
            guest_call(ctx,PSO3_TCardDetailPage_RequestPageNext,obj);next=1;}
        if(!next&&!guest_call(ctx,PSO3_ShortCut_IsActive_Thunk)&&guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_MAIN+pad*0x50,0x20000))guest_call(ctx,PSO3_TCardDetailPage_RequestPagePrev,obj);
    }
    u32 state=g_u32(ctx,obj+DPAGE_STATE);const u32 handlers[]={0,PSO3_TCardDetailPage_State1_HandleOpenInput,PSO3_TCardDetailPage_State2_HandlePageInput,PSO3_TCardDetailPage_State3_FadeInFirstPage,PSO3_TCardDetailPage_State4_FlipToNextPage,PSO3_TCardDetailPage_State5_FadeInPage,PSO3_TCardDetailPage_State6_FlipToPrevPage};
    if(state>=1&&state<=6)guest_call(ctx,handlers[state],obj);guest_call(ctx,PSO3_TCardDetailPage_RefreshPageCount,obj,obj+DPAGE_CUR);
}
/** Show a new card immediately on first opening or schedule the correct page transition. */
/* 80291144 PSO3_TCardHelpPanel_ShowCard: 52 original instructions. */
void port_TCardHelpPanel_ShowCard(CPUState* ctx){
    u32 obj=ctx->gpr[3],card=ctx->gpr[4];
    if(!g_u32(ctx,obj+DPAGE_STATE)){
        g_w16(ctx,obj+DPAGE_CUR_CARD,card);g_w8(ctx,obj+DPAGE_CUR,g_u32(ctx,obj+DPAGE_MODE_SRC));guest_call(ctx,PSO3_TCardDetailPage_RefreshPageCount,obj,obj+DPAGE_CUR);
        set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-CP_F32_0));store_fpr_f32(ctx,obj+DPAGE_FLOAT_CC,0);guest_call(ctx,PSO3_TCardDetailPage_Set_EC,obj,3);
    }else if((u32)g_s16(ctx,obj+DPAGE_NEXT_CARD)!=card){
        g_w16(ctx,obj+DPAGE_NEXT_CARD,card);g_w8(ctx,obj+DPAGE_NEXT,g_u32(ctx,obj+DPAGE_MODE_SRC));guest_call(ctx,PSO3_TCardDetailPage_RefreshPageCount,obj,obj+DPAGE_NEXT);
        u32 state=g_u32(ctx,obj+DPAGE_STATE);
        if(state==1||state==3||state==4)guest_call(ctx,PSO3_TCardDetailPage_Set_EC,obj,4);
        else if(state==2||state==5||state==6)guest_call(ctx,PSO3_TCardDetailPage_Set_EC,obj,6);g_w32(ctx,obj+DPAGE_INPUT,3);
    }
}
/** Count the leading valid card ids (1..0x2F0) of a list, at most 50. */
/* 802A1778 PSO3_List_CountValidCards: 15 original instructions. */
void port_List_CountValidCards(CPUState* ctx){
    u32 obj=ctx->gpr[3],count=0;for(;count<CLIST_MAX;count++){s32 id=g_s16(ctx,obj+CLIST_IDS+count*2);if(id<=0||id>CARD_ID_LAST)break;}ctx->gpr[3]=count;
}
/** Draw an environment-mapped player using a temporary material and preserved render attributes. */
/* 802A5358 PSO3_TObjPlayer_DrawEnvMappedWithMaterial: 70 original instructions. */
void port_TObjPlayer_DrawEnvMappedWithMaterial(CPUState* ctx){
    u32 obj=ctx->gpr[4],material=ctx->gpr[5],sp=port_frame_enter(ctx,0x50);
    f64 saved=ctx->fpr[31],paired=ctx->ps1[31];ctx->fpr[31]=ctx->fpr[1];
    const s32 src[]={-0x3194,-0x319C,-0x31A0},tmp[]={-0x58A8,-0x58A4,-0x58A0};
    for(unsigned i=0;i<3;i++)g_w32(ctx,SD3G(tmp[i]),g_u32(ctx,SD3G(src[i])));
    g_w32(ctx,SD3G(-0x3194),g_u32(ctx,SD3G(-0x3194))|0x10);set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-CP_F32_1));
    if(!(ctx->fpr[31]>=ctx->fpr[0]))guest_call(ctx,PSO3_Nj_SetConstantAttr_8038D51C,0xFFFFFFFF,0x800);
    store_fpr_f32(ctx,sp+STK_ENV_SCALE,31);set_fpr_single(ctx,2,g_f32(ctx,GUEST_R2-CP_F32_1_255));ctx->fpr[1]=read_f64(ctx,G_BIAS_8041EEA8);
    for(unsigned i=0;i<3;i++){u32 at=sp+STK_ENV_CVT+i*8;g_w32(ctx,at,F64_INT_BIAS_HI);
        g_w32(ctx,at+4,(u32)g_s16(ctx,material+ENVTINT_REC_COLOR+i*2)^SIGN_FLIP);
        ctx->fpr[0]=read_f64(ctx,at);set_fpr_single(ctx,0,ctx->fpr[0]-ctx->fpr[1]);set_fpr_single(ctx,0,ctx->fpr[2]*ctx->fpr[0]);store_fpr_f32(ctx,sp+STK_ENV_RGB+i*4,0);}
    guest_call(ctx,PSO3_Nj_SetConstantMaterial_8038D528,sp+STK_ENV_SCALE);guest_call(ctx,PSO3_TObjPlayer_DrawEnvMapped_800CDBDC,obj);
    for(unsigned i=1;i<3;i++)g_w32(ctx,SD3G(src[i]),g_u32(ctx,SD3G(tmp[i])));
    g_w32(ctx,SD3G(src[0]),g_u32(ctx,SD3G(tmp[0])));
    union{f32 f;u32 u;}p={(f32)paired};if(!(p.u&0x7F800000)&&(p.u&0x7FFFFF))p.u=0;
    ctx->fpr[31]=saved;ctx->ps1[31]=p.f;port_frame_leave(ctx,0x50);
}
/** Store the motion flag from r4, then draw the motion object. */
/* 802A5470 PSO3_TCardObj_SetMotionFlagAndDraw: 14 original instructions. */
void port_TCardObj_SetMotionFlagAndDraw(CPUState* ctx){u32 obj=ctx->gpr[3];g_w32(ctx,obj+0x34,ctx->gpr[4]);guest_call(ctx,PSO3_TObjMotion_SetMotionFlag80_800A0A54,obj);guest_call(ctx,PSO3_TObjMotion_DrawWithCallback_800A0608,obj);}
static void remove_result3g(CPUState* c,u32 obj){u32 child=g_u32(c,obj+RESULT_CHILD);if(child){guest_call(c,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(c,obj+RESULT_CHILD,0);}}
static void result3g(CPUState* c,int personal){
    u32 obj=c->gpr[3];if(guest_call(c,PSO3_TCCMenuSeqBase_IsStateJustChanged,obj)){
        remove_result3g(c,obj);g_w32(c,obj+RESULT_CHILD,guest_call(c,personal?PSO3_TCCAdBattleResult_Person_Create:PSO3_TCCAdBattleResult_Team_Create,obj));}
    if(!g_u32(c,obj+RESULT_CHILD)){guest_call(c,PSO3_TCCMenuSeqBase_SetState,obj,7);return;}
    if(guest_call(c,PSO3_Scene_IsCardBattle_8022D79C)){
        u32 frames=guest_call(c,PSO3_GetCardAnim_GetStageFrames,1),child=g_u32(c,obj+RESULT_CHILD);
        guest_call(c,g_u32(c,g_u32(c,child+OBJ_VTABLE)+0x24),child,frames-g_u32(c,obj+RESULT_FRAMES));
        if((s32)g_u32(c,obj+RESULT_FRAMES)>(s32)frames){child=g_u32(c,obj+RESULT_CHILD);guest_call(c,g_u32(c,g_u32(c,child+OBJ_VTABLE)+0x20),child);}
    }
    if(!guest_call(c,PSO3_TCCMenuSeqBase_IsCloseRequested,g_u32(c,obj+RESULT_CHILD)))return;
    int done=0;if(guest_call(c,PSO3_Scene_IsCardBattle_8022D79C)){
        u32 frames=guest_call(c,PSO3_GetCardAnim_GetStageFrames,1);done=(s32)g_u32(c,obj+RESULT_FRAMES)>(s32)frames;}
    if(personal&&!done)done=!guest_call(c,PSO3_Object_GetBit2_30,g_u32(c,obj+RESULT_CHILD));
    if(done){guest_call(c,PSO3_TPostBattleOutcome_BuildRewardQueue,obj);guest_call(c,PSO3_TCCMenuSeqBase_SetState,obj,4);}
    else guest_call(c,PSO3_TCCMenuSeqBase_SetState,obj,personal?2:3);remove_result3g(c,obj);
}
/** Alternate battle-result state: personal result window. */
/* 802A6E74 PSO3_TPostBattleOutcome_State3_BattleResultAlt: 81 original instructions. */
void port_TPostBattleOutcome_State3_BattleResultAlt(CPUState* ctx){result3g(ctx,1);}
/** Battle-result state: team result window. */
/* 802A6FB8 PSO3_TPostBattleOutcome_State2_BattleResult: 77 original instructions. */
void port_TPostBattleOutcome_State2_BattleResult(CPUState* ctx){result3g(ctx,0);}
/** Delay thirteen updates before issuing mark-done to the active action client. */
/* 802B57CC PSO3_TCardReqMarkDone_UpdateSendAfterDelay: 39 original instructions. */
void port_TCardReqMarkDone_UpdateSendAfterDelay(CPUState* ctx){
    u32 obj=ctx->gpr[3],state=g_u32(ctx,obj+MARKDONE_STATE);if(state==0){u32 active=guest_call(ctx,PSO3_ActionList_FindActive,obj);
        guest_call(ctx,g_u32(ctx,g_u32(ctx,active+ACTOBJ_VTABLE)+0x74),active);}
    else if(state==1){g_w32(ctx,obj+MARKDONE_DELAY,g_u32(ctx,obj+MARKDONE_DELAY)+1);if((s32)g_u32(ctx,obj+MARKDONE_DELAY)>MARKDONE_DELAY_LIMIT){
        g_w32(ctx,obj+MARKDONE_DELAY,0);g_w32(ctx,obj+MARKDONE_STATE,2);u32 active=guest_call(ctx,PSO3_ActionList_FindActive,obj);guest_call(ctx,PSO3_CardClient_IssueRequest,active,0);}}
    else if(state==2)g_w32(ctx,obj+MARKDONE_STATE,3);
}
/** Check list closure with its delayed-close and pending-operation flags. */
/* 802B94CC PSO3_TFileBrowserList_IsClosedWithFlags: 45 original instructions. */
void port_TFileBrowserList_IsClosedWithFlags(CPUState* ctx){
    u32 obj=ctx->gpr[3];if(guest_call(ctx,PSO3_TFileBrowserList_IsClosed,g_u32(ctx,obj+FBL_LIST))){
        g_w32(ctx,obj+FBL_CLOSE_WAIT,g_u32(ctx,obj+FBL_CLOSE_WAIT)+1);
        if(guest_call(ctx,PSO3_Object_Get34B,g_u32(ctx,obj+FBL_LIST))&&(s32)g_u32(ctx,obj+FBL_CLOSE_WAIT)>FBL_WAIT_FLAGGED){ctx->gpr[3]=0;return;}
        if((s32)g_u32(ctx,obj+FBL_CLOSE_WAIT)>FBL_WAIT_PLAIN){ctx->gpr[3]=0;return;}}
    if(!g_u32(ctx,obj+FBL_BUSY)&&guest_call(ctx,PSO3_Field28_Bit1_Thunk6,obj)&&guest_call(ctx,PSO3_Field28AndWord0Check,obj))ctx->gpr[3]=0;else ctx->gpr[3]=1;
}
/** Return the battle-stats entry for index r4 (0..49), or 0. */
/* 802C5CAC PSO3_GetBattleStats_Thunk3: 24 original instructions. */
void port_GetBattleStats_Thunk3(CPUState* ctx){
    s32 index=(s32)ctx->gpr[4];u32 stats=guest_call(ctx,PSO3_GetBattleStats);ctx->gpr[3]=stats&&index>=0&&index<BSTATS_ENTRY_MAX?stats+BSTATS_ENTRIES+(u32)index*BSTATS_ENTRY_SIZE:0;
}
/* CardClient fields (named in readability round 3). */
enum {
    PLAYER_RANK_KEY = 0x10,   /* s32 player record rank value (-1 = unranked) */
};

/** True when enough valid player entries have a ranked record and the global entry equals 3. */
/* 802C6380 PSO3_CardClient_IsPlayerEntryValidAndRank: 35 original instructions. */
void port_CardClient_IsPlayerEntryValidAndRank(CPUState* ctx){
    s32 count=0;for(unsigned i=0;i<4;i++)if(guest_call(ctx,PSO3_Battle_IsPlayerEntryValid,i)){
        u32 rec=guest_call(ctx,PSO3_CardClient_GetField18C,i);if(rec&&(s32)g_u32(ctx,rec+PLAYER_RANK_KEY)!=-1)count++;}
    s32 expected=(s32)guest_call(ctx,PSO3_Table_CountByFlagSum);ctx->gpr[3]=count>=expected&&guest_call(ctx,PSO3_Global_GetSignedEntry7)==3;
}
static void jitter3g(CPUState* c,u32 sp,unsigned scratch,u32 obj,unsigned coord,int vertical){
    u32 random=guest_call(c,SDK_rand);g_w32(c,sp+scratch+4,random^SIGN_FLIP);g_w32(c,sp+scratch,F64_INT_BIAS_HI);
    if(vertical){c->fpr[3]=read_f64(c,G_BIAS_80422708);set_fpr_single(c,2,g_f32(c,GUEST_R2-CP_F32_2POW_M15));c->fpr[0]=read_f64(c,sp+scratch);
        set_fpr_single(c,1,g_f32(c,GUEST_R2-CP_F32_15));set_fpr_single(c,3,c->fpr[0]-c->fpr[3]);set_fpr_single(c,0,g_f32(c,obj+coord));
        set_fpr_single(c,2,c->fpr[2]*c->fpr[3]);lf_fma(c,0,1,2,0,1,0,0);
    }else{c->fpr[1]=read_f64(c,G_BIAS_80422708);set_fpr_single(c,3,g_f32(c,GUEST_R2-CP_F32_2POW_M15));c->fpr[0]=read_f64(c,sp+scratch);
        set_fpr_single(c,2,g_f32(c,GUEST_R2-CP_F32_HALF));set_fpr_single(c,4,c->fpr[0]-c->fpr[1]);set_fpr_single(c,1,g_f32(c,GUEST_R2-CP_F32_10));
        set_fpr_single(c,0,g_f32(c,obj+coord));lf_fma(c,2,3,4,2,1,1,0);lf_fma(c,0,1,2,0,1,0,0);}
    store_fpr_f32(c,obj+coord,0);
}
/** Construct randomized damage feedback with four RNG draws and a category-specific animation. */
/* 802D07B8 PSO3_Effect_SpawnRandomClipPlayer: 141 original instructions. */
void port_Effect_SpawnRandomClipPlayer(CPUState* ctx){
    u32 obj=ctx->gpr[3],data=ctx->gpr[5],pos=ctx->gpr[6],kind=ctx->gpr[7],base=ctx->gpr[8],value=ctx->gpr[9],mode=ctx->gpr[10];
    u32 offset=g_u32(ctx,ctx->gpr[1]+STK_FX_OFFSET_IN),sp=port_frame_enter(ctx,0x40);guest_call(ctx,PSO3_TObject_Ctor_80134A60);
    g_w32(ctx,obj+OBJ_VTABLE,G_DRAWCALLBACK_VTABLE);g_w32(ctx,obj+FX_MODE,mode);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+FX_POS,pos);
    if(offset)guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+FX_OFFSET,offset);else{
        set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-CP_F32_M1));store_fpr_f32(ctx,obj+FX_OFFSET,0);store_fpr_f32(ctx,obj+FX_OFFSET+4,0);store_fpr_f32(ctx,obj+FX_OFFSET+8,0);}
    jitter3g(ctx,sp,STK_FX_JIT_X,obj,FX_POS,0);jitter3g(ctx,sp,STK_FX_JIT_Y,obj,FX_POS+4,1);jitter3g(ctx,sp,STK_FX_JIT_Z,obj,FX_POS+8,0);
    if(!kind){set_fpr_single(ctx,1,g_f32(ctx,obj+FX_POS+4));set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-CP_F32_5));set_fpr_single(ctx,0,ctx->fpr[1]+ctx->fpr[0]);store_fpr_f32(ctx,obj+FX_POS+4,0);}
    g_w32(ctx,obj+FX_KIND,kind);u32 random=guest_call(ctx,SDK_rand);g_w32(ctx,sp+STK_FX_RAND_LO,random^SIGN_FLIP);
    ctx->fpr[3]=read_f64(ctx,G_BIAS_80422708);g_w32(ctx,sp+STK_FX_RAND_HI,F64_INT_BIAS_HI);set_fpr_single(ctx,1,g_f32(ctx,GUEST_R2-CP_F32_2POW_M15));
    ctx->fpr[2]=read_f64(ctx,sp+STK_FX_RAND_HI);set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-CP_F32_8));set_fpr_single(ctx,2,ctx->fpr[2]-ctx->fpr[3]);
    set_fpr_single(ctx,1,ctx->fpr[1]*ctx->fpr[2]);set_fpr_single(ctx,0,ctx->fpr[0]*ctx->fpr[1]);lf_fctiw(ctx,0,0,1);
    u64 bits=lf_f64bits(ctx->fpr[0]);g_w32(ctx,sp+STK_FX_CVT_FCTIW,(u32)(bits>>32));g_w32(ctx,sp+STK_FX_CVT_FCTIW+4,(u32)bits);
    g_w32(ctx,obj+FX_VALUE_A,base+(u32)bits);g_w32(ctx,obj+FX_VALUE_B,value);g_w32(ctx,obj+FX_DATA,data);
    u32 animation=mode==6?0x474:mode==5?0x45A:kind?0x461:0x469,res=guest_call(ctx,PSO3_BattleRes_GetLazy_802255C4,12,1),clip=0;
    if(res){clip=guest_call(ctx,PSO3_SysAlloc_8002C654,0x88);if(clip)clip=guest_call(ctx,PSO3_TAeAnimClipPlayer_Ctor2_8024F838,clip,res,animation,0x10,1);}
    g_w32(ctx,obj+FX_CLIP,clip);ctx->gpr[3]=obj;port_frame_leave(ctx,0x40);
}
