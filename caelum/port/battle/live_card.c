/* Battle batch11: shared PAL battle setup, card inventory and results.
 * Guest structures remain big-endian; one code path serves all source discs. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
/* Offsets shared by the functions below.  B11_OBJECT_*: TObject header (word 0 = flags/class
 * word, +0x18 = vtable).  B11_CARD_*: live card object fields.  B11_RECORD_*: fields of a
 * card-table record (0x128 bytes): +0x91 disabled flag, +0x93 rank (0..14, 12/13 = special). */
enum { B11_OBJECT_FLAGS=0, B11_OBJECT_VTABLE=0x18,
       B11_CARD_ID=0x1C, B11_CARD_NAME=0x34, B11_CARD_KIND=0x33,
       B11_RECORD_RANK=0x93, B11_RECORD_DISABLED=0x91 };
/* Same names as the other files use for the same class fields (TCCAeObjCard / CardBase and the card record). */
enum { CARDBASE_FRAME_LIMIT=0x1E, CARDBASE_PENDING_UPDATE=0x20, CARDBASE_FRAME=0x24, CARDBASE_ALPHA=0x28,
       CCAE_CARD_LAYER=0x2C, CARDBASE_STATE=0x32, CCAE_CARD_TEXTURE=0x38, CARDOBJ_OUT=0x3C,
       CARDOBJ_COUNT_A=0x40, CARDOBJ_COUNT_B=0x44, CARDOBJ_PAGE=0x46,
       CARDREC_TYPE=0x44, REC_SHORT_JP=0xB4, REC_SHORT_EN=0xBF };
static void set_fpr(CPUState* ctx,float value){ctx->fpr[1]=value;ctx->ps1[1]=value;}
static void float_store11(CPUState* ctx,u32 at,float value){g_w32(ctx,at,lf_f32bits(value));}
/* Original aggregate copies read each pair before either store (also for overlap). */
static void word_pair11(CPUState* ctx,u32 destination,u32 source){
    u32 first=g_u32(ctx,source),second=g_u32(ctx,source+4);
    g_w32(ctx,destination,first);g_w32(ctx,destination+4,second);
}

/** 802C6778 PSO3_Battle_ZeroAndMoveA (55 instructions).
 * No arguments: reset rule/player configuration records and copy mode-specific defaults. No result. */
void port_Battle_ZeroAndMoveA(CPUState* ctx){
    const u32 config=G_RULE_MENU_BLOCK;enum { DEFAULT_RULES=0x124, ACTIVE_SLOT=0x11C, RULE_A=0x698, RULE_B=0x6CC, BLOCK_A_SIZE=0x138, BLOCK_B=0x138, BLOCK_B_SIZE=0x230 };
    /* Clear the two config blocks (0x138 and 0x230 bytes). */
    guest_call(ctx,SDK_memset,config,0,BLOCK_A_SIZE);
    guest_call(ctx,SDK_memset,config+BLOCK_B,0,BLOCK_B_SIZE);
    /* Copy 0x14 bytes of default rules; the card-battle table differs from the other one. */
    u32 defaults=guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)?G_RULE_DEFAULTS_CARD:G_RULE_DEFAULTS_OTHER;
    guest_call(ctx,SDK_memmove,config+DEFAULT_RULES,defaults,0x14);
    /* Clear flag bits 1, 2 and 0 of the mode word step by step (the original stores each). */
    u32 flags=g_u32(ctx,G_RULE_MENU_FLAGS);
    g_w32(ctx,G_RULE_MENU_FLAGS,flags&~2u);
    g_w32(ctx,G_RULE_MENU_FLAGS,flags&~6u);g_w32(ctx,config+ACTIVE_SLOT,0);
    g_w32(ctx,G_RULE_MENU_FLAGS,flags&~7u);
    /* Copy the two 0x34-byte rule records. */
    guest_call(ctx,SDK_memmove,config+RULE_A,G_RULEMENU_BASE_SRC,0x34);
    defaults=guest_call(ctx,PSO3_Scene_IsCardBattle_Thunk3);
    guest_call(ctx,SDK_memmove,config+RULE_B,defaults,0x34);
}

/** 8022D0C4 PSO3_BattleEvent_ApplyPlayerConfigs (56 instructions).
 * Decode event r3 and apply four player configs, controller fields and character sides; refresh players. No result. */
void port_BattleEvent_ApplyPlayerConfigs(CPUState* ctx){
    enum { MIRROR_CONFIG=0x18C, MIRROR_VALUE=0x24, MIRROR_SIDE=0x20, EVENT_STRIDE=0x58, EVENT_CONFIG=0xC, EVENT_VALUE=0x1C, EVENT_CARD_ID=0x20 };
    /* The event holds four player records of EVENT_STRIDE bytes; byte-swap it to host order first. */
    u32 event=ctx->gpr[3];guest_call(ctx,PSO3_ByteSwap16At2And32Alt37,event);
    for(u32 player=0;player<4;player++){
        u32 slot=G_PLAYER_TABLE+player*4,mirror=g_u32(ctx,slot),record=event+player*EVENT_STRIDE;
        if(!mirror)continue;
        /* Copy config and value into the player mirror and register the value with the ruler client. */
        guest_call(ctx,PSO3_BattleEventRec_CopyB,mirror+MIRROR_CONFIG,record+EVENT_CONFIG);
        g_w32(ctx,g_u32(ctx,slot)+MIRROR_VALUE,g_u32(ctx,record+EVENT_VALUE));
        guest_call(ctx,PSO3_Object_Store78,g_u32(ctx,G_CARD_RULER_CLIENT),player,g_u32(ctx,g_u32(ctx,slot)+MIRROR_VALUE));
        /* The record's card decides the character side (only sides 0 and 1 are valid). */
        u32 card=guest_call(ctx,PSO3_CardTable_GetRecordById_Thunk_8022C7C0,(u32)g_s16(ctx,record+EVENT_CARD_ID));
        if(card){s32 side=g_s8(ctx,card+CARDREC_TYPE);if(side==0||side==1)g_w32(ctx,g_u32(ctx,slot)+MIRROR_SIDE,(u32)side);}
    }
    guest_call(ctx,PSO3_Battle_RefreshAllPlayers);
}

/** 801BC380 PSO3_ScreenFlash_UpdatePulse (58 instructions).
 * Update pulsing screen-flash colors; r3=0 clears enabled bit,1 sets it, other values leave it. No result. */
void port_ScreenFlash_UpdatePulse(CPUState* ctx){
    enum { PHASE_STEP=0xCCC, WHITE_STRIDE=0x18, WHITE_COLOR=0x14, BLACK_STRIDE=0x10, BLACK_COLOR=0xC };
    u32 enabled=ctx->gpr[3],phase=g_u32(ctx,G_SCREEN_FLASH_PULSE_PHASE);
    /* wave = 1.0 + cos(phase) (r2-0x4E94 = f32 1.0) */
    guest_call(ctx,PSO3_Nj_Cos_8038479C,phase);
    float wave=(float)(g_f32(ctx,GUEST_R2-0x4E94)+ctx->fpr[1]);
    /* pulse = wave*0.25 + 0.5 (r2-0x4E88 = f32 0.25, r2-0x4E8C = f32 0.5), fused multiply-add as the original. */
    double pulse=ctx->fpr[31],fused;
    if(ppc_fma(ctx,wave,g_f32(ctx,GUEST_R2-0x4E88),g_f32(ctx,GUEST_R2-0x4E8C),true,false,false,&fused))pulse=fused;
    /* Advance the phase by 0xCCC angle units. */
    g_w32(ctx,G_SCREEN_FLASH_PULSE_PHASE,g_u32(ctx,G_SCREEN_FLASH_PULSE_PHASE)+PHASE_STEP);
    /* White alpha = 255*pulse (r2-0x4E84 = f32 255.0), black alpha = 178*pulse (r2-0x4E80 = f32 178.0). */
    set_fpr(ctx,(float)(g_f32(ctx,GUEST_R2-0x4E84)*pulse));
    u32 white=(guest_call(ctx,SDK___cvt_fp2unsigned)<<24)|0xFFFFFF;
    set_fpr(ctx,(float)(g_f32(ctx,GUEST_R2-0x4E80)*pulse));
    u32 black=guest_call(ctx,SDK___cvt_fp2unsigned)<<24;
    /* Write the colors into the four flash vertices (white overlay and black vertex table). */
    for(u32 i=0;i<4;i++){
        g_w32(ctx,G_SCREEN_FLASH_WHITE_VERTS+i*WHITE_STRIDE+WHITE_COLOR,white);
        g_w32(ctx,G_SCREEN_FLASH_VERTS+i*BLACK_STRIDE+BLACK_COLOR,black);
    }
    /* r3 == 0 clears the enabled bit (4), r3 == 1 sets it. */
    if(enabled==0)g_w32(ctx,G_SCREEN_FLASH_FLAGS,g_u32(ctx,G_SCREEN_FLASH_FLAGS)&~4u);
    else if(enabled==1)g_w32(ctx,G_SCREEN_FLASH_FLAGS,g_u32(ctx,G_SCREEN_FLASH_FLAGS)|4u);
}

