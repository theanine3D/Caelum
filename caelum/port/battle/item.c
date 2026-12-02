/* Battle batch12: shared PAL battle setup, results, item stats and related UI.
 * Guest structures remain big-endian; one code path serves all source discs. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
static const u32 FN12_HeapAlloc=PSO3_Heap_Alloc_80134514, FN12_SysAlloc2=PSO3_SysAlloc2_8002C6BC, FN12_SysFreeIfNotNull=PSO3_SysFreeIfNotNull_8002C674;
static const u32 FN12_IsCardBattle=PSO3_Scene_IsCardBattle_8022D79C, FN12_GetCurrentSub=PSO3_Scene_GetCurrentSub_8011BAB0, FN12_Memset=SDK_memset;

static void set_fpr(CPUState* ctx,int reg,f64 value){ctx->fpr[reg]=value;ctx->ps1[reg]=value;}
static f64 read_f64(CPUState* ctx,u32 at){return lf_f64(((u64)g_u32(ctx,at)<<32)|g_u32(ctx,at+4));}
/* The original int-to-float idiom: the 0x43300000 bias pair is written to the stack (and stays
 * there as frame data), then fsubs against the magic double gives the single-rounded value. */
static f64 int_to_float12(CPUState* ctx,u32 scratch,s32 value,u32 magic){
    u32 low=(u32)value^0x80000000u;
    g_w32(ctx,scratch,0x43300000u);g_w32(ctx,scratch+4,low);
    return (f64)(f32)(lf_f64(((u64)0x43300000u<<32)|low)-read_f64(ctx,magic));
}
/* fctiwz with the result double stored to the frame like stfd; returns the low word. */
static u32 truncate_store12(CPUState* ctx,f64 value,u32 scratch){
    u64 bits=lf_f64bits(value),converted;
    if(ppc_fctiw(ctx,value,true,&converted))bits=converted;
    g_w32(ctx,scratch,(u32)(bits>>32));g_w32(ctx,scratch+4,(u32)bits);
    return (u32)bits;
}
static u32 vcall12(CPUState* ctx,u32 object,u32 vtable_field,u32 slot){
    return guest_call(ctx,g_u32(ctx,g_u32(ctx,object+vtable_field)+slot),object);
}

/* CardSlotState block (0x175C per-player record) fields (named in readability round 3). */
enum {
    BOARD_COUNT = 0x1738,   /* u32 number of 0x24-byte board entries at +0x1228 */
};

/** 801EFEC0 PSO3_CardSlotState_Reset (77 instructions).
 * r3 = card slot state block (0x175C bytes): clear it, then reset ids to -1 and init the 16
 * slot records and 36 sub-records. */
void port_CardSlotState_Reset(CPUState* ctx){
    enum { SLOT_RECORDS=0x30, SLOT_STRIDE=0x4C, SUB_RECORDS=0x1228, SUB_STRIDE=0x24 };
    u32 state=ctx->gpr[3];
    /* Clear the whole block, then set the non-zero defaults. */
    guest_call(ctx,FN12_Memset,state,0,0x175C);
    for(u32 i=0;i<2;i++){
        g_w32(ctx,state+0x173C+i*4,0);g_w32(ctx,state+0x1744+i*4,0);
        g_w32(ctx,state+0x174C+i*4,0);g_w32(ctx,state+0x1754+i*4,0);
    }
    g_w32(ctx,state+0,0xFFFFFFFFu);g_w32(ctx,state+BOARD_COUNT,0);
    g_w32(ctx,state+8,0);g_w32(ctx,state+0x10,0);g_w32(ctx,state+0x14,0);
    for(u32 i=0;i<9;i++)g_w32(ctx,state+0x1204+i*4,0);
    /* 16 slot records and 36 sub-records get their own init. */
    for(u32 i=0;i<16;i++)guest_call(ctx,PSO3_CardSlotState_Init_801DEAC0,state+SLOT_RECORDS+i*SLOT_STRIDE);
    for(u32 i=0;i<0x24;i++)guest_call(ctx,PSO3_Mem_ZeroThunkS,state+SUB_RECORDS+i*SUB_STRIDE);
    g_w32(ctx,state+0x28,0xFFFFFFFFu);g_w32(ctx,state+0x2C,0xFFFFFFFFu);
    for(u32 i=0;i<2;i++){g_w32(ctx,state+0x18+i*4,0);g_w32(ctx,state+0x20+i*4,0);}
    g_w32(ctx,state+4,0);
    ctx->gpr[3]=8;
}

/** 80269DF4 PSO3_Rand_ShuffledIndices (75 instructions).
 * r3 = output array, r4 = number of indices to output, r5 = range n. Fisher-Yates shuffle of
 * 0..n-1 using rand() (one draw per step), copies the first r4 entries. Returns r4. */
void port_Rand_ShuffledIndices(CPUState* ctx){
    enum { STK_RAND_BIAS=8, STK_RANGE_BIAS=0x10, STK_PICK_TRUNC=0x18 };
    const u32 MAGIC=G_MAGIC;
    u32 out=ctx->gpr[3],count=ctx->gpr[4];s32 n=(s32)ctx->gpr[5];
    u32 sp=port_frame_enter(ctx,0x60);
    /* Work array of n words, filled with 0..n-1. */
    u32 indices=guest_call(ctx,FN12_SysAlloc2,(u32)n<<2);
    for(s32 i=0;i<n;i++)g_w32(ctx,indices+(u32)i*4,(u32)i);
    f64 scale=g_f32(ctx,GUEST_R2-0x3D68);   /* f32 3.0517578125e-05 (1/32768): rand() to [0,1) */
    /* Fisher-Yates: swap slot i with a random slot in 0..n-1 (scaled with the original float steps). */
    for(s32 i=n-1;i>0;i--){
        s32 random=(s32)guest_call(ctx,SDK_rand);
        u32 slot=indices+(u32)i*4,kept=g_u32(ctx,slot);
        f64 unit=(f64)(f32)(scale*int_to_float12(ctx,sp+STK_RAND_BIAS,random,MAGIC));
        f64 range=int_to_float12(ctx,sp+STK_RANGE_BIAS,n,MAGIC);
        u32 pick=indices+(truncate_store12(ctx,(f64)(f32)(range*unit),sp+STK_PICK_TRUNC)<<2);
        g_w32(ctx,slot,g_u32(ctx,pick));
        g_w32(ctx,pick,kept);
    }
    /* Copy the first `count` shuffled indices to the output. */
    for(s32 i=0;i<(s32)count;i++)g_w32(ctx,out+(u32)i*4,g_u32(ctx,indices+(u32)i*4));
    /* Free the work array; the result is the requested count. */
    guest_call(ctx,FN12_SysFreeIfNotNull,indices);
    ctx->gpr[3]=count;port_frame_leave(ctx,0x60);
}

/** 802BD81C PSO3_TObjCardSetColi_Ctor (72 instructions).
 * r3 = object, r4 = parent (passed to the base), r5 = setup descriptor. Copies position,
 * size and rotation, updates bounds and registers the object in the first free slot of the
 * shared 64-entry collision table (allocated on demand). Returns the object. */
void port_TObjCardSetColi_Ctor(CPUState* ctx){
    enum { POSITION=0x38, SIZE=0x5C, ROTATION=0x68, KIND=0x84, REGISTERED=0xAC,
           COLI_VTABLE=0x18, COLI_FIRST_WORD=0,
           DESC_POSITION=0xC, DESC_SIZE=0x18, DESC_ROTATION=0x24, DESC_KIND=0x30,
           COLI_TABLE_BYTES=0x100, COLI_TABLE_ENTRIES=0x40 };
    u32 object=ctx->gpr[3],parent=ctx->gpr[4],desc=ctx->gpr[5];
    /* Base object, vtable, then copy position/size/rotation/kind from the setup descriptor. */
    guest_call(ctx,PSO3_TObjFieldBase_Ctor,object,parent,desc);
    g_w32(ctx,object+COLI_VTABLE,VTABLE_TObjCardSetColi);
    g_w32(ctx,object+COLI_FIRST_WORD,g_u32(ctx,G_TOBJCARDSETCOLI_CLASS_PTR));
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+POSITION,desc+DESC_POSITION);
    guest_call(ctx,PSO3_Copy12Bytes,object+SIZE,desc+DESC_SIZE);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+ROTATION,desc+DESC_ROTATION);
    g_w32(ctx,object+KIND,g_u32(ctx,desc+DESC_KIND));
    guest_call(ctx,PSO3_TObjCardSetColi_UpdateBounds,object);
    g_w32(ctx,object+REGISTERED,0);
    g_w32(ctx,G_OBJCARDSETCOLI_COUNT,g_u32(ctx,G_OBJCARDSETCOLI_COUNT)+1);
    /* Allocate the shared collision table on first use (64 words), then take the first free slot. */
    if(!g_u32(ctx,G_SCRDIST_TABLE)){
        u32 table=guest_call(ctx,FN12_SysAlloc2,COLI_TABLE_BYTES);
        g_w32(ctx,G_SCRDIST_TABLE,table);
        guest_call(ctx,FN12_Memset,table,0,COLI_TABLE_BYTES);
    }
    u32 table=g_u32(ctx,G_SCRDIST_TABLE);
    if(table)for(u32 i=0;i<COLI_TABLE_ENTRIES;i++)if(!g_u32(ctx,table+i*4)){
        g_w32(ctx,table+i*4,object);g_w32(ctx,object+REGISTERED,1);break;
    }
    ctx->gpr[3]=object;
}

