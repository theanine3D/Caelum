/* Game rules a modpack can change (runtime/game_rules_ext.h, caelum_game_rules.txt; Episode III Plus): the card
 * packs after a battle, the deck editor's card order and the lobby sound chat's extra sounds. Without the file each
 * port does what the original does. */
#include "port.h"

enum {
    /* game functions without a generated name yet */
    PSO3_CardReward_BuildRarityPools = 0x8030D6D0u,
    PSO3_CardReward_RollCards = 0x8030D8E8u,
    PSO3_Object_GetSignedHalf40 = 0x80285234u,
    PSO3_Score_ComputeThousandsCode = 0x803067CCu,
    PSO3_Rank_ComputeTierFromValue = 0x80215E20u,
    /* data */
    G_PACK_CARDS_BY_TIER = 0x804216A8u,   /* u32[10]: cards per pack after a win, by rank tier (9 8 8 7 7 6 6 5 5 5) */
    G_CARD_CATALOG = 0x8042A228u,         /* s32 card ids, count at r2-0x3260 (card_catalog_ids) */
    G_CARD_FACTION_KEYS = 0x8041DC70u,    /* u32 sort key per faction byte (record +0x93) */
    G_CHAT_SOUND_IDS = 0x8042D1A8u,       /* u32[39]: the sound-chat sounds */
    PACK_LOSS_CARDS = 2,                  /* cards per pack after a loss */
    CHAT_SOUNDS = 0x27,
};

/* TCCGetCardCtrl fields */
enum {
    GETCARD_PACKS = 0x60,        /* four packs of 0x40 */
    GETCARD_PACK_SIZE = 0x40,
    GETCARD_RULE = 0x168,        /* -> the battle's rule / result object */
    GETCARD_WON = 0x170,         /* 0 = the player lost */
};

/** 802C2B3C PSO3_TCCGetCardCtrl_State0_RollRewards (74 instructions). State 0 of the card reward screen: rolls the four
 * packs. A player owning more than 10 droppable cards gets the "big collection" flag; each pack holds the count of the
 * table at the battle's rank tier after a win, 2 after a loss (or a pack's game rules: pack_cards / pack_cards_loss). */
void port_TCCGetCardCtrl_State0_RollRewards(CPUState* ctx){
    const u32 self=ctx->gpr[3];
    guest_call(ctx,PSO3_CardReward_BuildRarityPools,g_u32(ctx,self+GETCARD_RULE));
    u32 big_collection=0;
    const s32 player=(s32)guest_call(ctx,PSO3_RuleMenu_GetPlayerChoice,g_u32(ctx,self+GETCARD_RULE));
    if(player>=0){
        const u32 stats=guest_call(ctx,PSO3_GetBattleStats,(u32)player);
        if(stats){
            guest_call(ctx,PSO3_BattleStats_Unscramble,stats);
            s32 owned=0;
            for(s32 id=0;id<=0x2F0;++id){
                const u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)(s32)(s16)id);
                if(guest_call(ctx,PSO3_CardReward_IsCardDroppable,record)&&(s32)guest_call(ctx,PSO3_CardCount_Get,stats,(u32)(s32)(s16)id)>0)++owned;
            }
            guest_call(ctx,PSO3_BattleStats_Scramble,stats);
            if(owned>10)big_collection=1;
        }
    }
    for(u32 pack=0;pack<4;++pack){
        u32 cards;
        if(g_u32(ctx,self+GETCARD_WON)){
            const s32 tier=(s32)guest_call(ctx,PSO3_Rank_ComputeTierFromValue,0xFFFFFFFFu,g_u32(ctx,self+GETCARD_RULE),
                                           0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu,0xFFFFFFFFu);
            const int rule=game_rules_pack_cards(tier);
            cards=rule>=0?(u32)rule:g_u32(ctx,G_PACK_CARDS_BY_TIER+(u32)tier*4);
        }else{
            const int rule=game_rules_pack_loss();
            cards=rule>=0?(u32)rule:PACK_LOSS_CARDS;
        }
        guest_call(ctx,PSO3_CardReward_RollCards,self+GETCARD_PACKS+pack*GETCARD_PACK_SIZE,g_u32(ctx,self+GETCARD_RULE),cards,pack,big_collection);
    }
    guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,self,1);
}

/* TCDeckEdit card list fields */
enum {
    CARDLIST_SORT_STATE = 0xCC4,   /* the sorter's state pair */
    CARDLIST_SORT_MODE = 0xCC8,    /* 0 catalog order, 1 name, 2 cost, 3-6 the four stats, 7 faction */
    CARDLIST_FIRST_SHOWN = 0xCFC,  /* index of the first visible entry (+8) */
    CARDLIST_COUNT = 0xD34,        /* entries */
    CARDLIST_ENTRIES = 0x1904,     /* u32[753]: the entry objects */
    CARDLIST_ENTRIES_SIZE = 0xBC4,
    SORTKEY_SIZE = 0x54,           /* sort record: +0 entry index, +4 flag, +8 key (number or name), +0x50 catalog position */
    SORTKEY_FLAG = 4, SORTKEY_KEY = 8, SORTKEY_POSITION = 0x50,
    STK_SORTER = 8,                /* the sorter object (0x1C bytes) */
    STK_POSITIONS = 0x24,          /* s32[753]: catalog position by card id */
};

/** 80280E10 PSO3_CardList_BuildSortKeys (165 instructions). Sorts the deck editor's card list by the sort mode: builds a
 * 0x54-byte sort record per entry (its catalog position, and the mode's key), sorts them with the game's sorter and
 * reorders the entry objects. The catalog position comes from card_catalog_ids: the game's list, or a pack's game
 * rules catalog, then the pack's new cards (the original gives cards missing from its list position 0). */