/** 802F10AC PSO3_LiveCard_BaseInit (53 instructions).
 * Construct live-card base r3 with parent r4/card ID r5. Return object; select name by language and clamp kind. */
void port_LiveCard_BaseInit(CPUState* ctx){
    u32 card=ctx->gpr[3],id=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor);
    /* Base object setup: vtable, class word, default field values (+0x28 = f32 1.0). */
    g_w32(ctx,card+B11_OBJECT_VTABLE,VTABLE_TCCAeObjCardBase);
    g_w32(ctx,card+B11_OBJECT_FLAGS,g_u32(ctx,SMALL_DATA(-0x66BC)));
    g_w32(ctx,card+CCAE_CARD_LAYER,0);g_w32(ctx,card+CCAE_CARD_TEXTURE,0);g_w32(ctx,card+CARDOBJ_OUT,0);
    g_w16(ctx,card+0x30,0xFFFF);g_w32(ctx,card+CARDBASE_PENDING_UPDATE,1);g_w16(ctx,card+CARDBASE_FRAME_LIMIT,10);
    g_w16(ctx,card+B11_CARD_ID,id);g_w8(ctx,card+CARDBASE_STATE,3);g_w16(ctx,card+CARDBASE_FRAME,0);
    float_store11(ctx,card+CARDBASE_ALPHA,g_f32(ctx,GUEST_R2-0x3088));g_w32(ctx,card+B11_CARD_NAME,0);
    /* Look the card up: the name pointer is the language-dependent string inside the record, and the
     * kind byte is the record rank clamped to 0..14. */
    u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)g_s16(ctx,card+B11_CARD_ID));
    if(record){
        g_w32(ctx,card+B11_CARD_NAME,record+(g_u32(ctx,G_GAME_FONT_SINGLE_BYTE_OK)?REC_SHORT_EN:REC_SHORT_JP));
        s32 kind=g_s8(ctx,record+B11_RECORD_RANK);
        g_w8(ctx,card+B11_CARD_KIND,(kind<0||kind>=15)?0:(u32)kind);
    }
    ctx->gpr[3]=card;
}

/* TCCAeObjCard fields (named in readability round 3). */
enum {
    CAEOBJCARD_STATE = 0x48,   /* u8 state, 1 = counted card */
};

/** 802F0A04 PSO3_LiveCard_ActionInit (57 instructions).
 * Construct action card r3: parent r4,slot r5,id r6,fields r7/r8/r9,character r10. Return card. */
void port_LiveCard_ActionInit(CPUState* ctx){
    enum { CARDOBJ_FLAGS=0x49, ACTION_SLOT=0x4A };
    u32 card=ctx->gpr[3],parent=ctx->gpr[4],slot=ctx->gpr[5],id=ctx->gpr[6];
    u32 field7=ctx->gpr[7],field8=ctx->gpr[8],field9=ctx->gpr[9],character=ctx->gpr[10];
    /* Run the base constructor, then switch to the action-card vtable and store the slot and field arguments. */
    guest_call(ctx,PSO3_LiveCard_BaseInit,card,parent,id);
    g_w32(ctx,card+B11_OBJECT_VTABLE,VTABLE_TCCAeObjCard);g_w32(ctx,card,g_u32(ctx,G_TCCAE_OBJ_CARD_BASE_VTABLE_PTR));
    g_w8(ctx,card+ACTION_SLOT,slot);g_w16(ctx,card+CARDOBJ_COUNT_B,field9);g_w16(ctx,card+CARDOBJ_COUNT_A,field8);g_w16(ctx,card+CARDOBJ_PAGE,field7);
    g_w8(ctx,card+CAEOBJCARD_STATE,0);g_w8(ctx,card+CARDOBJ_FLAGS,0);
    /* CARDOBJ_FLAGS bit 2: card unusable by the character; bit 0x10: special rank 12/13. */
    u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)(s32)(s16)id);
    if(record){
        if((s16)character>0){
            u32 controller=guest_call(ctx,PSO3_GetBattleController4414_8022B82C);
            if(!guest_call(ctx,PSO3_Card_IsUsableByChar,controller,(u32)(s32)(s16)id,character))g_w8(ctx,card+CARDOBJ_FLAGS,g_u8(ctx,card+CARDOBJ_FLAGS)|2);
        }
        s32 kind=g_s8(ctx,record+B11_RECORD_RANK);
        if(kind==12||kind==13)g_w8(ctx,card+CARDOBJ_FLAGS,g_u8(ctx,card+CARDOBJ_FLAGS)|0x10);
    }
    ctx->gpr[3]=card;
}

/** 802D2C80 PSO3_Scenario_CreateChapterObject (51 instructions).
 * No arguments: prepare current story chapter object, replace when needed and update area side. No result. */
void port_Scenario_CreateChapterObject(CPUState* ctx){
    enum { CHAPTER_OBJECT=0x84, SCENARIO_TABLE=0x1C, CHAPTER_OBJECT_SIZE=0x20 };
    /* Only in story mode and only with a current scenario. */
    if(!guest_call(ctx,PSO3_Battle_Is440cEq2))return;
    u32 scenario=guest_call(ctx,PSO3_Scenario_GetCurrent);if(!scenario)return;
    guest_call(ctx,PSO3_Object_InitFields54,scenario+SCENARIO_TABLE);
    if(guest_call(ctx,PSO3_Deck_AssignIdIfBattleMode2)){
        u32 chapter=g_u32(ctx,scenario+CHAPTER_OBJECT);
        if(chapter){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,chapter);g_w32(ctx,scenario+CHAPTER_OBJECT,0);}
    }
    /* Allocate a fresh chapter object (0x20 bytes) when there is none. */
    if(!g_u32(ctx,scenario+CHAPTER_OBJECT)){
        u32 chapter=guest_call(ctx,PSO3_Heap_Alloc_80134514,CHAPTER_OBJECT_SIZE);
        if(chapter)chapter=guest_call(ctx,PSO3_ScenarioChapter_Ctor,chapter,scenario);
        g_w32(ctx,scenario+CHAPTER_OBJECT,chapter);
    }
    guest_call(ctx,PSO3_Scenario_GrantRewardOrFlag);
    /* Area side: 1 when the story-side word is set, else 2 in battle mode 2, otherwise 0. */
    u32 side=1;
    if(g_u32(ctx,G_STORY_SIDE_WORD)==0)side=guest_call(ctx,PSO3_Scenario_GetCurrentIfBattleMode2Alt)?2:0;
    guest_call(ctx,PSO3_AreaState_SetField0,0,side);
}

/** 802CFED8 PSO3_Effect_CreateClipPlayerFromBattleResAlt (63 instructions).
 * Construct effect r3,parent r4,owner r5,clip r6,delay r7,value r8,out-handle r9. Return object; consumes rand once. */
void port_Effect_CreateClipPlayerFromBattleResAlt(CPUState* ctx){
    enum { EFFECT_OWNER=0x1C, EFFECT_DELAY=0x20, EFFECT_VALUE=0x24, EFFECT_PLAYER=0x28, EFFECT_PLAYER_SIZE=0x88 };
    u32 effect=ctx->gpr[3],owner=ctx->gpr[5],clip=ctx->gpr[6],delay=ctx->gpr[7],value=ctx->gpr[8],output=ctx->gpr[9];
    u32 sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_TObject_Ctor);
    g_w32(ctx,effect+B11_OBJECT_VTABLE,G_FXQUEUE_VTABLE);
    /* Random start jitter: rand() converted to double through the 0x43300000 bias trick (stack slots
     * sp+8..sp+0x14 hold the int-to-double and double-to-int temporaries), scaled by
     * r2-0x3548 (f32 2^-15) and r2-0x34F4 (f32 8.0), then truncated and added to the delay. */
    u32 random=guest_call(ctx,SDK_rand);
    g_w32(ctx,sp+0xC,random^0x80000000);g_w32(ctx,sp+8,0x43300000);
    double biased=lf_f64(((u64)0x43300000<<32)|(random^0x80000000));
    double bias=lf_f64(((u64)g_u32(ctx,G_BIAS_80422708)<<32)|g_u32(ctx,0x8042270C));
    float random_value=(float)(biased-bias);
    float scaled=(float)(g_f32(ctx,GUEST_R2-0x3548)*random_value);
    ctx->fpr[0]=(float)(g_f32(ctx,GUEST_R2-0x34F4)*scaled);
    u64 bits=lf_f64bits(ctx->fpr[0]),converted;
    if(ppc_fctiw(ctx,ctx->fpr[0],true,&converted))bits=converted;
    g_w32(ctx,sp+0x10,(u32)(bits>>32));g_w32(ctx,sp+0x14,(u32)bits);
    g_w32(ctx,effect+EFFECT_DELAY,delay+(u32)bits);g_w32(ctx,effect+EFFECT_VALUE,value);g_w32(ctx,effect+EFFECT_OWNER,owner);
    /* Create the clip player from battle resource package 12 (0x88-byte object). */
    u32 resources=guest_call(ctx,PSO3_BattleRes_GetLazy_802255C4,12,1),player=0;
    if(resources){player=guest_call(ctx,PSO3_SysAlloc_8002C654,EFFECT_PLAYER_SIZE);if(player)player=guest_call(ctx,PSO3_TAeAnimClipPlayer_Ctor2_8024F838,player,resources,clip,0x10,1);}
    g_w32(ctx,effect+EFFECT_PLAYER,player);if(output)g_w32(ctx,output,player);
    ctx->gpr[3]=effect;port_frame_leave(ctx,0x30);
}