/** 8018545C PSO3_CharVisual_GetCostumeThunk (66 instructions).
 * r3 = character visual. Queues AFS texture load requests (kinds 4, 1, 2) for the costume
 * textures that are present; a failed request stops the chain. Returns the last result. */
void port_CharVisual_GetCostumeThunk(CPUState* ctx){
    enum { COSTUME_SOURCE=0x38, OWNER=0x3C, TEX_KIND4=0x4C, TEX_KIND2=0x50, TEX_KIND1=0x54, PARTS=0x5C };
    const u32 CREATE=PSO3_TChCrLoadAfsTextureReq_CreateWithAllocAlt;
    u32 visual=ctx->gpr[3],sp=port_frame_enter(ctx,0x40);
    u32 costume=guest_call(ctx,PSO3_CharVisual_GetEffectiveCostume,g_u32(ctx,visual+COSTUME_SOURCE)),result;
    /* Each request is {texture, kind, owner, costume} on the stack. */
    #define REQUEST12(at,texture,kind) (g_w32(ctx,sp+(at),texture),g_w32(ctx,sp+(at)+4,kind), \
        g_w32(ctx,sp+(at)+8,g_u32(ctx,visual+OWNER)),g_w32(ctx,sp+(at)+12,costume),guest_call(ctx,CREATE,visual,sp+(at)))
    /* Kind 4 first: a failed request ends the whole chain with 0. */
    u32 texture=g_u32(ctx,visual+TEX_KIND4);
    g_w32(ctx,sp+0x28,texture);
    if(texture&&!REQUEST12(0x28,texture,4)){ctx->gpr[3]=0;port_frame_leave(ctx,0x40);return;}
    /* Kind 1 only when the parts block has data at +0x10/+0x14; otherwise clear the owner's bit 0. */
    u32 parts=g_u32(ctx,visual+PARTS);result=parts;
    if(g_u32(ctx,parts+0x10)||g_u32(ctx,parts+0x14)){
        texture=g_u32(ctx,visual+TEX_KIND1);g_w32(ctx,sp+0x18,texture);
        if(texture){result=REQUEST12(0x18,texture,1);if(!result){ctx->gpr[3]=0;port_frame_leave(ctx,0x40);return;}}
    }else{
        u32 owner=g_u32(ctx,visual+OWNER);
        g_w32(ctx,owner,g_u32(ctx,owner)&~1u);result=owner;
    }
    /* Kind 2 last. */
    texture=g_u32(ctx,visual+TEX_KIND2);g_w32(ctx,sp+8,texture);
    if(texture)result=REQUEST12(8,texture,2);
    #undef REQUEST12
    ctx->gpr[3]=result;port_frame_leave(ctx,0x40);
}

/* Shared body of the two PMT stat readers: add the scaled PMT stats of item r3 to r6. */
static void pmt_add_stats12(CPUState* ctx,int scaled_at_8){
    enum { STK_FIELD_BIAS=8, STK_SCALED_TRUNC=0x10, PMT_FIELD_8=8, PMT_FIELD_A=0xA, PMT_STAT_11=0x11, PMT_STAT_12=0x12,
           PMT_STAT_13=0x13, PMT_STAT_14=0x14, PMT_STAT_15=0x15 };
    u32 item=ctx->gpr[3],level=ctx->gpr[4],target=ctx->gpr[6];
    u32 sp=port_frame_enter(ctx,0x50);
    /* f1 results: scale from the mag/equip fields, then the day-index offset. */
    guest_call(ctx,PSO3_Item_ReadMagAndEquipFields,item,level);f64 scale=ctx->fpr[1];
    guest_call(ctx,PSO3_Clock_GetDayIndex_Thunk,item,level);f64 offset=ctx->fpr[1];
    u32 entry=guest_call(ctx,PSO3_ItemPMT_GetEntry,item);
    if(entry){
        u32 bonus_b=guest_call(ctx,PSO3_ByteSwap16InPlace_Thunk12,item);
        u32 bonus_a=guest_call(ctx,PSO3_ByteSwap16InPlace_Thunk13,item);
        s32 base=(s32)(s16)g_u16(ctx,entry+(scaled_at_8?PMT_FIELD_8:PMT_FIELD_A));
        /* scaled = field*scale + offset (fused multiply-add), truncated to an int. */
        ctx->fpr[0]=int_to_float12(ctx,sp+STK_FIELD_BIAS,base,G_F64_INT_BIAS_ADDR);ctx->fpr[1]=scale;ctx->fpr[2]=offset;
        lf_fma(ctx,0,0,1,2,1,0,0);
        u32 scaled=truncate_store12(ctx,ctx->fpr[0],sp+STK_SCALED_TRUNC);
        if(target){
            u32 first,second;
            if(scaled_at_8){first=(u32)g_s16(ctx,entry+PMT_FIELD_A)+bonus_a;second=scaled+bonus_b;}
            else{first=scaled+bonus_a;second=(u32)g_s16(ctx,entry+PMT_FIELD_8)+bonus_b;}
            guest_call(ctx,PSO3_Object_AddHalf0,target,(u32)(s32)(s16)first);
            guest_call(ctx,PSO3_Object_Add1c,target,(u32)(s32)(s16)second);
            guest_call(ctx,PSO3_Object_AddHalf2B,target,(u32)(s32)g_s8(ctx,entry+PMT_STAT_11));
            guest_call(ctx,PSO3_Object_AddHalf4,target,(u32)(s32)g_s8(ctx,entry+PMT_STAT_13));
            guest_call(ctx,PSO3_Object_AddHalf6,target,(u32)(s32)g_s8(ctx,entry+PMT_STAT_12));
            guest_call(ctx,PSO3_Object_AddHalf8,target,(u32)(s32)g_s8(ctx,entry+PMT_STAT_15));
            guest_call(ctx,PSO3_Object_AddHalfA,target,(u32)(s32)g_s8(ctx,entry+PMT_STAT_14));
        }
    }
    port_frame_leave(ctx,0x50);
}
/** 800675E4 PSO3_Item_ReadPMTFieldAlt2 (79 instructions).
 * r3 = item, r4 = level, r6 = stats target. Scales the PMT field at +0xA by the mag/equip
 * factor plus day offset, then adds it and the other PMT stats to the target. No result. */
void port_Item_ReadPMTFieldAlt2(CPUState* ctx){pmt_add_stats12(ctx,0);}
/** 80067720 PSO3_Item_ReadPMTFieldAlt (80 instructions).
 * Same as 800675E4 but the scaled field is the one at +8 (added via Object_Add1c). */
void port_Item_ReadPMTFieldAlt(CPUState* ctx){pmt_add_stats12(ctx,1);}

/** 8004F668 PSO3_Fog_InitForScene (66 instructions).
 * No arguments: create fog controllers (one per split-screen view), the fog collision manager,
 * then pick the scene's fog id (stage table in battle, area variants otherwise) and apply it. */
void port_Fog_InitForScene(CPUState* ctx){
    enum { FOG_CTRL_SIZE=0x1C8, FOG_ID_TABLE_MAX_VIEWS=4 };
    const u32 FOG_CTRL_CTOR=PSO3_TFogCtrl_Ctor,AREA_VARIANT=PSO3_Area_GetVariantIndex;
    /* One fog controller per split-screen view (4), else a single one for view 0. */
    if(guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)){
        for(u32 view=0;view<FOG_ID_TABLE_MAX_VIEWS;view++){
            u32 fog=guest_call(ctx,FN12_HeapAlloc,FOG_CTRL_SIZE);
            if(fog)guest_call(ctx,FOG_CTRL_CTOR,fog,g_u32(ctx,G_SD_TASK_PARENT_5068),view);
        }
    }else{
        u32 fog=guest_call(ctx,FN12_HeapAlloc,FOG_CTRL_SIZE);
        if(fog)guest_call(ctx,FOG_CTRL_CTOR,fog,g_u32(ctx,G_SD_TASK_PARENT_5068),0);
    }
    guest_call(ctx,PSO3_TObjFogCollision_Manager_Create);
    u32 sub=guest_call(ctx,FN12_GetCurrentSub);
    u32 fog_id=g_u32(ctx,G_FOG_SCENE_ID_TABLE+(sub<<2));
    if(guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4))fog_id=guest_call(ctx,PSO3_StageTable_GetFogId);
    else{
        if(guest_call(ctx,FN12_GetCurrentSub)==0){
            s32 variant=(s32)guest_call(ctx,AREA_VARIANT);
            if(variant==2)fog_id+=2;else if(variant==1)fog_id+=3;
        }
        if(guest_call(ctx,FN12_GetCurrentSub)==0xF&&(s32)guest_call(ctx,AREA_VARIANT)>=0xF)fog_id=0x25;
    }
    guest_call(ctx,PSO3_Fog_ApplyToAll,fog_id,1);
}