void port_CardList_BuildSortKeys(CPUState* ctx){
    const u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0xC10);
    const u32 keys=guest_call(ctx,PSO3_OperatorNew_800A5494,g_u32(ctx,self+CARDLIST_COUNT)*SORTKEY_SIZE);
    const u32 entries=guest_call(ctx,PSO3_OperatorNew_800A5494,CARDLIST_ENTRIES_SIZE);
    guest_call(ctx,SDK_memmove,entries,self+CARDLIST_ENTRIES,CARDLIST_ENTRIES_SIZE);
    for(s32 i=0;i<0x18;++i){
        const u32 entry=guest_call(ctx,PSO3_Table1904_GetByCardIndex,self,g_u32(ctx,self+CARDLIST_FIRST_SHOWN)+(u32)i-8);
        if(entry)guest_call(ctx,PSO3_Object_Set32Two,entry);
    }
    guest_call(ctx,SDK_memset,sp+STK_POSITIONS,0,CARDLIST_ENTRIES_SIZE);
    {
        s32 ids[0x400];
        const int n=card_catalog_ids(ctx,ids,0x400);
        for(int i=0;i<n;++i)
            if(ids[i]>=0&&(u32)ids[i]*4<CARDLIST_ENTRIES_SIZE)g_w32(ctx,sp+STK_POSITIONS+(u32)ids[i]*4,(u32)i);
    }
    guest_call(ctx,SDK_memset,keys,0,g_u32(ctx,self+CARDLIST_COUNT)*SORTKEY_SIZE);
    for(s32 i=0;i<(s32)g_u32(ctx,self+CARDLIST_COUNT);++i){
        const u32 key=keys+(u32)i*SORTKEY_SIZE;
        g_w32(ctx,key,(u32)i);
        const u32 entry=guest_call(ctx,PSO3_Table1904_GetByCardIndex,self,(u32)i);
        if(!entry)continue;
        const u32 half=guest_call(ctx,PSO3_Object_GetSignedHalf40,entry);
        g_w32(ctx,key+SORTKEY_FLAG,((0u-half)&~half)>>31);
        const s32 id=(s16)guest_call(ctx,PSO3_Object_GetSignedHalf1cB,entry);
        g_w32(ctx,key+SORTKEY_POSITION,g_u32(ctx,sp+STK_POSITIONS+(u32)id*4));
        const u32 record=guest_call(ctx,PSO3_CardTable_GetRecordById_8023D5C8,(u32)id);
        if(!record)continue;
        switch(g_u32(ctx,self+CARDLIST_SORT_MODE)){
        case 1:guest_call(ctx,SDK_strncpy,key+SORTKEY_KEY,record+(g_u32(ctx,SMALL_DATA_BELOW(0x5A04))?0xA0u:4u),0x3F);break;
        case 2:g_w32(ctx,key+SORTKEY_KEY,(u32)(s32)g_s8(ctx,record+0x45));break;
        case 3:g_w32(ctx,key+SORTKEY_KEY,guest_call(ctx,PSO3_Score_ComputeThousandsCode,(u32)(s32)g_s16(ctx,record+0x48)));break;
        case 4:g_w32(ctx,key+SORTKEY_KEY,guest_call(ctx,PSO3_Score_ComputeThousandsCode,(u32)(s32)g_s16(ctx,record+0x4C)));break;
        case 5:g_w32(ctx,key+SORTKEY_KEY,guest_call(ctx,PSO3_Score_ComputeThousandsCode,(u32)(s32)g_s16(ctx,record+0x50)));break;
        case 6:g_w32(ctx,key+SORTKEY_KEY,guest_call(ctx,PSO3_Score_ComputeThousandsCode,(u32)(s32)g_s16(ctx,record+0x54)));break;
        case 7:g_w32(ctx,key+SORTKEY_KEY,g_u32(ctx,G_CARD_FACTION_KEYS+(u32)(s32)g_s8(ctx,record+0x93)*4));break;
        default:break;
        }
    }
    guest_call(ctx,PSO3_Vt80486568_Ctor,sp+STK_SORTER);
    guest_call(ctx,PSO3_Object_InitWithPair,sp+STK_SORTER,self+CARDLIST_SORT_STATE,g_u32(ctx,self+CARDLIST_COUNT),keys);
    guest_call(ctx,PSO3_VSortList_QuickSort_Thunk,sp+STK_SORTER);
    for(s32 i=0;i<(s32)g_u32(ctx,self+CARDLIST_COUNT);++i)
        g_w32(ctx,self+CARDLIST_ENTRIES+(u32)i*4,g_u32(ctx,entries+g_u32(ctx,keys+(u32)i*SORTKEY_SIZE)*4));
    if(keys)guest_call(ctx,PSO3_OperatorDelete_800A546C,keys);
    if(entries)guest_call(ctx,PSO3_OperatorDelete_800A546C,entries);
    port_frame_leave(ctx,0xC10);
}

/** 8030C1E8 PSO3_SE_Play_Thunk8 (19 instructions; really the sound chat's player). Plays sound-chat sound r3 (0..38,
 * the ids at 0x8042D1A8; a pack's game rules add chat_sound entries 39..); other indices do nothing. */
void port_SE_Play_Thunk8(CPUState* ctx){
    const s32 index=(s32)ctx->gpr[3];
    if(index<0)return;
    if(index<CHAT_SOUNDS){guest_call(ctx,PSO3_SE_Play_80130608,g_u32(ctx,G_CHAT_SOUND_IDS+(u32)index*4),0,0,0);return;}
    if(index-CHAT_SOUNDS<game_rules_sound_count())guest_call(ctx,PSO3_SE_Play_80130608,game_rules_sound_id(index-CHAT_SOUNDS),0,0,0);
}