/** 802CBF60 PSO3_Scenario_GetDirName (50 instructions).
 * No arguments: format the active scenario/free-battle directory into the shared path buffer and return it. */
void port_Scenario_GetDirName(CPUState* ctx){
    /* Story mode: directory by story side, chapter = deck id + 1.  Otherwise free battle (chapter -1). */
    s32 chapter=-1;u32 directory;
    if(guest_call(ctx,PSO3_Battle_Is440cEq2)){
        directory=g_u32(ctx,G_STORY_SIDE_WORD)?G_STR_SNR_DARK:G_STR_SNR_HERO;
        chapter=(s32)(guest_call(ctx,PSO3_DeckID_GetIfBattleMode2,directory)+1);
    }else directory=guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)?G_STR_BATTLE_ON:G_STR_BATTLE_OFF;
    /* Format into the shared 0x804F5D78 buffer and return it. */
    ctx->cr &= ~(1u<<25); /* Integer-only sprintf varargs. */
    guest_call(ctx,SDK_sprintf,G_MAPBIN_SCRATCH_PATH,chapter>0?G_STR_PCT_S_PCT_S_PCT_02D:G_STR_PCT_S_PCT_S_24AC,G_STR_SCENARIO,directory,(u32)chapter);
    ctx->gpr[3]=G_MAPBIN_SCRATCH_PATH;
}

/** 802BD2B4 PSO3_TCAeLayDiceCharge_Ctor (48 instructions).
 * Construct dice-charge layer r3 with inherited r4/r5; initialize charge counters and sprite state. Return layer. */
void port_TCAeLayDiceCharge_Ctor(CPUState* ctx){
    enum { LAYER_VTABLE=0x88, DICECHARGE_EFFECT=0xD8, CHARGE_VALUE=0x108, CHARGE_FIELD_104=0x104,
           CHARGE_BLOCK_A=0xDC, CHARGE_BLOCK_B=0xE4, CHARGE_BLOCK_C=0xEC, CHARGE_BLOCK_D=0xF4, CHARGE_NO_SPRITE_A=0xFC, CHARGE_NO_SPRITE_B=0x100 };
    u32 layer=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor);
    /* Set the layer vtable and class name, then zero the counters (CHARGE_VALUE = f32 0.0). */
    g_w32(ctx,layer+LAYER_VTABLE,G_VT_TCAELAYDICECHARGE);guest_call(ctx,PSO3_TCFrameItem_SetClassName,layer,layer,G_STR_TCAE_LAY_DICE_CHARGE);
    g_w32(ctx,layer+DICECHARGE_EFFECT,0);float_store11(ctx,layer+CHARGE_VALUE,g_f32(ctx,GUEST_R2-0x3730));
    guest_call(ctx,PSO3_TCAeFrm_SetHighlight,layer,0,0);g_w32(ctx,layer+CHARGE_FIELD_104,0);
    /* Clear four two-word sprite state blocks; the two -1 words mean "no sprite". */
    for(u32 offset=0;offset<8;offset+=4){g_w32(ctx,layer+CHARGE_BLOCK_A+offset,0);g_w32(ctx,layer+CHARGE_BLOCK_B+offset,0);g_w32(ctx,layer+CHARGE_BLOCK_C+offset,0);g_w32(ctx,layer+CHARGE_BLOCK_D+offset,0);}
    g_w32(ctx,layer+CHARGE_NO_SPRITE_B,0xFFFFFFFF);g_w32(ctx,layer+CHARGE_NO_SPRITE_A,0xFFFFFFFF);ctx->gpr[3]=layer;
}

/** 802B8C3C PSO3_ScrollList_SetCursor (52 instructions).
 * Set list r3 cursor to r4 (negative uses current cursor), clamp it and position its five-row viewport. No result. */
void port_ScrollList_SetCursor(CPUState* ctx){
    enum { SCROLLLIST_SOURCE=0x5C, SCROLLLIST_TOP=0x74, SCROLLLIST_CURSOR_ROW=0x78, SCROLLLIST_LAST_CURSOR=0x80, SCROLLLIST_ANIM_ACTIVE=0x84, ANIMATING=0xA0 };
    /* r4 < 0 keeps the model's current cursor; then clamp it into 0..count-1. */
    u32 list=ctx->gpr[3];s32 cursor=(s32)ctx->gpr[4];
    if(cursor<0)cursor=(s32)guest_call(ctx,PSO3_Object_Get2c,g_u32(ctx,list+SCROLLLIST_SOURCE));
    s32 count=(s32)guest_call(ctx,PSO3_TFileBrowserList_GetEntryCount,g_u32(ctx,list+SCROLLLIST_SOURCE));
    if(cursor>=count)cursor=count-1;if(cursor<0)cursor=0;
    /* Five-row window: the cursor sits in the middle row (offset 2) unless near the list ends. */
    s32 top=cursor-2,offset;
    g_w32(ctx,list+SCROLLLIST_LAST_CURSOR,(u32)cursor);
    if(top<0){top=0;offset=cursor;}
    else if(cursor+2>=count){
        s32 overflow=cursor+3-count;top=cursor-2-overflow;offset=overflow+2;
        if(top<0){offset+=top;top=0;}
    }else offset=2;
    g_w32(ctx,list+SCROLLLIST_LAST_CURSOR,(u32)cursor);g_w32(ctx,list+SCROLLLIST_TOP,(u32)top);g_w32(ctx,list+SCROLLLIST_CURSOR_ROW,(u32)offset);
    g_w32(ctx,list+SCROLLLIST_ANIM_ACTIVE,0);g_w32(ctx,list+ANIMATING,1);g_w32(ctx,list+0xA4,0);
}

/** 802A21A4 PSO3_CardCount_Add (59 instructions).
 * Add card r4 to inventory r3 with per-rank caps and key-card handling. Return1 if accepted,0 if invalid/disabled. */
void port_CardCount_Add(CPUState* ctx){
    u32 inventory=ctx->gpr[3],id=ctx->gpr[4];s32 card=(s16)id;
    /* Valid card ids are 1..0x2F0; counts are bytes at inventory+id+4. */
    if(card<1||card>0x2F0){ctx->gpr[3]=0;return;}
    u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_Thunk_8022C7C0,id);
    if(!record||g_s8(ctx,record+B11_RECORD_DISABLED)!=0){ctx->gpr[3]=0;return;}
    /* Per-rank cap table at 0x8047FCF4 (indexed by record rank). */
    u32 slot=inventory+(u32)card+4;
    s32 limit=g_s8(ctx,G_CARD_RANK_LIMIT_TABLE+(u32)g_s8(ctx,record+B11_RECORD_RANK));
    if((s32)g_u8(ctx,slot)<limit){
        if(guest_call(ctx,PSO3_IsKeyCard,id)){guest_call(ctx,PSO3_KeyCard_Insert,inventory,id);guest_call(ctx,PSO3_KeyCard_Recount,inventory,id);}
        else g_w8(ctx,slot,g_u8(ctx,slot)+1);
    }else g_w8(ctx,slot,(u32)limit);
    guest_call(ctx,PSO3_CardInventory_RecomputeGroupTotals,inventory);ctx->gpr[3]=1;
}

/** 802A182C PSO3_CardCollection_Validate (63 instructions).
 * Validate/scramble inventory r3, trimming excess, disabled and special cards; return1 if no corrections were needed. */
void port_CardCollection_Validate(CPUState* ctx){
    /* game rules 'collection_check off' (Episode III Plus patches the function to a bare blr: r3, the inventory, is
     * returned untouched and non-zero, "nothing corrected") */
    if(!game_rules_collection_check())return;
    /* Unscramble, then for every known card: trim above the rank cap, remove disabled and special-kind cards. */
    u32 inventory=ctx->gpr[3];int unchanged=1;guest_call(ctx,PSO3_BattleStats_Unscramble,inventory);
    for(u32 id=1;id<0x2F0;id++){
        u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_Thunk_8022C7C0,id);if(!record)continue;
        s32 limit=g_s8(ctx,G_CARD_RANK_LIMIT_TABLE+(u32)g_s8(ctx,record+B11_RECORD_RANK));
        while((s32)g_u8(ctx,inventory+id+4)>limit){guest_call(ctx,PSO3_CardCount_Remove,inventory,id);unchanged=0;}
        if(g_u8(ctx,record+B11_RECORD_DISABLED)==1)
            while(g_u8(ctx,inventory+id+4)){guest_call(ctx,PSO3_CardCount_Remove,inventory,id);unchanged=0;}
        if(guest_call(ctx,PSO3_Card_IsSpecialKind,record))
            while(g_u8(ctx,inventory+id+4)){guest_call(ctx,PSO3_CardCount_Remove,inventory,id);unchanged=0;}
    }
    /* Refresh totals and scramble the inventory again; result = 1 if nothing had to be corrected. */
    guest_call(ctx,PSO3_CardInventory_RecomputeGroupTotals,inventory);guest_call(ctx,PSO3_BattleStats_Scramble,inventory);ctx->gpr[3]=unchanged;
}