/** 801A1DC4 PSO3_TAdSinglePlyChrSelectGC_StateExitToScene (75 instructions).
 * r3 = character-select state. Closes its windows, then once the frame counter passes the
 * threshold, leaves to the scene chosen by the exit mode (+0x5C). No result. */
void port_TAdSinglePlyChrSelectGC_StateExitToScene(CPUState* ctx){
    enum { CHRSEL_MENU=0x38, CHRSEL_STATE_FRAME=0x1C, CHRSEL_POPUP_NEW=0x44, CHRSEL_POPUP_COPY=0x4C, CHRSEL_POPUP_MENU=0x50, EXIT_MODE=0x5C, STK_COUNTER_BIAS=8,
           EXIT_TO_MENU=0, EXIT_TO_SCENE_5=1, EXIT_TO_SCENE_3=3 };
    u32 self=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    /* Close the message window and delete the three UI objects. */
    if(g_u32(ctx,self+CHRSEL_MENU)){guest_call(ctx,PSO3_Window_Close,g_u32(ctx,self+CHRSEL_MENU));g_w32(ctx,self+CHRSEL_MENU,0);}
    static const u32 objects[3]={CHRSEL_POPUP_NEW,CHRSEL_POPUP_COPY,CHRSEL_POPUP_MENU};
    for(int i=0;i<3;i++)if(g_u32(ctx,self+objects[i])){guest_call(ctx,PSO3_UIObject_DeleteWrap,g_u32(ctx,self+objects[i]));g_w32(ctx,self+objects[i],0);}
    /* Count frames; leave once the counter is past the limit. */
    s32 counter=(s32)g_u32(ctx,self+CHRSEL_STATE_FRAME)+1;
    f64 elapsed=int_to_float12(ctx,sp+STK_COUNTER_BIAS,counter,G_I2F_BIAS_ADCHRSEL_COUNTER);
    f64 limit=g_f32(ctx,GUEST_R2-0x514C);   /* f32 4.5: frame limit */
    g_w32(ctx,self+CHRSEL_STATE_FRAME,(u32)counter);
    lf_fcmp(ctx,0,elapsed,limit);ctx->fpr[1]=elapsed;ctx->ps1[1]=elapsed;set_fpr(ctx,0,limit);
    if(elapsed>limit){
        switch((s32)g_u32(ctx,self+EXIT_MODE)){
        case EXIT_TO_MENU:
            if(guest_call(ctx,PSO3_Global_Get4b4c)==0)guest_call(ctx,PSO3_Window_CopyLayoutSlotG);
            else{guest_call(ctx,PSO3_ExitReason_Set,0xE);guest_call(ctx,PSO3_Window_CopyLayoutSlotP);}
            break;
        case EXIT_TO_SCENE_5:guest_call(ctx,PSO3_Scene_Request_8000EA98,5);break;
        case EXIT_TO_SCENE_3:guest_call(ctx,PSO3_Global_Set4e2f,1);guest_call(ctx,PSO3_Scene_Request_8000EA98,3);break;
        default:break;
        }
    }
    port_frame_leave(ctx,0x20);
}

/** 8013F368 PSO3_TObjPlayer_GetForSceneSub (69 instructions).
 * r3 = player slot (u16), r4 = output word. Resolves the player's linked field entry; in
 * sub-scenes 0 and 0x12 returns a fixed per-slot table entry, otherwise the linked player's
 * +0x838 block (writing its +0x844 word to *r4). Returns 0 when nothing applies. */
void port_TObjPlayer_GetForSceneSub(CPUState* ctx){
    enum { PLAYER_LINK=0x848, PLAYER_LINKED_BLOCK=0x838, PLAYER_LINKED_WORD=0x844, SUBSCENE_LOBBY=0, SUBSCENE_0x12=0x12 };
    u32 raw=ctx->gpr[3],out=ctx->gpr[4],slot=raw&0xFFFF;
    if(slot>=4){ctx->gpr[3]=0;return;}
    u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,slot);
    if(!player){ctx->gpr[3]=0;return;}
    u32 link=guest_call(ctx,PSO3_Field_Load,player+PLAYER_LINK)&0xFFFF;
    if(link==0xFFFF){ctx->gpr[3]=0;return;}
    guest_call(ctx,PSO3_Object_Set0E,player+PLAYER_LINK,0xFFFF);
    u32 sub=guest_call(ctx,FN12_GetCurrentSub);
    if(sub==SUBSCENE_LOBBY||guest_call(ctx,FN12_GetCurrentSub)==SUBSCENE_0x12){
        g_w32(ctx,out,g_u32(ctx,0x803F1DD0u+slot*4));
        ctx->gpr[3]=(sub==0?G_OBJPLAYER_SLOT_VEC_TABLE_A:G_OBJPLAYER_SLOT_VEC_TABLE_B)+slot*0xC;return;
    }
    u32 linked=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,link);
    if(!linked){ctx->gpr[3]=0;return;}
    g_w32(ctx,out,g_u32(ctx,linked+PLAYER_LINKED_WORD));
    ctx->gpr[3]=linked+PLAYER_LINKED_BLOCK;
}

/** 800D8FF8 PSO3_TObjPlayer_OnSceneReady (79 instructions).
 * r3 = player. Syncs the slot-6 item controller value, refreshes the mag and party HUD,
 * recreates the small help font in sub-scene 0x0F and sends the ready subcommands. */
void port_TObjPlayer_OnSceneReady(CPUState* ctx){
    enum { MAG=0x4AC, HELP_FONT=0x54C, COUNT_OVER=0x5B0, FLAGS=0x428, VTABLE_FIELD=0x18, SLOT_GET_VALUE=0xAC };
    const u32 BATTLE_OR_SUB=PSO3_Scene_IsBattleOrSubOutsideList,STATE324_EQ1=PSO3_TObjPlayer_IsState324Eq1,SUB0F=PSO3_TObjPlayer_IsSubScene0F_800CBFEC;
    u32 player=ctx->gpr[3];
    /* Sync the slot-6 item's value into the player controller. */
    if(guest_call(ctx,BATTLE_OR_SUB)){
        u32 item=guest_call(ctx,PSO3_Item_GetSlotKind6,player);
        if(item){u32 value=vcall12(ctx,item,VTABLE_FIELD,SLOT_GET_VALUE);guest_call(ctx,PSO3_TObjPlayer_Controller_SetValueAndSync,player,value&0xFF);}
    }
    /* Mag refresh and party HUD update. */
    if(guest_call(ctx,STATE324_EQ1,player)&&!guest_call(ctx,SUB0F)){
        if(!guest_call(ctx,BATTLE_OR_SUB))guest_call(ctx,PSO3_TItemMag_ResetF3C,player+MAG);
        guest_call(ctx,PSO3_TObjPlayer_ByteSwapSubHeaderAndSendM,player+MAG);
        guest_call(ctx,PSO3_Bits32_SetViaThunk6,player+MAG);
        guest_call(ctx,PSO3_TObjPlayer_PartyHud_Refresh);
    }
    /* Sub-scene 0x0F: replace the small help font. */
    if(guest_call(ctx,SUB0F)){
        u32 font=g_u32(ctx,player+HELP_FONT);
        if(font&&guest_call(ctx,PSO3_Field0_Equals,font,g_u32(ctx,SMALL_DATA(-0x7EB8))))guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,g_u32(ctx,player+HELP_FONT));
        u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,player)&0xFFFF;
        g_w32(ctx,player+HELP_FONT,guest_call(ctx,PSO3_TFontSmallHelp_Create,id));
    }
    /* Ready subcommands, then clear the pending flags. */
    guest_call(ctx,PSO3_TObjMotion_ClearFlags30_Thunk2,player);
    if(guest_call(ctx,STATE324_EQ1,player)){
        if(guest_call(ctx,PSO3_TObjPlayer_TestFlag334_800000,player))guest_call(ctx,PSO3_TObjPlayer_SendSub7B,player);
        if(guest_call(ctx,PSO3_TItemMag_TestBit1At4,player+COUNT_OVER))guest_call(ctx,PSO3_TPlyOnCountOver_InitAndSendSub88,player+COUNT_OVER);
    }
    guest_call(ctx,PSO3_TObjPlayer_ClearBit2At10,player+FLAGS);
    guest_call(ctx,PSO3_Bits32_ClearViaThunk5);
}

/** 8006ECC4 PSO3_TItemMag_OnEquipSpawnEffects (67 instructions).
 * r3 = mag item. Applies photon blasts unless the owner is in state 2, activates the mag,
 * caches owner motion/scene values, updates flag 0x20 and plays the equip sound. */
void port_TItemMag_OnEquipSpawnEffects(CPUState* ctx){
    enum { OWNER=0xF0, FLAGS=0x194, BITS=0x180, MOTION=0x1DC, SCENE=0x1DE, VALUE_A=0x1E4, VALUE_B=0x1E6,
           OWNER_POS=0x38, VTABLE_FIELD=0x18, SLOT_GET_MOTION=0x40, FLAG_BLASTS_APPLIED=0x10, FLAG_HAS_NO_BIT1=0x20 };
    u32 mag=ctx->gpr[3];
    /* Photon blasts are applied unless the owner is in state 2. */
    g_w32(ctx,mag+FLAGS,0);
    if(!guest_call(ctx,PSO3_TObjPlayer_IsState324Eq2,g_u32(ctx,mag+OWNER))){g_w32(ctx,mag+FLAGS,FLAG_BLASTS_APPLIED);guest_call(ctx,PSO3_TItemMag_ApplyPhotonBlastsToOwner,mag);}
    guest_call(ctx,PSO3_TItemMag_Activate,mag,1);
    g_w16(ctx,mag+MOTION,(u16)vcall12(ctx,g_u32(ctx,mag+OWNER),VTABLE_FIELD,SLOT_GET_MOTION));
    if(g_s16(ctx,mag+SCENE)==-1)g_w16(ctx,mag+SCENE,(u16)guest_call(ctx,FN12_GetCurrentSub));
    g_w16(ctx,mag+VALUE_A,(u16)guest_call(ctx,PSO3_TObjEnemyBase_GetS16_32C,g_u32(ctx,mag+OWNER)));
    g_w16(ctx,mag+VALUE_B,(u16)guest_call(ctx,PSO3_TObj_GetS16_32E,g_u32(ctx,mag+OWNER)));
    if(guest_call(ctx,PSO3_Bits32_Test_8001968C,mag+BITS,1))g_w32(ctx,mag+FLAGS,g_u32(ctx,mag+FLAGS)&~(u32)FLAG_HAS_NO_BIT1);
    else g_w32(ctx,mag+FLAGS,g_u32(ctx,mag+FLAGS)|(u32)FLAG_HAS_NO_BIT1);
    if(!guest_call(ctx,PSO3_TItem_TestFlag40_8005C534,mag)&&!guest_call(ctx,PSO3_TItemMag_Is324Eq7,g_u32(ctx,mag+OWNER)))
        guest_call(ctx,PSO3_SE_Play_80130608,0x40009E0Au,g_u32(ctx,mag+OWNER)+OWNER_POS,0,0);
}

/** 8012F57C PSO3_CardModule_WeaponRandom_Start (77 instructions).
 * No arguments: open the weapon-random file for the current mode, clear the four per-view
 * buffers and allocate one (or four in split screen) 0x140-byte buffers. */
void port_CardModule_WeaponRandom_Start(CPUState* ctx){
    enum { BUFFER_BYTES=0x140 };
    const u32 BUFFERS=G_BUFFERS;
    u32 path;
    /* Pick the file name by difficulty (0 Normal, 1 Hard, 2 VeryHard, 3 Ultimate). */
    switch((s32)g_u32(ctx,G_CARDSRV_MODE)){
    case 1:path=G_STR_WEAPON_RANDOM_HARD_REL;break;   /* "WeaponRandomHard.rel" */
    case 2:path=G_STR_WEAPON_RANDOM_VERY_HARD_REL;break;   /* "WeaponRandomVeryHard.rel" */
    case 3:path=G_STR_WEAPON_RANDOM_ULTIMATE_REL;break;   /* "WeaponRandomUltimate.rel" */
    default:path=G_STR_WEAPON_RANDOM_NORMAL_REL;break;   /* "WeaponRandomNormal.rel" */
    }
    g_w32(ctx,G_WEAPON_RANDOM_FILE,guest_call(ctx,PSO3_FileEntry_Create,path));
    for(u32 i=0;i<4;i++)g_w32(ctx,BUFFERS+i*4,0);
    if(guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)==1){
        for(u32 i=0;i<4;i++){u32 buffer=guest_call(ctx,PSO3_OperatorNew_800A5494,BUFFER_BYTES);g_w32(ctx,BUFFERS+i*4,buffer);}
    }else g_w32(ctx,BUFFERS,guest_call(ctx,PSO3_OperatorNew_800A5494,BUFFER_BYTES));
    g_w32(ctx,SMALL_DATA(-0x514C),0);
}

/** 802E5010 PSO3_TmpBuf_AcquireCardARamA2 (79 instructions).
 * r3 = package owner, r4 = file id. Finds the card texture file, reads it into a temporary
 * buffer (shared temp buffer when small enough, else heap) and parses an AE package from it.
 * Returns the package or 0. */
void port_TmpBuf_AcquireCardARamA2(CPUState* ctx){
    enum { STK_FILE_SIZE=8, STK_KEY=0xC, KEY_WORD0=0, KEY_WORD1=4, KEY_HALF=8, KEY_BYTE=0xA, PACKAGE_BYTES=0x5C,
           SIZE_PAD=0x20, TEMP_BUF_MAX=0x37000 };
    u32 owner=ctx->gpr[3],file=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    /* Look up the file size (stored at sp+8). */
    if(!guest_call(ctx,PSO3_CardTexAram_Find_ThunkB,1,file,sp+STK_FILE_SIZE,0)){ctx->gpr[3]=0;port_frame_leave(ctx,0x30);return;}
    const u32 key=0x8042AE4Cu;   /* temp-buffer key: 11 bytes copied onto the stack */
    u32 w0=g_u32(ctx,key),w1=g_u32(ctx,key+KEY_WORD1),h=g_u16(ctx,key+KEY_HALF),b=g_u8(ctx,key+KEY_BYTE);
    g_w32(ctx,sp+STK_KEY,w0);g_w32(ctx,sp+STK_KEY+KEY_WORD1,w1);g_w16(ctx,sp+STK_KEY+KEY_HALF,(u16)h);g_w8(ctx,sp+STK_KEY+KEY_BYTE,(u8)b);
    /* Buffer: the shared temp buffer when the file fits (0x37000 bytes), else a heap block. */
    u32 temp=0,heap=0,buffer=0,package=0;
    if(guest_call(ctx,PSO3_GetGlobal5DDC_8001B7E0)&&(s32)g_u32(ctx,sp+STK_FILE_SIZE)<=TEMP_BUF_MAX){temp=guest_call(ctx,PSO3_TmpBuf_Alloc,sp+STK_KEY);buffer=temp;}
    if(!buffer){heap=guest_call(ctx,FN12_SysAlloc2,g_u32(ctx,sp+STK_FILE_SIZE)+SIZE_PAD);buffer=heap;}
    /* Read the file and parse the AE package from it. */
    if(guest_call(ctx,PSO3_File_ReadBlockToAram_ThunkB,1,file,buffer,g_u32(ctx,sp+STK_FILE_SIZE)+SIZE_PAD,0)){
        package=guest_call(ctx,FN12_HeapAlloc,PACKAGE_BYTES);
        if(package)package=guest_call(ctx,PSO3_AePackage_CreateAndParse,package,owner,buffer);
    }
    /* Release whichever buffer was used. */
    if(heap)guest_call(ctx,FN12_SysFreeIfNotNull,heap);
    if(temp)guest_call(ctx,PSO3_TmpBuf_ReleaseByKey,sp+STK_KEY);
    ctx->gpr[3]=package;port_frame_leave(ctx,0x30);
}

/** 802A786C PSO3_BattleResult_GetPlayerName (70 instructions).
 * r3 = player index, r4 = destination (19 chars). Copies the player's display name, or the
 * default/placeholder string when the player is absent or a CPU. No result. */