/* CardMode fields (named in readability round 3). */
enum {
    CARDMODE_INIT_TABLE_1B = 0x130,   /* init sub-table of card mode 0x1B (0x20 entries) */
    CARDMODE_INIT_TABLE_18 = 0x150,   /* init sub-table of card mode 0x18 (0x18 entries) */
    CARDMODE_INIT_TABLE_DEFAULT = 0xE0,   /* init sub-table of all other card modes (0x50 entries) */
};

/** 802305AC PSO3_CardMode_EnterNext (61 instructions).
 * No arguments: initialize requested card mode, optional movie, init tables and resume callback. Return0 if aborted,1 otherwise. */
void port_CardMode_EnterNext(CPUState* ctx){
    /* table = per-mode init/callback table; mode 0x18 and 0x1B use their own init sub-tables. */
    const u32 table=G_CARDMODE_TABLE;
    s32 requested=g_s8(ctx,G_CARDMODE_REQUESTED);
    if(requested<0){ctx->gpr[3]=1;return;}
    g_w8(ctx,G_SCENE_ID_BYTE,(u32)requested);
    if(!guest_call(ctx,PSO3_Scene_IsLobbyRoot)&&g_u8(ctx,G_SCENE_ID_BYTE)!=0x18)
        guest_call(ctx,PSO3_Movie_PlayBlocking,(u32)g_s8(ctx,G_CARDMODE_REQUESTED));
    s32 mode=g_s8(ctx,G_SCENE_ID_BYTE);
    if(mode==0x1B)guest_call(ctx,PSO3_InitTable_RunForward,table+CARDMODE_INIT_TABLE_1B,0x20);
    else if(mode==0x18)guest_call(ctx,PSO3_InitTable_RunForward,table+CARDMODE_INIT_TABLE_18,0x18);
    else{guest_call(ctx,PSO3_SysInit_TextTable_InitTerm);guest_call(ctx,PSO3_InitTable_RunForward,table+CARDMODE_INIT_TABLE_DEFAULT,0x50);}
    guest_call(ctx,PSO3_Disc_SetResumeCallbackForScene);
    u32 callback=g_u32(ctx,table+(u32)g_s8(ctx,G_CARDMODE_REQUESTED)*8);
    if(callback)guest_call(ctx,callback,table);
    u32 aborted=guest_call(ctx,PSO3_SceneInit_IsAborted);
    if(aborted)guest_call(ctx,PSO3_CallHook5c10);
    guest_call(ctx,PSO3_Scene_Reset4c0d8AndCall8fec);ctx->gpr[3]=aborted?0:1;
}

/** 801A288C PSO3_TAdSinglePlyChrSelectGC_StateWaitCardOp (51 instructions).
 * Advance character-select controller r3 while waiting for a card operation, honoring cancel and parent state. No result. */
void port_TAdSinglePlyChrSelectGC_StateWaitCardOp(CPUState* ctx){
    enum { SELECT_STATE=0x20, SELECT_PARENT=0x28, SELECT_WINDOW=0x40 };
    u32 select=ctx->gpr[3];
    if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,2)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,2)){
        guest_call(ctx,PSO3_SE_Play_80130608,0x51426,0,0,0);g_w32(ctx,select+SELECT_STATE,11);return;
    }
    u32 parent_state=guest_call(ctx,PSO3_TAdSinglePlyChrSelectGC_Parent_GetState,g_u32(ctx,select+SELECT_PARENT));
    if(parent_state==1){
        u32 window=g_u32(ctx,select+SELECT_WINDOW);
        if(window){guest_call(ctx,PSO3_Window_Close,window);g_w32(ctx,select+SELECT_WINDOW,0);}
        g_w32(ctx,select+SELECT_STATE,0);
    }else if(!guest_call(ctx,PSO3_MemCard_GetOpState,parent_state))g_w32(ctx,select+SELECT_STATE,4);
}

/** 800BDCE0 PSO3_TObjMapCsn_Ctor (60 instructions).
 * Construct map collision object r3,parent r4,data r5; build box faces/bounds and register in scene heap. Return object. */
void port_TObjMapCsn_Ctor(CPUState* ctx){
    enum { FIELD_FLAGS=0x30, COLLISION_INFO=0xAC, COLLISION_CENTER=0xB0, COLLISION_RADIUS2=0xBC,
           CSN_POS=0x38, CSN_SIZE_X=0x68, CSN_SIZE_Z=0x70, CSN_FACE_TYPE=0x88, CSN_FACES=0xD4, CSN_CORNERS=0x1F4,
           CSN_FACE_TYPE_COPY=0xC0, CSN_INFO=0xC4, CSN_INFO_CORNER_LIST=0xC8, CSN_INFO_FACE_COUNT=0xCC, CSN_INFO_FACE_LIST=0xD0 };
    u32 object=ctx->gpr[3],data=ctx->gpr[5];guest_call(ctx,PSO3_TObjFieldBase_Ctor);
    g_w32(ctx,object+B11_OBJECT_VTABLE,VTABLE_TObjMapCsn);g_w32(ctx,object,g_u32(ctx,G_CLASSNAME_TOBJMAPCSN));
    /* Virtual call (vtable slot 0x1C) loads the map data; then set up collision faces and bounds. */
    guest_call(ctx,g_u32(ctx,g_u32(ctx,object+B11_OBJECT_VTABLE)+0x1C),object,data);
    g_w32(ctx,object+FIELD_FLAGS,g_u32(ctx,object+FIELD_FLAGS)|0x40000000);
    guest_call(ctx,PSO3_TObjMapCsn_InitCollisionFlags,object);guest_call(ctx,PSO3_TObjMapCsn_BuildBoxFaces,object);
    g_w32(ctx,object+CSN_INFO,8);g_w32(ctx,object+CSN_INFO_CORNER_LIST,object+CSN_CORNERS);
    g_w32(ctx,object+CSN_INFO_FACE_COUNT,8);g_w32(ctx,object+CSN_INFO_FACE_LIST,object+CSN_FACES);g_w32(ctx,object+COLLISION_INFO,object+CSN_INFO);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+COLLISION_CENTER,object+CSN_POS);
    /* Squared bounding radius = (0.5*sizeX)^2 + (0.5*sizeZ)^2 (r2-0x6B20 = f32 0.5). */
    float multiplier=g_f32(ctx,GUEST_R2-0x6B20);
    float x=(float)(multiplier*g_f32(ctx,object+CSN_SIZE_X)),z=(float)(multiplier*g_f32(ctx,object+CSN_SIZE_Z));
    x=(float)(x*x);z=(float)(z*z);float_store11(ctx,object+COLLISION_RADIUS2,(float)(x+z));
    g_w32(ctx,object+CSN_FACE_TYPE_COPY,g_u32(ctx,object+CSN_FACE_TYPE));
    if(guest_call(ctx,PSO3_GetGlobal58B8)){u32 heap=guest_call(ctx,PSO3_GetGlobal58B8);guest_call(ctx,PSO3_Heap_AllocThunkB,heap,object);}
    ctx->gpr[3]=object;
}

/** 800923C4 PSO3_CopyCardRecord (59 instructions).
 * Copy a card record r4 into r3, preserving the original pairwise aggregate-copy order. Return destination. */
void port_CopyCardRecord(CPUState* ctx){
    /* 0x100-byte record copied piecewise: halfwords, single words and read-both-then-write word pairs. */
    u32 destination=ctx->gpr[3],source=ctx->gpr[4];
    g_w16(ctx,destination,g_u16(ctx,source));g_w16(ctx,destination+2,(u32)g_s16(ctx,source+2));
    for(u32 off=4;off<=0x54;off+=8)word_pair11(ctx,destination+off,source+off);
    g_w32(ctx,destination+0x5C,g_u32(ctx,source+0x5C));
    for(u32 off=0x60;off<=0xA8;off+=8)word_pair11(ctx,destination+off,source+off);
    word_pair11(ctx,destination+0xB0,source+0xB0);word_pair11(ctx,destination+0xB8,source+0xB8);
    for(u32 off=0xC0;off<=0xD0;off+=8)word_pair11(ctx,destination+off,source+off);
    word_pair11(ctx,destination+0xD8,source+0xD8);g_w32(ctx,destination+0xE0,g_u32(ctx,source+0xE0));
    for(u32 off=0xE4;off<=0xF4;off+=8)word_pair11(ctx,destination+off,source+off);
    g_w32(ctx,destination+0xFC,g_u32(ctx,source+0xFC));ctx->gpr[3]=destination;
}

/** 80313510 PSO3_TAeViewCardImage_Ctor (59 instructions).
 * Construct card-image view r3 with parent r4, clear children and initialize three image layers. Return view. */
void port_TAeViewCardImage_Ctor(CPUState* ctx){
    enum { AECI_CARD_ID=0x1C, AECI_ALPHA=0x30, AECI_HEADER_BUF=0x34, AECI_DESC_BUF=0x74, AECI_NUMBER_TEXT=0xA0, AECI_NUMBER_BUF=0xD0, AECI_FLAGS=0xDC, AECI_FRAME_COUNT=0x9C,
           AECI_LAYER_0=0x20, AECI_LAYER_SPRITE=0x24, AECI_LAYER_28=0x28, AECI_LAYER_TEXT=0x2C,
           AECI_NUMBER_BUF_SIZE=12, AECI_TEXT_SIZE=0x30, AECI_TEXT_STRIDE=0x10, AECI_HEADER_SIZE=0x40, AECI_DESC_SIZE=0x28 };
    u32 view=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor);
    g_w32(ctx,view+B11_OBJECT_VTABLE,VTABLE_TAeViewCardImage);g_w32(ctx,view,g_u32(ctx,G_CLASSNAME_PTR_TAEVIEWCARDIMAGE));g_w16(ctx,view+AECI_CARD_ID,0);
    /* Scale = f32 0.0 (r2-0x2B84); clear the listed words, then the vector, layer and slot blocks. */
    float_store11(ctx,view+AECI_ALPHA,g_f32(ctx,GUEST_R2-0x2B84));
    const u32 zero[]={AECI_FLAGS,AECI_FRAME_COUNT,AECI_LAYER_0,AECI_LAYER_SPRITE,AECI_LAYER_28,AECI_LAYER_TEXT};for(u32 i=0;i<6;i++)g_w32(ctx,view+zero[i],0);
    guest_call(ctx,SDK_memset,view+AECI_NUMBER_BUF,0,AECI_NUMBER_BUF_SIZE);guest_call(ctx,SDK_memset,view+AECI_NUMBER_TEXT,0,AECI_TEXT_SIZE);
    guest_call(ctx,SDK_memset,view+AECI_HEADER_BUF,0,AECI_HEADER_SIZE);guest_call(ctx,SDK_memset,view+AECI_DESC_BUF,0,AECI_DESC_SIZE);
    /* Three image layers of 0x10 bytes: {0, -1, 1}. */
    for(u32 off=0;off<AECI_TEXT_SIZE;off+=AECI_TEXT_STRIDE){g_w32(ctx,view+AECI_NUMBER_TEXT+off,0);g_w32(ctx,view+AECI_NUMBER_TEXT+off+4,0xFFFFFFFF);g_w32(ctx,view+AECI_NUMBER_TEXT+off+8,1);}
    guest_call(ctx,PSO3_TAdDrawLineTask_SetFlag4,view);ctx->gpr[3]=view;
}

/** 8030D374 PSO3_CardReward_ScoreToRankIndex (50 instructions).
 * Return display rank index0..8 for score r3, or9 outside every inclusive range; choose online/offline table. */
void port_CardReward_ScoreToRankIndex(CPUState* ctx){
    /* Tables of nine inclusive {low, high} score pairs; offline table 0x8042D5B8, card-battle table 0x8042D568. */
    s32 score=(s32)ctx->gpr[3];u32 table=guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)?G_CARD_REWARD_RANK_RANGES_CARDBATTLE:G_CARD_REWARD_RANK_RANGES_OFFLINE;
    for(u32 rank=0;rank<9;rank++)if(g_s32(ctx,table+rank*8)<=score&&score<=g_s32(ctx,table+rank*8+4)){ctx->gpr[3]=rank;return;}
    ctx->gpr[3]=9;
}

/* CardSinTex fields (named in readability round 3). */
enum {
    CARDSINTEX_TEXTURES = 0x60,   /* 8 texture records of 8 bytes, released via Nj_ReleaseTexture */
};

/** 80309874 PSO3_CardSinTex_ReleaseAll (62 instructions).
 * No arguments: release all active card-sine textures and buffers, clearing ownership bits and shared buffer. No result. */
void port_CardSinTex_ReleaseAll(CPUState* ctx){
    /* Bit n of the three ownership masks (-0x3ABC textures, -0x3AB8 and -0x3AB4 buffers) says slot n is live. */
    const u32 storage=G_MEDIA_TABLES;
    if(!g_u32(ctx,G_NJ_MEDIA_ACTIVE))return;
    g_w32(ctx,G_NJ_MEDIA_ACTIVE,0);
    for(u32 slot=0;slot<8;slot++){
        u32 mask=1u<<slot;
        if(g_u32(ctx,G_NJ_MEDIA_TEX_MASK)&mask){guest_call(ctx,PSO3_Nj_ReleaseTexture_Thunk2,storage+CARDSINTEX_TEXTURES+slot*8);g_w32(ctx,G_NJ_MEDIA_TEX_MASK,g_u32(ctx,G_NJ_MEDIA_TEX_MASK)&~mask);}
        if(g_u32(ctx,G_NJ_MEDIA_OBJ_MASK_A)&mask){guest_call(ctx,PSO3_OperatorDeleteViaThunk3,g_u32(ctx,storage+0xA0+slot*4));g_w32(ctx,G_NJ_MEDIA_OBJ_MASK_A,g_u32(ctx,G_NJ_MEDIA_OBJ_MASK_A)&~mask);}
        if(g_u32(ctx,G_NJ_MEDIA_OBJ_MASK_B)&mask){guest_call(ctx,PSO3_OperatorDeleteViaThunk2,g_u32(ctx,storage+0xC0+slot*4));g_w32(ctx,G_NJ_MEDIA_OBJ_MASK_B,g_u32(ctx,G_NJ_MEDIA_OBJ_MASK_B)&~mask);}
    }
    /* Free the shared buffer and clear its bookkeeping words. */
    u32 buffer=g_u32(ctx,G_SINTEX_NAME_BUF);
    g_w32(ctx,G_SINTEX_PLAYER_TEX_MASK,0);g_w32(ctx,G_SINTEX_PLAYER_MODEL_MASK,0);g_w32(ctx,G_SINTEX_PLAYER_MOTION_MASK,0);
    if(buffer){guest_call(ctx,PSO3_OperatorDelete_800A546C,buffer);g_w32(ctx,G_SINTEX_NAME_BUF,0);}
}

/** 80306FD4 PSO3_TAeScrollBar_Ctor (53 instructions).
 * Construct scrollbar r3: resource r4,layer r5,position r6,size r7,total r8,visible r9. Return scrollbar. */
void port_TAeScrollBar_Ctor(CPUState* ctx){
    enum { BAR_POSITION=0x24, BAR_SIZE=0x2C, BAR_TOTAL=0x34, BAR_VISIBLE=0x38, BAR_FLAGS=0x5C,
           BAR_RESOURCE=0x1C, BAR_LAYER=0x20, BAR_OFFSET_X=0x3C, BAR_OFFSET_Y=0x40, BAR_OFFSET_Z=0x44, BAR_FIELD_48=0x48,
           BAR_THUMB=0x4C, BAR_SCALE_A=0x50, BAR_SCALE_B=0x54, BAR_SCALE_C=0x58 };
    u32 bar=ctx->gpr[3],resource=ctx->gpr[4],layer=ctx->gpr[5],position=ctx->gpr[6],size=ctx->gpr[7],total=ctx->gpr[8],visible=ctx->gpr[9];
    guest_call(ctx,PSO3_TObject_Ctor);g_w32(ctx,bar+B11_OBJECT_VTABLE,VTABLE_TAeScrollBar);g_w32(ctx,bar,g_u32(ctx,G_CLASSNAME_PTR_TAESCROLLBAR));
    g_w32(ctx,bar+BAR_FLAGS,0);g_w32(ctx,bar+BAR_RESOURCE,resource);g_w32(ctx,bar+BAR_LAYER,layer);
    guest_call(ctx,PSO3_Vec2_Copy_8002AE98,bar+BAR_POSITION,position);guest_call(ctx,PSO3_Vec2_Copy_8002AE98,bar+BAR_SIZE,size);
    g_w32(ctx,bar+BAR_TOTAL,total);g_w32(ctx,bar+BAR_VISIBLE,visible);
    /* zero = f32 0.0 (r2-0x2D08), one = f32 1.0 (r2-0x2D10): initial offsets and scale/color factors. */
    float zero=g_f32(ctx,GUEST_R2-0x2D08),one=g_f32(ctx,GUEST_R2-0x2D10);
    float_store11(ctx,bar+BAR_OFFSET_X,zero);float_store11(ctx,bar+BAR_OFFSET_Y,zero);float_store11(ctx,bar+BAR_OFFSET_Z,zero);g_w32(ctx,bar+BAR_FIELD_48,0);
    float_store11(ctx,bar+BAR_SCALE_C,one);float_store11(ctx,bar+BAR_SCALE_B,one);float_store11(ctx,bar+BAR_SCALE_A,one);float_store11(ctx,bar+BAR_THUMB,one);
    /* Everything fits on screen: hide the thumb (factor 0) and set the "no scroll" flag. */
    if(g_s32(ctx,bar+BAR_TOTAL)<=g_s32(ctx,bar+BAR_VISIBLE)){float_store11(ctx,bar+BAR_THUMB,zero);g_w32(ctx,bar+BAR_FLAGS,2);}
    ctx->gpr[3]=bar;
}