void port_BattleResult_GetPlayerName(CPUState* ctx){
    enum { PLAYERINFO_IS_CPU=7, TEXT_GROUP=0x29, TEXT_NAME_PLACEHOLDER=0x12, NAME_CHARS=0x13 };
    const u32 STRNCPY=SDK_strncpy,TEXT=PSO3_Text_GetString_8008DBDC;
    u32 player=ctx->gpr[3],out=ctx->gpr[4],name;
    /* Name source: default string, placeholder text, a battle context name, or the guild card name. */
    if(!guest_call(ctx,PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk2,player))name=g_u32(ctx,SMALL_DATA(-0x6A60));
    else{
        s32 choice=(s32)guest_call(ctx,PSO3_RuleMenu_GetPlayerChoice,player);
        if(choice<0)name=guest_call(ctx,TEXT,TEXT_GROUP,TEXT_NAME_PLACEHOLDER);
        else{
            u32 info=guest_call(ctx,PSO3_Battle_GetPlayerInfo54,(u32)(s32)(s16)player);
            if(g_s8(ctx,info+PLAYERINFO_IS_CPU))name=guest_call(ctx,TEXT,TEXT_GROUP,TEXT_NAME_PLACEHOLDER);
            else if(!guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,(u32)choice)){
                name=guest_call(ctx,PSO3_TCCAdGetCard_GetPlayerDisplayName,player,0);
                if(!name)name=guest_call(ctx,TEXT,TEXT_GROUP,TEXT_NAME_PLACEHOLDER);
            }else name=guest_call(ctx,PSO3_PlayerBattleCtx_GetName);
        }
    }
    guest_call(ctx,STRNCPY,out,name,NAME_CHARS);
}

/** 80289FC4 PSO3_BattlePrep_CheckTeamBalance (79 instructions).
 * No arguments. Checks the four deck-edit seats: with an empty seat, team battles (mode 2)
 * need both teams populated (flag 8) and others need equal non-empty teams (flag 4);
 * otherwise flag 0x10 marks a non-team seat that is not type 4. Returns the flags. */
void port_BattlePrep_CheckTeamBalance(CPUState* ctx){
    enum { DECKEDIT_SEAT_KINDS=0x5A10, SEAT_KIND_STRIDE=2, SEAT_KIND_EMPTY=-1, SEAT_KIND_TEAM_OK=4,
           MODE_TEAM_BATTLE=2, TEAM_FLAG_NEEDS_SEATS_TEAM_MODE=8, TEAM_FLAG_UNEQUAL_TEAMS=4, TEAM_FLAG_NON_TEAM_SEAT=0x10 };
    u32 edit=guest_call(ctx,PSO3_GetGlobal4150),flags=0;
    if(!edit||!guest_call(ctx,PSO3_TCDeckEdit_Get5A44,edit)){ctx->gpr[3]=0;return;}
    int other=0,empty=0;s32 team_a=0,team_b=0;
    for(s32 seat=0;seat<4;seat++){
        u32 kind=edit+DECKEDIT_SEAT_KINDS+(u32)seat*SEAT_KIND_STRIDE; /* seat kind byte */
        if(g_s8(ctx,kind)==SEAT_KIND_EMPTY)empty=1;
        u32 entry=guest_call(ctx,PSO3_Table110_Get,(u32)seat);
        if(g_u8(ctx,entry)!=2){if(g_s8(ctx,kind)!=SEAT_KIND_TEAM_OK)other=1;}
        else if(seat<2)team_a++;else team_b++;
    }
    if(empty){
        if((s32)g_u32(ctx,G_STORY_MODE_WORD_EZ)==MODE_TEAM_BATTLE){if(!team_a||!team_b)flags|=TEAM_FLAG_NEEDS_SEATS_TEAM_MODE;}
        else if(!team_a||!team_b||team_a!=team_b)flags|=TEAM_FLAG_UNEQUAL_TEAMS;
    }else if(other)flags|=TEAM_FLAG_NON_TEAM_SEAT;
    ctx->gpr[3]=flags;
}

/** 8022C550 PSO3_Battle_RegisterPlayerEntry (69 instructions).
 * r3 = player index, r4 = player record, r5 = entry kind, r6 = skip deck copy. Creates any
 * missing player mirrors, stores the name and sends the player-entry packet. No result. */
void port_Battle_RegisterPlayerEntry(CPUState* ctx){
    enum { STK_PACKET=8, PKT_PLAYER=0x10, PKT_KIND=0x12, PKT_RECORD=0x14, PKT_SHORTS=0x28, PKT_TYPE=0x66, PKT_TYPE_ENTRY=3,
           RECORD_DECK=0x14, MIRROR_BYTES=0x1B7C };
    const u32 MIRRORS=G_PLAYER_TABLE,SET_NAME=PSO3_Battle_SetPlayerName;
    u32 player=ctx->gpr[3],record=ctx->gpr[4],kind=ctx->gpr[5],skip=ctx->gpr[6];
    u32 sp=port_frame_enter(ctx,0xA0);
    /* Create any of the four player mirrors that do not exist yet. */
    for(s32 i=0;i<4;i++)if(!g_u32(ctx,MIRRORS+(u32)i*4)){
        u32 mirror=guest_call(ctx,FN12_HeapAlloc,MIRROR_BYTES);
        if(mirror)guest_call(ctx,PSO3_PlayerMirror_Ctor,mirror,(u32)i,0);
    }
    /* Store the name (outside card battle always, in card battle only with a record). */
    if(!guest_call(ctx,FN12_IsCardBattle))guest_call(ctx,SET_NAME,record,player);
    if(guest_call(ctx,FN12_IsCardBattle)&&record)guest_call(ctx,SET_NAME,record,player);
    if(record){
        /* Build and send the player-entry packet. */
        u32 packet=sp+STK_PACKET;
        guest_call(ctx,PSO3_Packet_Init_Thunk2,packet);
        g_w16(ctx,packet+PKT_PLAYER,(u16)player);
        guest_call(ctx,PSO3_BattleEventRec_CopyB,packet+PKT_RECORD,record);
        g_w8(ctx,packet+PKT_KIND,(u8)kind);
        g_w8(ctx,packet+PKT_TYPE,PKT_TYPE_ENTRY);
        if(guest_call(ctx,PSO3_Battle_ValidateDeckServer,g_u32(ctx,G_CARD_RULER_CLIENT),record+RECORD_DECK,0)&&skip==0)
            guest_call(ctx,PSO3_Table_Copy31Shorts,g_u32(ctx,G_CARD_RULER_CLIENT),packet+PKT_SHORTS);
        guest_call(ctx,PSO3_ByteSwap16At2And16Alt19_Send,packet);
    }
    port_frame_leave(ctx,0xA0);
}

/** 80218CD8 PSO3_BattleTable_CopyRecord (67 instructions).
 * r3 = source record {s16 a, s16 b, -, s16 length, bytes...}. Copies the two counters
 * (clamped to 0..999) and up to 255 bytes into the battle table object. No result. */
void port_BattleTable_CopyRecord(CPUState* ctx){
    enum { LENGTH=0x6920, CURSOR=0x6924, VALUE_A=0x6928, VALUE_B=0x692C, DATA=0x6804, MARK=0x6800, POS=0x67FC,
           REC_A=0, REC_B=2, REC_LENGTH=6, REC_BYTES=8, COUNTER_MAX=999, LENGTH_MAX=0xFF };
    u32 record=ctx->gpr[3];
    if(!record)return;
    u32 table=guest_call(ctx,PSO3_Table8046d298_Get8,0),object=0;
    if(table)object=guest_call(ctx,PSO3_Obj_GetA8);
    if(!object)return;
    /* Counters, clamped to 0..999. */
    g_w32(ctx,object+VALUE_A,(u32)g_s16(ctx,record+REC_A));
    g_w32(ctx,object+VALUE_B,(u32)g_s16(ctx,record+REC_B));
    if((s32)g_u32(ctx,object+VALUE_A)<0)g_w32(ctx,object+VALUE_A,0);
    if((s32)g_u32(ctx,object+VALUE_B)<0)g_w32(ctx,object+VALUE_B,0);
    if((s32)g_u32(ctx,object+VALUE_B)>COUNTER_MAX)g_w32(ctx,object+VALUE_B,COUNTER_MAX);
    if((s32)g_u32(ctx,object+VALUE_A)>COUNTER_MAX)g_w32(ctx,object+VALUE_A,COUNTER_MAX);
    /* Text bytes: length clamped to 255, NUL-terminated, cursor reset. */
    s32 length=g_s16(ctx,record+REC_LENGTH);
    if(length<0)return;
    if(length>LENGTH_MAX)length=LENGTH_MAX;
    g_w32(ctx,object+LENGTH,(u32)length);
    g_w8(ctx,object+(u32)length+DATA,0);
    g_w32(ctx,object+CURSOR,0);
    if(length>0){
        guest_call(ctx,SDK_memmove,object+DATA,record+REC_BYTES,(u32)length);
        g_w32(ctx,object+MARK,0xFFFFFFFFu);g_w32(ctx,object+POS,0);
    }else{g_w32(ctx,object+MARK,0);g_w32(ctx,object+POS,0);}
}

/** 8030D43C PSO3_CardReward_GetBattleModeKey (72 instructions).
 * r3 = player. Classifies the finished battle for rewards: card battle 5 (special) / 4
 * (two or more humans) / -1, team mode 1, solo mode 3 (an opposing human exists) / 2. */