/** 802D37EC PSO3_Story_TryAdvanceMap (56 instructions).
 * No arguments: append current story-map progress or reset progression; return whether an entry was added. */
void port_Story_TryAdvanceMap(CPUState* ctx){
    enum { SCENARIO_TABLE=0x1C, SCENARIO_READY=0x70, TABLE_INDEX=0x54, TABLE_ACTIVE=0x58 };
    if(!guest_call(ctx,PSO3_Battle_Is440cEq2)){ctx->gpr[3]=0;return;}
    u32 scenario=guest_call(ctx,PSO3_Scenario_GetCurrent),table=scenario+SCENARIO_TABLE;
    if(!g_u32(ctx,scenario+SCENARIO_READY)){ctx->gpr[3]=0;return;}
    s32 state=(s32)guest_call(ctx,PSO3_Story_GetCurrentScenarioState);u32 battle=guest_call(ctx,PSO3_BattleState_Get11C);
    u32 rule=guest_call(ctx,PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk,0),index=guest_call(ctx,PSO3_Table80422788_FindIndex,(u32)(s32)(s16)rule);
    s32 side=g_s8(ctx,0x804EBF72);
    /* A valid scenario state is appended to the progress table; otherwise progress is deactivated. */
    if(state>=0){
        guest_call(ctx,PSO3_Table_AppendEntry4,table,(u32)state,battle,index,(u32)side);
        g_w32(ctx,table+TABLE_ACTIVE,1);g_w32(ctx,table+TABLE_INDEX,0);ctx->gpr[3]=1;
    }else{
        if((s32)guest_call(ctx,PSO3_Object_Get0Word,table)>0)g_w32(ctx,table+TABLE_ACTIVE,0);
        ctx->gpr[3]=0;
    }
}

/** 802BC7BC PSO3_TCardMapDataDL_Create (48 instructions).
 * Initialize map-download owner r3. Mode1 creates the download object/callback; other modes select immediate state8. No result. */
void port_TCardMapDataDL_Create(CPUState* ctx){
    enum { DOWNLOAD_OBJECT=0x58, DOWNLOAD_STATE=0x64, OWNER_FIELD_5C=0x5C, OWNER_FIELD_60=0x60, OWNER_FIELD_68=0x68,
           OWNER_PAIR_70=0x70, OWNER_PAIR_78=0x78, OWNER_FIELD_80=0x80, OWNER_FIELD_84=0x84 };
    u32 owner=ctx->gpr[3];const u32 zero[]={DOWNLOAD_OBJECT,OWNER_FIELD_5C,OWNER_FIELD_60,OWNER_FIELD_68,DOWNLOAD_STATE,OWNER_FIELD_84,OWNER_FIELD_80};
    for(u32 i=0;i<7;i++)g_w32(ctx,owner+zero[i],0);
    for(u32 i=0;i<2;i++){g_w32(ctx,owner+OWNER_PAIR_70+4*i,0);g_w32(ctx,owner+OWNER_PAIR_78+4*i,0);}
    /* Mode 1: allocate the download object (0xF60 bytes) and hook it up; other modes jump to state 8. */
    u32 mode=g_u32(ctx,G_STORY_MODE_WORD_EZ);g_w32(ctx,SMALL_DATA(-0x411C),0);
    if(mode==1){
        u32 download=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xF60);if(download)download=guest_call(ctx,PSO3_TCardMapDataDL_Ctor,download,owner);
        g_w32(ctx,owner+DOWNLOAD_OBJECT,download);guest_call(ctx,PSO3_Object_SetF40,g_u32(ctx,owner+DOWNLOAD_OBJECT),PSO3_Global_Set411cOne);
        guest_call(ctx,PSO3_SysFreeIfNotNullViaThunkAlt,owner);
    }else g_w32(ctx,owner+DOWNLOAD_STATE,8);
}

/** 802A6AEC PSO3_TPostBattleOutcome_State8_PerformExit (56 instructions).
 * Dispatch outcome r3 exit mode, notifying server when required, then select state9. No result. */
void port_TPostBattleOutcome_State8_PerformExit(CPUState* ctx){
    enum { OUTCOME_EXIT_MODE=0x94 };
    /* Exit mode 0..7 -> scene/mode change request; anything else sends a "ready" packet (built at sp+8..sp+0x10)
     * unless this is an online card battle on a non-local index. */
    u32 outcome=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    switch(g_u32(ctx,outcome+OUTCOME_EXIT_MODE)){
    case 0:guest_call(ctx,PSO3_CardMode_ExitCardGame);break;
    case 1:guest_call(ctx,PSO3_CardMode_Change,0x17);break;
    case 2:guest_call(ctx,PSO3_Scene_Request_8000EA98,2);break;
    case 3:guest_call(ctx,PSO3_TLobby_CreateLocalCardServer);guest_call(ctx,PSO3_RuleMenu_StartBattle);break;
    case 4:guest_call(ctx,PSO3_CardMode_Change,0x14);break;
    case 5:guest_call(ctx,PSO3_CardMode_Change,0x15);break;
    case 6:guest_call(ctx,PSO3_Net_Cmd45_GameReady);break;
    case 7:guest_call(ctx,PSO3_Scene_Request_8000EA98,0x1B);break;
    default:
        if(!guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)||guest_call(ctx,PSO3_Battle_IsLocalIdxEq5BAC)){
            guest_call(ctx,PSO3_GetGlobalByte6CC8_ThunkJ,sp+8);g_w8(ctx,sp+0x10,1);guest_call(ctx,PSO3_Net_SendPacketTraced_Thunk6,sp+8);
        }
        break;
    }
    guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,outcome,9);port_frame_leave(ctx,0x20);
}

/** 802A6970 PSO3_TPostBattleOutcome_BuildRewardQueue (51 instructions).
 * Build outcome r3 reward queue for four occupied human slots, respecting local-online ownership and team precedence. No result. */
void port_TPostBattleOutcome_BuildRewardQueue(CPUState* ctx){
    enum { REWARD_TYPE=0x64, REWARD_PLAYER=0x68, REWARD_STRIDE=8 };
    /* One {type, player} entry per slot: type 1 = team player, 2 = other; a team entry is never overwritten. */
    u32 outcome=ctx->gpr[3];
    for(u32 slot=0;slot<4;slot++){
        s32 player=(s32)guest_call(ctx,PSO3_RuleMenu_FindPlayerById,slot);
        if(player<0||!guest_call(ctx,PSO3_BattleResult_IsPlayerSlotFilled,(u32)player))continue;
        u32 info=guest_call(ctx,PSO3_Battle_GetPlayerInfo54,(u32)(s32)(s16)player);if(g_s8(ctx,info+7))continue;
        if(guest_call(ctx,PSO3_Scene_IsCardBattle_8022D79C)&&player!=(s16)guest_call(ctx,PSO3_Battle_GetLocalPlayerIndex))continue;
        u32 entry=outcome+slot*REWARD_STRIDE;
        if(guest_call(ctx,PSO3_TCCAdBattleResult_Team_GetPlayerTeam,(u32)player)){g_w32(ctx,entry+REWARD_TYPE,1);g_w32(ctx,entry+REWARD_PLAYER,(u32)player);}
        else if(g_u32(ctx,entry+REWARD_TYPE)!=1){g_w32(ctx,entry+REWARD_TYPE,2);g_w32(ctx,entry+REWARD_PLAYER,(u32)player);}
    }
}

/** 802A0E48 PSO3_RankTable_GetRankForScore (64 instructions).
 * For signed player index r3, accumulate both teams scores and return rank of opposing-minus-own score. Invalid player returns0. */