void port_CardReward_GetBattleModeKey(CPUState* ctx){
    enum { CLIENT_TEAM=0x10, PLAYERINFO_IS_CPU=7 };
    const u32 CLIENT=PSO3_CardClient_GetField18C;
    s32 player=(s32)ctx->gpr[3],key;
    if(guest_call(ctx,FN12_IsCardBattle)){
        if(g_s8(ctx,G_BATTLE_SPECIAL_MODE))key=5;
        else{
            s32 humans=0;
            for(u32 i=0;i<4;i++)if(guest_call(ctx,PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk2,i)==1)humans++;
            key=humans>=2?4:-1;
        }
    }else{
        s32 mode=(s32)g_u32(ctx,G_STORY_MODE_WORD_EZ);
        if(mode==2)key=1;
        else if(mode!=1)key=-1;
        else{
            u32 client=guest_call(ctx,CLIENT,(u32)(s32)(s16)player);
            if(!client)key=-1;
            else{
                u32 team=g_u32(ctx,client+CLIENT_TEAM);key=2;
                for(s32 i=0;i<4;i++){
                    if(i==player)continue;
                    u32 other=guest_call(ctx,CLIENT,(u32)i);
                    if(!other||g_u32(ctx,other+CLIENT_TEAM)==team)continue;
                    u32 info=guest_call(ctx,PSO3_Battle_GetPlayerInfo54,(u32)i);
                    if(info&&!g_s8(ctx,info+PLAYERINFO_IS_CPU)){key=3;break;}
                }
            }
        }
    }
    ctx->gpr[3]=(u32)key;
}

/* Offsets in the card-battle AE frame renderer (TCardAeFrmRenderer), shared by Create and Dtor. */
enum { AEFRM_VTABLE=0x88, AEFRM_COUNTED=0xFC, AEFRM_COLOR_A=0x54, AEFRM_COLOR_B=0x58, AEFRM_FIELD_D8=0xD8,
       AEFRM_SEAT_FLAG=0xDC, AEFRM_CHILD_E0=0xE0, AEFRM_CHILD_E4=0xE4, AEFRM_CHILD_E8=0xE8, AEFRM_CHILD_EC=0xEC,
       AEFRM_CHILD_F0=0xF0, AEFRM_FIELD_F4=0xF4, AEFRM_FIELD_F8=0xF8 };

/** 8030CE84 PSO3_TAeAnimClipPlayer_CreateForCardBattle (67 instructions).
 * r3 = renderer frame. Constructs the base frame, sets defaults and creates the two battle
 * resource clip players (0x424, 0x427). Returns the frame. */
void port_TAeAnimClipPlayer_CreateForCardBattle(CPUState* ctx){
    u32 frame=ctx->gpr[3];
    /* Base frame, vtable, defaults. */
    guest_call(ctx,PSO3_TCAeFrm_Ctor,frame);
    g_w32(ctx,frame+AEFRM_VTABLE,G_VT_TCARDAEFRMRENDERER);
    g_w32(ctx,frame+AEFRM_FIELD_D8,0);
    g_w32(ctx,frame+AEFRM_COLOR_A,0xFFFFFFu);g_w32(ctx,frame+AEFRM_COLOR_B,0xFFFFFFu);
    g_w32(ctx,frame+AEFRM_SEAT_FLAG,0);g_w32(ctx,frame+AEFRM_CHILD_E0,0);g_w32(ctx,frame+AEFRM_CHILD_E4,0);
    /* The seat flag is set in card battle when the HUD seat is 4 or more. */
    if(guest_call(ctx,FN12_IsCardBattle)&&(s32)g_u32(ctx,G_GAME_HUD_SEAT)>=4)g_w32(ctx,frame+AEFRM_SEAT_FLAG,1);
    /* Create the two clip players (0x424, 0x427) from the battle resources into +0xE8 / +0xEC. */
    u32 resources=guest_call(ctx,PSO3_BattleRes_GetLazy_802255C4,0xC,1);
    g_w32(ctx,frame+AEFRM_CHILD_E8,0);g_w32(ctx,frame+AEFRM_CHILD_EC,0);g_w32(ctx,frame+AEFRM_CHILD_F0,0);
    if(resources){
        static const u32 clips[2]={0x424,0x427};
        for(int i=0;i<2;i++){
            u32 player=guest_call(ctx,PSO3_SysAlloc_8002C654,0x88);
            if(player)player=guest_call(ctx,PSO3_TAeAnimClipPlayer_Ctor2_8024F838,player,resources,clips[i],0,1);
            g_w32(ctx,frame+AEFRM_CHILD_E8+(u32)i*4,player);
        }
    }
    g_w32(ctx,frame+AEFRM_FIELD_F4,0);g_w32(ctx,frame+AEFRM_FIELD_F8,0);g_w32(ctx,frame+AEFRM_COUNTED,0);
    ctx->gpr[3]=frame;
}

/** 8030CD54 PSO3_TCardAeFrmRenderer_Dtor (76 instructions).
 * r3 = renderer frame, r4 = delete flag. Releases the active counter and the five child
 * objects (virtual destructor with flag 1), destroys the base and frees when r4 > 0. */
void port_TCardAeFrmRenderer_Dtor(CPUState* ctx){
    u32 frame=ctx->gpr[3],flag=ctx->gpr[4];
    if(!frame){ctx->gpr[3]=0;return;}
    g_w32(ctx,frame+AEFRM_VTABLE,G_VT_TCARDAEFRMRENDERER);
    if(g_u32(ctx,frame+AEFRM_COUNTED)){g_w32(ctx,frame+AEFRM_COUNTED,0);g_w32(ctx,G_GAME_TARGET_SELECTORS_OPEN,g_u32(ctx,G_GAME_TARGET_SELECTORS_OPEN)-1);}
    static const u32 children[5]={0xE4,0xE0,0xEC,0xE8,0xF0};
    for(int i=0;i<5;i++){
        u32 child=g_u32(ctx,frame+children[i]);
        if(child)guest_call(ctx,g_u32(ctx,g_u32(ctx,child)+8),child,1);
    }
    guest_call(ctx,PSO3_TCAeFrm_Dtor,frame,0);
    if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,frame);
    ctx->gpr[3]=frame;
}

/** 80305590 PSO3_BattleStats_GetCardFlag (69 instructions).
 * r3 = player, r4 = apply ownership mask. Builds bits 1/2/4/8 for obtainable card
 * categories 2..5 (0x10 when all four), optionally clearing owned bits. Returns the flags. */
void port_BattleStats_GetCardFlag(CPUState* ctx){
    enum { KIND_FIRST=2, KIND_LAST=5, FLAGS_ALL_KINDS=0xF, FLAG_ALL=0x10, OWNED_SLOTS=5 };
    u32 player=ctx->gpr[3],apply=ctx->gpr[4];
    u32 stats=guest_call(ctx,PSO3_GetBattleStats);
    if(!stats){ctx->gpr[3]=0;return;}
    u32 flags=0;
    /* One bit per category 2..5 that still has obtainable cards (stats are scrambled in memory). */
    guest_call(ctx,PSO3_BattleStats_Unscramble);
    for(u32 kind=KIND_FIRST;kind<=KIND_LAST;kind++)if(guest_call(ctx,PSO3_CardCollection_CountObtainable_Thunk,stats,kind))flags|=1u<<(kind-KIND_FIRST);
    if(flags==FLAGS_ALL_KINDS)flags|=FLAG_ALL;
    guest_call(ctx,PSO3_BattleStats_Scramble,stats);
    /* Optionally drop the bits of already-owned entries. */
    if(apply)for(u32 i=0;i<OWNED_SLOTS;i++){
        u32 owned=guest_call(ctx,FN12_IsCardBattle)?guest_call(ctx,PSO3_CardFlag_TestOrOwned_Thunk,0,i):guest_call(ctx,PSO3_CardFlag_TestOrOwned_Thunk,player,i);
        if(owned)flags&=~guest_call(ctx,PSO3_Table_GetMaskBit,i);
    }
    ctx->gpr[3]=flags;
}

/** 802A71EC PSO3_TPostBattleOutcome_State5_ResolveOutcome (71 instructions).
 * r3 = post-battle sequence. Awards deck cards and selects the next outcome state (+0x94):
 * team win 1, story chapter 7, map bin 5, story advance 4/3, special 6, else 0; then moves
 * the sequence to state 1 (clearing the special flag) or 2. */
void port_TPostBattleOutcome_State5_ResolveOutcome(CPUState* ctx){
    enum { SEQ_OUTCOME=0x94, OUTCOME_NONE=0, OUTCOME_TEAM_WIN=1, OUTCOME_STORY_ADVANCE=3, OUTCOME_STORY_ADVANCE_MAP=4,
           OUTCOME_MAP_BIN=5, OUTCOME_SPECIAL=6, OUTCOME_STORY_CHAPTER=7, STATE_SPECIAL_DONE=1, STATE_NORMAL=2 };
    const u32 ADD_FROM_DRAFT=PSO3_DeckCard_AddFromDraft,HAS_MAP_BIN=PSO3_Scenario_HasMapBinForScene;
    u32 seq=ctx->gpr[3],outcome;
    /* Choose the outcome (and award cards). */
    if((s32)g_u32(ctx,G_STORY_MODE_WORD_EZ)==2&&guest_call(ctx,PSO3_TCCAdBattleResult_Team_GetPlayerTeam_Thunk)){guest_call(ctx,ADD_FROM_DRAFT);outcome=OUTCOME_TEAM_WIN;}
    else if(guest_call(ctx,PSO3_Scenario_GetCurrentIfBattleMode2Alt2)){
        guest_call(ctx,PSO3_DeckCard_AddBatchAndAssignFlag);guest_call(ctx,PSO3_Story_GetUnlockVariant);guest_call(ctx,PSO3_Global_Set4104Clamped4);outcome=OUTCOME_STORY_CHAPTER;
    }else if(guest_call(ctx,HAS_MAP_BIN))outcome=OUTCOME_MAP_BIN;
    else{
        guest_call(ctx,ADD_FROM_DRAFT);
        if(guest_call(ctx,PSO3_Scenario_GetCurrentIfBattleMode2Alt3)){
            guest_call(ctx,PSO3_Scenario_GetCurrentIfBattleMode2);guest_call(ctx,PSO3_Global_StoreObject2eb0);guest_call(ctx,PSO3_Story_TryAdvanceMap);
            outcome=guest_call(ctx,HAS_MAP_BIN)?OUTCOME_STORY_ADVANCE_MAP:OUTCOME_STORY_ADVANCE;
        }else outcome=g_s8(ctx,G_BATTLE_SPECIAL_MODE)?OUTCOME_SPECIAL:OUTCOME_NONE;
    }
    /* Store it and move on: special battles go to state 1 (clearing the flag), others to 2. */
    g_w32(ctx,seq+SEQ_OUTCOME,outcome);
    if(g_s8(ctx,G_BATTLE_SPECIAL_MODE)){guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,seq,STATE_SPECIAL_DONE);g_w8(ctx,G_BATTLE_SPECIAL_MODE,0);}
    else guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,seq,STATE_NORMAL);
}

/* Window controller setup shared by the card-mode start functions. */
static void window_ctrls12(CPUState* ctx){
    u32 main=guest_call(ctx,FN12_HeapAlloc,0x1C);
    if(main)guest_call(ctx,PSO3_TWindowCtrlMain_Ctor,main);
    u32 ctrl=guest_call(ctx,FN12_HeapAlloc,0xEC);
    if(ctrl)guest_call(ctx,PSO3_TWindowCtrl_Ctor,ctrl,g_u32(ctx,G_WINDOWCTRL_OWNER));
    for(u32 preset=0;preset<=3;preset++)guest_call(ctx,PSO3_Window_ApplyDefaultPreset,preset);
}

/** 80296E78 PSO3_CardMode16_Result_Start (67 instructions).
 * No arguments: start the battle-result card mode: run its init table, create windows, play
 * the result BGM, apply end ratings, snapshot the player records and send the result packet. */
void port_CardMode16_Result_Start(CPUState* ctx){
    enum { STK_PACKET=8, PLAYER_RECORD_STRIDE=0x54 };
    u32 sp=port_frame_enter(ctx,0x30);
    guest_call(ctx,PSO3_InitTable_RunForward,G_PTR_CARD_MODULE_MOD_TEX_VARIANT1_START,0x28);
    window_ctrls12(ctx);
    guest_call(ctx,PSO3_Window_ApplyPreset_ThunkB,g_u32(ctx,G_GAME_HUD_SEAT));
    guest_call(ctx,PSO3_Object_SetStateBit6);
    guest_call(ctx,PSO3_ShortCut_Call1547d4IfActive);
    guest_call(ctx,PSO3_BGM_PlayFile_8013125C,G_STR_RESALT_ADX);
    guest_call(ctx,PSO3_Battle_ApplyEndRatingsWithAlloc,g_u32(ctx,G_TOBJECT_PARENT));
    guest_call(ctx,PSO3_Struct18_CopyMixed,G_BATTLE_POINTS_HALF,G_GAME_TURN_SE_MODE);
    /* Snapshot the four player records, then send the result packet. */
    for(u32 i=0;i<4;i++){
        u32 block=guest_call(ctx,PSO3_Battle_GetPlayerBlock38_8022C75C,i);
        guest_call(ctx,PSO3_BattleEventRec_Copy,G_BATTLE_EVENT_PLAYER_RECORDS+i*PLAYER_RECORD_STRIDE,block);
    }
    guest_call(ctx,PSO3_Packet_Init_Thunk6,sp+STK_PACKET);
    guest_call(ctx,PSO3_Packet_Send_Thunk11,sp+STK_PACKET);
    port_frame_leave(ctx,0x30);
}

/** 80232E74 PSO3_CardMode00_UnguisLapis_Start (71 instructions).
 * No arguments: start the main card-battle mode: init table, card window/info textures,
 * battle HUD, game object and windows (unless scene init aborted), then fog and lighting. */
void port_CardMode00_UnguisLapis_Start(CPUState* ctx){
    enum { GAME_OBJECT_BYTES=0x178 };
    const u32 LOG=PSO3_DebugLog_FileLine,ABORTED=PSO3_SceneInit_IsAborted;
    /* Each LOG call marks a startup step with a debug string. */
    guest_call(ctx,LOG,G_STR_MAP_SET_CARD_BATTLE_TOP);
    guest_call(ctx,PSO3_InitTable_RunForward,G_PTR_CARD_MODULE_WEAPON_RANDOM_START_A9B0,0x48);
    guest_call(ctx,LOG,G_STR_MAP_SET_CARD_BATTLE_AFTER_TABLE);
    guest_call(ctx,PSO3_Scene_CurrentSub_Call4ae38);
    guest_call(ctx,LOG,G_STR_MAP_SET_CARD_BATTLE_AFTER_ENEMY);
    guest_call(ctx,LOG,G_STR_MAP_SET_CARD_BATTLE_AFTER_ITEM);
    guest_call(ctx,PSO3_Tex_LoadCardWindow);
    guest_call(ctx,LOG,G_STR_MAP_SET_CARD_BATTLE_AFTER_WINDOW);
    guest_call(ctx,PSO3_Tex_LoadInfoDsp);
    guest_call(ctx,LOG,G_STR_MAP_SET_CARD_BATTLE_AFTER_DSP);
    guest_call(ctx,PSO3_BattleHud_Create);
    if(guest_call(ctx,ABORTED))return;
    u32 game=guest_call(ctx,FN12_HeapAlloc,GAME_OBJECT_BYTES);
    if(game)guest_call(ctx,PSO3_TCGame_Ctor,game,g_u32(ctx,G_WEIGHT_OWNER_PTR));
    if(guest_call(ctx,ABORTED))return;
    /* Windows, then fog and lighting. */
    window_ctrls12(ctx);
    guest_call(ctx,LOG,G_STR_MAP_SET_CARD_BATTLE_AFTER_ALL);
    guest_call(ctx,PSO3_Fog_LoadTable);
    guest_call(ctx,PSO3_Fog_InitForScene);
    guest_call(ctx,PSO3_Nop_8002e7b8);
    guest_call(ctx,PSO3_Light_ApplySceneEntry);
}

/** 8021729C PSO3_ActionPool_GetRecordViaThunk (49 instructions).
 * r3 = action pool, r4 = seat filter (-1 = any). When the first record is in phase 5/6,
 * walks the consecutive phase-5/6 records (stopping after a phase-5 one) and clears flag 8
 * on those matching the seat. Leaves the last record (or 0) in r3. */
void port_ActionPool_GetRecordViaThunk(CPUState* ctx){
    enum { ACTION_SEAT=0x50, ACTION_FLAGS=0x154, ACTION_FLAG_PENDING=8, PHASE_FIRST=5, PHASE_AFTER_LAST=7, PHASE_5=5, PHASE_6=6 };
    const u32 GET_RECORD=PSO3_ActionPool_GetRecord_802175C8;
    u32 pool=ctx->gpr[3];s32 seat=(s32)ctx->gpr[4];
    u32 record=guest_call(ctx,GET_RECORD,pool,0);
    if(!record)return;
    s32 phase=(s32)g_u32(ctx,record);
    if(phase>=PHASE_AFTER_LAST||phase<PHASE_FIRST)return;
    for(u32 index=0;;){
        record=guest_call(ctx,GET_RECORD,pool,index);
        if(!record)return;
        phase=(s32)g_u32(ctx,record);
        if(phase!=PHASE_6&&phase!=PHASE_5)return;
        u32 flags=g_u32(ctx,record+ACTION_FLAGS);
        if((flags&ACTION_FLAG_PENDING)&&(seat==-1||g_s8(ctx,record+ACTION_SEAT)==seat))g_w32(ctx,record+ACTION_FLAGS,flags&~(u32)ACTION_FLAG_PENDING);
        index++;
        if((s32)g_u32(ctx,record)==PHASE_5)return;
    }
}