void port_RankTable_GetRankForScore(CPUState* ctx){
    enum { MIRROR_TEAM=0x10, MIRROR_SCORE=0x54 };
    u32 player=guest_call(ctx,PSO3_CardClient_GetField18C,(u32)(s32)(s16)ctx->gpr[3]);
    if(!player||g_s32(ctx,player+MIRROR_TEAM)==-1){ctx->gpr[3]=0;return;}
    /* Stack holds two per-team words: scores at sp+0x10 and member counts at sp+8, copied from the zeroed table at 0x8041ECB0. */
    u32 sp=port_frame_enter(ctx,0x30);
    g_w32(ctx,sp+0x10,g_u32(ctx,G_RANK_TEAM_SCORES_INIT));g_w32(ctx,sp+0x14,g_u32(ctx,0x8041ECB4));
    g_w32(ctx,sp+8,g_u32(ctx,G_RANK_TEAM_COUNTS_INIT));g_w32(ctx,sp+0xC,g_u32(ctx,0x8041ECBC));
    for(u32 slot=0;slot<4;slot++){
        u32 mirror=guest_call(ctx,PSO3_CardClient_GetField18C,slot);if(!mirror)continue;
        s32 team=g_s32(ctx,mirror+MIRROR_TEAM);
        if(team>-1&&team<2){
            u32 offset=(u32)team*4;
            g_w32(ctx,sp+0x10+offset,g_u32(ctx,sp+0x10+offset)+(u32)g_s16(ctx,mirror+MIRROR_SCORE));
            g_w32(ctx,sp+8+offset,g_u32(ctx,sp+8+offset)+1);
        }
    }
    /* Rank of (opposing team score - own team score). */
    u32 team=g_u32(ctx,player+MIRROR_TEAM);
    u32 difference=g_u32(ctx,sp+0x10+(1-team)*4)-g_u32(ctx,sp+0x10+team*4);
    guest_call(ctx,PSO3_RankTable_LookupByScore,difference);port_frame_leave(ctx,0x30);
}

/** 802912B4 PSO3_DeckCardView_Ctor (59 instructions).
 * Construct deck-card view r3,parent r4,card r5,mode r6. Initialize slots and create its two AE layers; return view. */
void port_DeckCardView_Ctor(CPUState* ctx){
    enum { VIEW_PACKAGE=0x1C, VIEW_ACTIVE=0x20, VIEW_LAYER_A=0x24, VIEW_LAYER_B=0x28, VIEW_CARD=0xD8, VIEW_MODE=0xDC,
           VIEW_FIELD_2C=0x2C, VIEW_FIELD_30=0x30, VIEW_SLOT_A=0x34, VIEW_SLOT_B=0x80, VIEW_SCALE=0xCC, VIEW_FIELD_E0=0xE0, VIEW_FIELD_E8=0xE8, VIEW_FIELD_EC=0xEC, VIEW_FIELD_F0=0xF0 };
    u32 view=ctx->gpr[3],card=ctx->gpr[5],mode=ctx->gpr[6];guest_call(ctx,PSO3_TObject_Ctor);
    g_w32(ctx,view+B11_OBJECT_VTABLE,G_DECKCARDVIEW_VTABLE);g_w32(ctx,view+VIEW_CARD,card);g_w32(ctx,view+VIEW_MODE,mode);
    const u32 zero[]={VIEW_PACKAGE,VIEW_ACTIVE,VIEW_LAYER_A,VIEW_LAYER_B,VIEW_FIELD_F0,VIEW_FIELD_2C,VIEW_FIELD_30};for(u32 i=0;i<7;i++)g_w32(ctx,view+zero[i],0);
    /* VIEW_SCALE = f32 1.0 (r2-0x3B3C); init the two slot states. */
    float_store11(ctx,view+VIEW_SCALE,g_f32(ctx,GUEST_R2-0x3B3C));
    guest_call(ctx,PSO3_CardSlotState_Init_801DEAC0,view+VIEW_SLOT_A);guest_call(ctx,PSO3_CardSlotState_Init_801DEAC0,view+VIEW_SLOT_B);
    g_w32(ctx,view+VIEW_FIELD_EC,0);g_w32(ctx,view+VIEW_FIELD_E8,0);guest_call(ctx,PSO3_Struct_Clear2WordsB,view+VIEW_FIELD_E0);
    /* Battle resource package 14 provides two AE layers (ids 9 and 0x5C); layer A starts active. */
    g_w32(ctx,view+VIEW_PACKAGE,guest_call(ctx,PSO3_BattleRes_GetLazy_802255C4,14,1));
    g_w32(ctx,view+VIEW_LAYER_A,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,view+VIEW_PACKAGE),9,1));
    g_w32(ctx,view+VIEW_LAYER_B,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,view+VIEW_PACKAGE),0x5C,1));
    g_w32(ctx,view+VIEW_ACTIVE,g_u32(ctx,view+VIEW_LAYER_A));guest_call(ctx,PSO3_CardObjFlags_Set80,g_u32(ctx,view+VIEW_LAYER_B)+0x1C);
    ctx->gpr[3]=view;
}

/** 80281694 PSO3_LiveCardList_BuildFromRecords (62 instructions).
 * Build live-card list r3 from records r4 and category r5, using guest scratch and special-card/category masks. No result. */
void port_LiveCardList_BuildFromRecords(CPUState* ctx){
    enum { LIST_FILTER=0xC24, LIST_VIEW=0x1900, SCRATCH_SIZE=0xBC4 };
    u32 list=ctx->gpr[3],records=ctx->gpr[4];s32 category=(s32)ctx->gpr[5];
    u32 sp=port_frame_enter(ctx,0xBE0);guest_call(ctx,SDK_memset,sp+8,0,SCRATCH_SIZE);
    /* Category 1..4 -> single-bit mask; 0 -> mask from the list filter (0xC/0xD/0xE/0xF); others -> nothing added. */
    u32 mask=0;int valid=1;
    switch(category){
    case 1:mask=1;break;case 2:mask=2;break;case 3:mask=4;break;case 4:mask=8;break;
    case 0:{
        s32 filter=g_s32(ctx,list+LIST_FILTER);
        if(filter==0){
            u32 view=g_u32(ctx,list+LIST_VIEW);int special=0;
            if(view){u32 id=guest_call(ctx,PSO3_CardSlot_GetWheelPosition,view);special=guest_call(ctx,PSO3_IsCardId2beOr2bf,id)!=0;}
            mask=special?0xC:0xD;
        }else mask=filter==1?0xE:0xF;
        break;
    }
    default:valid=0;break;
    }
    if(valid)guest_call(ctx,PSO3_LiveCardList_AddFromRecord,list,records,mask,sp+8);
    port_frame_leave(ctx,0xBE0);
}

/** 8026CFCC PSO3_TObjKazariCard_Create (51 instructions).
 * Create decorative card: parent r3,card r4,optional color r5,value r6. Subtract color bias before applying; return object or0. */
void port_TObjKazariCard_Create(CPUState* ctx){
    enum { DECOR_COLOR=0xC4, DECOR_VALUE=0xD4 };
    u32 parent=ctx->gpr[3],card=ctx->gpr[4],color=ctx->gpr[5],value=ctx->gpr[6],sp=port_frame_enter(ctx,0x30);
    u32 object=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xD8);if(object)object=guest_call(ctx,PSO3_TObjKazariCard_Ctor,object,parent,card);
    if(object){
        /* Optional RGBA color (4 floats): each channel minus f32 1.0 (r2-0x3D1C), staged at sp+8..sp+0x14. */
        if(color){
            word_pair11(ctx,sp+8,color);word_pair11(ctx,sp+0x10,color+8);
            float bias=g_f32(ctx,GUEST_R2-0x3D1C);
            float a=(float)(g_f32(ctx,sp+8)-bias),b=(float)(g_f32(ctx,sp+0xC)-bias);
            float c=(float)(g_f32(ctx,sp+0x10)-bias),d=(float)(g_f32(ctx,sp+0x14)-bias);
            float_store11(ctx,sp+8,a);float_store11(ctx,sp+0xC,b);float_store11(ctx,sp+0x10,c);float_store11(ctx,sp+0x14,d);
            guest_call(ctx,PSO3_TParticleCtrl_CopyRgba_80035654,object+DECOR_COLOR,sp+8);
        }
        g_w32(ctx,object+DECOR_VALUE,value);
    }
    ctx->gpr[3]=object;port_frame_leave(ctx,0x30);
}

/** 8023D448 PSO3_CardDB_RefreshFromPRS (53 instructions).
 * Refresh card database from r3 records until negative kind sentinel. Retain localized names/descriptions and redecode each existing node. No result. */
void port_CardDB_RefreshFromPRS(CPUState* ctx){
    enum { RECORD_SIZE=0x128, NODE_DATA=0x1C, RECORD_KIND=0x44, STK_COPY=8, CARDREC_NAME=4, CARDREC_NAME_ALT=0xA0, NAME_SIZE=0x40, NAME_ALT_SIZE=0x14, SHORT_JP_SIZE=11, SHORT_EN_SIZE=8 };
    /* For each input record (0x128 bytes, end = negative kind byte at +0x44) find the node by card id,
     * keep its localized strings (names/descriptions) and overwrite the rest. */
    u32 records=ctx->gpr[3],sp=port_frame_enter(ctx,0x150);
    for(u32 offset=0;g_s8(ctx,records+offset+RECORD_KIND)>=0;offset+=RECORD_SIZE){
        u32 input=records+offset,node=guest_call(ctx,PSO3_CardTable_FindNodeById_8023D5FC,(u32)(s32)(s16)g_u32(ctx,input));
        if(!node)continue;
        u32 record=node+NODE_DATA;guest_call(ctx,SDK_memmove,sp+STK_COPY,input,RECORD_SIZE);
        guest_call(ctx,SDK_strncpy,sp+STK_COPY+CARDREC_NAME,record+CARDREC_NAME,NAME_SIZE);
        guest_call(ctx,SDK_strncpy,sp+STK_COPY+CARDREC_NAME_ALT,record+CARDREC_NAME_ALT,NAME_ALT_SIZE);
        guest_call(ctx,SDK_strncpy,sp+STK_COPY+REC_SHORT_JP,record+REC_SHORT_JP,SHORT_JP_SIZE);
        guest_call(ctx,SDK_strncpy,sp+STK_COPY+REC_SHORT_EN,record+REC_SHORT_EN,SHORT_EN_SIZE);
        guest_call(ctx,SDK_memmove,record,sp+STK_COPY,RECORD_SIZE);guest_call(ctx,PSO3_CardDB_NodeRedecode,node);
    }
    port_frame_leave(ctx,0x150);
}