/** 801E726C PSO3_CardReq_Req8046d700_SetEventCode (72 instructions).
 * r3 = card request. For request kind 1, fills the active action record from the seat's
 * Nth phase-5/6 action (seat, card id), sets code 0xA, flag and a timeout of 60 or 300
 * frames; then forwards to the 8046DC68 request handler. No result. */
void port_CardReq_Req8046d700_SetEventCode(CPUState* ctx){
    enum { REQ_KIND=0x14, REQ_INDEX=0x18, ACTION_OWNER=0x151, ACTION_CARDREF=0x58,
           REC_CODE=0, REC_CARD=8, REC_OWNER=0x6C, REC_FLAG=0x78, REC_TIMEOUT=0x7C,
           CODE_EVENT=0xA, TIMEOUT_SHORT=0x3C, TIMEOUT_LONG=0x12C };
    const u32 FIND_ACTIVE=PSO3_ActionList_FindActive,SEAT=PSO3_Card_GetSeatIndex_801DD2DC,ACTIVE_RECORD=PSO3_ActionList_GetActiveRecord_801E5F24;
    u32 req=ctx->gpr[3],action=0;
    /* Find the seat's Nth phase-5/6 action for this request. */
    guest_call(ctx,FIND_ACTIVE,req);
    u32 seat=guest_call(ctx,SEAT);
    u32 pool=guest_call(ctx,PSO3_ActionPool_GetInstance_80217294,(u32)(s32)(s16)seat);
    if(pool){
        guest_call(ctx,FIND_ACTIVE,req);
        seat=guest_call(ctx,SEAT);
        action=guest_call(ctx,PSO3_ActionPool_FindNthPhase56Record,pool,(u32)(s32)(s16)seat,g_u32(ctx,req+REQ_INDEX));
    }
    if((s32)g_u32(ctx,req+REQ_KIND)==1){
        /* Fill the active record: owner and card id from the action, code, flag, timeout. */
        if(action){
            s32 owner=g_s8(ctx,action+ACTION_OWNER);
            g_w32(ctx,guest_call(ctx,ACTIVE_RECORD,req)+REC_OWNER,(u32)owner);
            s32 card=(s16)guest_call(ctx,PSO3_CardRef_ToCardId_801E9C00,(u32)g_s16(ctx,action+ACTION_CARDREF));
            g_w32(ctx,guest_call(ctx,ACTIVE_RECORD,req)+REC_CARD,(u32)card);
        }
        g_w32(ctx,guest_call(ctx,ACTIVE_RECORD,req)+REC_CODE,CODE_EVENT);
        g_w32(ctx,guest_call(ctx,ACTIVE_RECORD,req)+REC_FLAG,1);
        guest_call(ctx,FIND_ACTIVE,req);
        u32 timeout;
        if(guest_call(ctx,PSO3_Object_Get78Bit0))timeout=TIMEOUT_SHORT;
        else{guest_call(ctx,FIND_ACTIVE,req);timeout=guest_call(ctx,PSO3_Battle_GetPlayerSub8CIfCardBattle_Thunk)?TIMEOUT_SHORT:TIMEOUT_LONG;}
        g_w32(ctx,guest_call(ctx,ACTIVE_RECORD,req)+REC_TIMEOUT,timeout);
    }
    guest_call(ctx,PSO3_CardReq_Req8046dc68_SetEventCode,req);
}

/* WordSelect fields (named in readability round 3). */
enum {
    WSTRFIELD_SCROLL_PAIR = 0x44,   /* vec2 scroll pair copied from the active entry window */
};

/** 801C93AC PSO3_WordSelect_CreateStringField (60 instructions).
 * r3 = Word Select window, r4 = field index (0 or 1). Creates the string field for the
 * current entry's text at the index's preset position and stores it at +0x74[index]. */
void port_WordSelect_CreateStringField(CPUState* ctx){
    enum { WS_CURRENT=0x20, WS_ENTRIES=0x24, WS_FIELDS=0x74 };
    u32 window=ctx->gpr[3],index=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    guest_call(ctx,PSO3_Object_GetScrollPair,g_u32(ctx,window+WS_ENTRIES+(g_u32(ctx,window+WS_CURRENT)<<2)),sp+0x18);
    u32 text=guest_call(ctx,PSO3_TWindow_GetEntryText,g_u32(ctx,window+WS_ENTRIES+(g_u32(ctx,window+WS_CURRENT)<<2)));
    if(text){
        /* Position {x, y} and size {width, y} pairs on the stack (float words copied as is). */
        u32 pos=index==0?GUEST_R2-0x4D24:GUEST_R2-0x4D18;
        g_w32(ctx,sp+0x10,g_u32(ctx,pos));g_w32(ctx,sp+0x14,g_u32(ctx,pos+4));
        g_w32(ctx,sp+8,g_u32(ctx,GUEST_R2-0x4DA0));g_w32(ctx,sp+0xC,g_u32(ctx,sp+0x14));
        set_fpr(ctx,0,g_f32(ctx,sp+0x14));
        set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x4D1C));
        u32 field=guest_call(ctx,PSO3_TWindowDD_NewStringField,sp+0x10,sp+8,text,1);
        if(field){
            set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x4CD8));
            guest_call(ctx,PSO3_TWindowBase_SetPriorityAndReinsert,field);
            guest_call(ctx,PSO3_TWindowText_MeasureWrapDefault_Thunk,field);
            guest_call(ctx,PSO3_Vec2_Copy_8002AE98,field+WSTRFIELD_SCROLL_PAIR,sp+0x18);
            guest_call(ctx,PSO3_TWindowDD_WS_String_ResetPosAndSet54,field,g_u32(ctx,GUEST_R2-0x4DB0));
            g_w32(ctx,window+WS_FIELDS+(index<<2),field);
        }
    }
    port_frame_leave(ctx,0x30);
}

/** 801A2958 PSO3_TAdSinglePlyChrSelectGC_StateOpenGuildCard (80 instructions).
 * r3 = character-select state. B cancels (sound, state 0xB); a parent in state 1 closes the
 * message and returns to state 0; otherwise opens the guild card file, going to state 3 on
 * success and showing a wait message after 10 frames. No result. */
void port_TAdSinglePlyChrSelectGC_StateOpenGuildCard(CPUState* ctx){
    enum { CHRSEL_STATE=0x20, CHRSEL_STATE_FRAME=0x1C, CHRSEL_PARENT=0x28, MESSAGE=0x40 };
    u32 self=ctx->gpr[3];
    if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,2)||guest_call(ctx,PSO3_Pad_IsPressedWithStick,G_PAD_RECORD_COPY,2)){
        guest_call(ctx,PSO3_SE_Play_80130608,0x51426u,0,0,0);
        g_w32(ctx,self+CHRSEL_STATE,0xB);return;
    }
    if(guest_call(ctx,PSO3_TAdSinglePlyChrSelectGC_Parent_GetState,g_u32(ctx,self+CHRSEL_PARENT))==1){
        if(g_u32(ctx,self+MESSAGE)){guest_call(ctx,PSO3_Window_Close,g_u32(ctx,self+MESSAGE));g_w32(ctx,self+MESSAGE,0);}
        g_w32(ctx,self+CHRSEL_STATE,0);return;
    }
    if(guest_call(ctx,PSO3_MemCard_FinishAndClose,0))return;
    if(!guest_call(ctx,PSO3_MemCard_OpenByName,0,G_STR_CARD_GUILD_FALLBACK,1)){
        if(g_u32(ctx,self+MESSAGE)){guest_call(ctx,PSO3_Window_Close,g_u32(ctx,self+MESSAGE));g_w32(ctx,self+MESSAGE,0);}
        guest_call(ctx,PSO3_MemCard_CloseGuildCardFile);
        g_w32(ctx,self+CHRSEL_STATE,3);return;
    }
    s32 counter=(s32)g_u32(ctx,self+CHRSEL_STATE_FRAME)+1;
    g_w32(ctx,self+CHRSEL_STATE_FRAME,(u32)counter);
    if(counter>10&&!g_u32(ctx,self+MESSAGE))
        g_w32(ctx,self+MESSAGE,guest_call(ctx,PSO3_TAdChrSelASlotGC_CreateMessageWindow,g_u32(ctx,self+CHRSEL_PARENT),0,0x18));
}