/** 8022D7C8 PSO3_BattleClient_AllocMirrors (63 instructions).
 * No arguments: rebuild battle client root, assist/ruler clients and four player mirrors, then set controller flag40. No result. */
void port_BattleClient_AllocMirrors(CPUState* ctx){
    /* Destroy the old client root (virtual dtor, vtable slot 8), then rebuild root, assist and ruler clients. */
    u32 root=g_u32(ctx,G_BATTLE_CLIENT_ROOT);
    if(root){guest_call(ctx,g_u32(ctx,g_u32(ctx,root+B11_OBJECT_VTABLE)+8),root,1);g_w32(ctx,G_BATTLE_CLIENT_ROOT,0);}
    root=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x1C);if(root)root=guest_call(ctx,PSO3_TObject_Ctor,root,0);g_w32(ctx,G_BATTLE_CLIENT_ROOT,root);
    u32 assist=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xC4);if(assist)assist=guest_call(ctx,PSO3_TCardAssistClient_Ctor,assist,g_u32(ctx,G_BATTLE_CLIENT_ROOT));g_w32(ctx,G_CARD_ASSIST_CLIENT,assist);
    u32 ruler=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x94);if(ruler)ruler=guest_call(ctx,PSO3_TCardRulerClient_Ctor,ruler,g_u32(ctx,G_BATTLE_CLIENT_ROOT));g_w32(ctx,G_CARD_RULER_CLIENT,ruler);
    guest_call(ctx,PSO3_Object_StoreTriple6cB,ruler,G_LIVE_TCARD_DEMO_RECORD,G_GAME_TURN_SE_MODE,g_u32(ctx,G_CARD_ASSIST_CLIENT));
    /* Four player mirrors of 0x1B7C bytes each. */
    for(u32 player=0;player<4;player++){u32 mirror=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x1B7C);if(mirror)guest_call(ctx,PSO3_PlayerMirror_Ctor,mirror,player,0);}
    guest_call(ctx,PSO3_Global_Set4418_40);
}

/** 801E058C PSO3_TCMapFolder_Ctor (65 instructions).
 * Construct map folder r3,parent r4,slot r5,card r6. Initialize32 children and per-player slots; publish empty registry slot. Return folder. */
void port_TCMapFolder_Ctor(CPUState* ctx){
    enum { MAPF_CHILDREN=0x1C, FOLDER_CARD=0x9C, MAPF_SELECTED_ID=0xB8,
           MAPF_COMMITTED_WAIT=0xA0, MAPF_WAITING=0xA4, MAPF_LINK=0xA8, MAPF_CHANGED=0xAC, MAPF_COUNTDOWN=0xB0, MAPF_IDLE=0xB4,
           MAPF_COMMITTED_MASK=0xBC, MAPF_TEAM_MASK=0xCC, MAPF_COMMITTED_TARGET=0xDC, MAPF_TARGET=0xE0, MAPF_COMMITTED_STATE=0xE4, MAPF_STATE=0xE8,
           MAPF_COMMITTED_TEAM_A=0xEC, MAPF_TEAM_A=0xF0, MAPF_TEAM_B=0xF4 };
    u32 folder=ctx->gpr[3],slot=ctx->gpr[5],card=ctx->gpr[6];guest_call(ctx,PSO3_TObject_Ctor);
    g_w32(ctx,folder+B11_OBJECT_VTABLE,VTABLE_TCMapFolder);g_w32(ctx,folder,g_u32(ctx,G_TCMAP_FOLDER_BASE_WORD));
    /* 32 empty child pointers, then two four-entry per-player id tables set to -1 (none). */
    for(u32 i=0;i<32;i++)g_w32(ctx,folder+MAPF_CHILDREN+i*4,0);
    for(u32 i=0;i<4;i++){g_w32(ctx,folder+MAPF_COMMITTED_MASK+i*4,0xFFFFFFFF);g_w32(ctx,folder+MAPF_TEAM_MASK+i*4,0xFFFFFFFF);}
    g_w32(ctx,folder+MAPF_SELECTED_ID,slot);g_w32(ctx,folder+FOLDER_CARD,card);
    g_w32(ctx,folder+MAPF_COMMITTED_TARGET,g_u32(ctx,folder+FOLDER_CARD));g_w32(ctx,folder+MAPF_TARGET,g_u32(ctx,folder+FOLDER_CARD));
    g_w32(ctx,folder+MAPF_COMMITTED_WAIT,0);g_w32(ctx,folder+MAPF_WAITING,0);g_w32(ctx,folder+MAPF_LINK,0);
    /* Registry of folders by slot at 0x8046D298: claim the slot if nobody has. */
    u32 registry=G_TCMAPFOLDER_REGISTRY+g_u32(ctx,folder+MAPF_SELECTED_ID)*4;if(!g_u32(ctx,registry))g_w32(ctx,registry,folder);
    g_w32(ctx,folder+MAPF_CHANGED,0);g_w32(ctx,folder+MAPF_IDLE,0);
    g_w32(ctx,folder+MAPF_TEAM_A,0xFFFFFFFF);g_w32(ctx,folder+MAPF_COMMITTED_TEAM_A,0xFFFFFFFF);g_w32(ctx,folder+MAPF_TEAM_B,0xFFFFFFFF);g_w32(ctx,folder+MAPF_TEAM_B,0xFFFFFFFF);
    g_w32(ctx,folder+MAPF_COMMITTED_STATE,0);g_w32(ctx,folder+MAPF_STATE,0);g_w32(ctx,folder+MAPF_COUNTDOWN,0);ctx->gpr[3]=folder;
}

/** 801E04CC PSO3_TCMapFolder_Dtor (48 instructions).
 * Destroy folder r3 and32 child interfaces, unregister owned slot; signed r4>0 frees object. Return folder. */
void port_TCMapFolder_Dtor(CPUState* ctx){
    enum { MAPF_CHILDREN=0x1C, MAPF_SELECTED_ID=0xB8, CHILD_VTABLE=0xC };
    u32 folder=ctx->gpr[3],deleting=ctx->gpr[4];
    if(folder){
        g_w32(ctx,folder+B11_OBJECT_VTABLE,VTABLE_TCMapFolder);
        /* Release the registry slot if this folder owns it, then destroy the children (virtual dtor, slot 8). */
        u32 registry=G_TCMAPFOLDER_REGISTRY+g_u32(ctx,folder+MAPF_SELECTED_ID)*4;if(g_u32(ctx,registry)==folder)g_w32(ctx,registry,0);
        for(u32 i=0;i<32;i++){u32 child=g_u32(ctx,folder+MAPF_CHILDREN+i*4);if(child)guest_call(ctx,g_u32(ctx,g_u32(ctx,child+CHILD_VTABLE)+8),child,1);}
        guest_call(ctx,PSO3_TObject_Dtor,folder,0);if((s16)deleting>0)guest_call(ctx,PSO3_Heap_Free,folder);
    }
    ctx->gpr[3]=folder;
}

/** 8008DC18 PSO3_State_StoreMappedResult (10 instructions).
 * Map result code r3 and store its signed low byte as current language/state; preserve mapped r3 result. */
void port_State_StoreMappedResult(CPUState* ctx){
    u32 mapped=guest_call(ctx,PSO3_State_MapResultCode);g_w32(ctx,G_GAME_FONT_SINGLE_BYTE_OK,(u32)(s32)(s8)mapped);
}

/** 80021AFC PSO3_TSceneLight_Dtor (26 instructions).
 * Destroy scene light r3, commit camera change and clear global light; signed r4>0 frees object. Return object. */
void port_TSceneLight_Dtor(CPUState* ctx){
    u32 light=ctx->gpr[3],deleting=ctx->gpr[4];
    if(light){g_w32(ctx,light+B11_OBJECT_VTABLE,G_VTABLE_TSCENELIGHT);guest_call(ctx,PSO3_TCameraCtrl_CommitModeChange);g_w32(ctx,G_CAMERA_LIGHT_ACTIVE,0);guest_call(ctx,PSO3_TObject_Dtor,light,0);if((s16)deleting>0)guest_call(ctx,PSO3_Heap_Free,light);}
    ctx->gpr[3]=light;
}
