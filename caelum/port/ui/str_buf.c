/* Batch18: shared PAL menus, rendering, battle board and field-object updates. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
enum { VTABLE=0x18, ITEM_OWNER=0xF0, PLAYER_CURSOR=0x424,
       EFFECT_SLOTS=G_EFFECT_SLOTS, SET_UPDATE_METHODS=G_SET_UPDATE_METHODS };

/* Small-data globals (r13 offsets). */
#define SD_EFFECT_COUNT      (-0x4DE4)  /* u8: number of indirect-effect slots in use (max 6) */
#define SD_EFFECT_TEXTURE    (-0x506C)  /* u32: texture handed to new indirect effects */
#define SD_STRBUF_CURSOR     (-0x5080)  /* u32: write cursor of the shared string buffer */
#define SD_SET_UPDATE_INIT   (-0x5210)  /* s8: set-manager member descriptors copied once */
#define SD_LOADER_CURRENT    (-0x5AC4)  /* u32: current item loader */
#define SD_LOADER_PARENT     (-0x5AC0)  /* u32: parent object the loaded item attaches to */
#define SD_CITY_WARP_MODEL   (-0x5688)  /* u32: city scene object holding the warp animation */

/* Float constant pool (r2-relative) used below. */
#define CP_ANCHOR_X          (GUEST_R2-0x4360)  /* f32 330.0: frame circle centre x */
#define CP_ANCHOR_Y          (GUEST_R2-0x435C)  /* f32 250.0: frame circle centre y */
#define CP_ANCHOR_Z          (GUEST_R2-0x4364)  /* f32 0.0: z of the scratch vector */
#define CP_ANCHOR_RADIUS     (GUEST_R2-0x4358)  /* f32 0.1: minimum radial length before expanding */
#define CP_TRIGGER_RANGE     (GUEST_R2-0x6448)  /* f32 10.0: trigger activation range */
#define CP_WARP_ANIM_STEP    (GUEST_R2-0x6B98)  /* f32 4.0: city warp animation step per update */
#define CP_PARTICLE_DIST     (GUEST_R2-0x6B0C)  /* f32 160000.0: default culling distance (squared) */
#define CP_PARTICLE_DIST_FAR (GUEST_R2-0x6B10)  /* f32 2250000.0: culling distance in scene 14 / flag 0x84 */
#define CP_PARTICLE_DIST_ALL (GUEST_R2-0x6B08)  /* f32 100000000.0: culling distance when both flags are set */
#define CP_STR_COLON         (GUEST_R2-0x6518)  /* string literal appended between hours and minutes */
#define DOUBLE_INT_BIAS      G_WARP_BIAS_UNSIGNED_F64        /* f64 bias (0x4330000000000000 pattern) for int->double conversion */
#define DOUBLE_INT_BIAS_LO   G_DOUBLE_INT_BIAS_LO        /* low word of the same double */
#define SECONDS_PER_HOUR     3600u
#define SECONDS_PER_MINUTE   60u
#define SETS_PLAYERS_TABLE   G_OBJPLY_BY_ID_TABLE        /* table of 12 player object pointers */

/* Field offsets of the objects handled below. */
enum { SLOT_ANCHOR_VEC=8,            /* sp: scratch Vec3 for the slot position */
       LOADER_STATE=0x18, LOADER_VTABLE=0x14,
       SYNC_OWNER=0x10,
       SETMGR_STATE=0x1C,            /* set manager: index of the member-function descriptor */
       LOADER_PENDING=0x14,          /* shared loader: object being loaded */
       DOOR_VTABLE_ACTION=0x38, DOOR_DATA=0xB8, DOOR_STATE=0xAC, DOOR_MODEL=0xA4, MODEL_FLAGS=0x18,
       WENTRY_FLAGS=0x1E, WENTRY_OWNER=0x24, WENTRY_COUNTDOWN=0x2C,
       TRIGGER_PLAYERS=0x38, TRIGGER_NOTIFIED=0xAC,
       STRBUF_DIGITS=8,              /* sp: scratch digit bytes, least significant first */
       ENEMYSET_SIZE=0x48, ENEMYSET_FLAGS=2, ENEMYSET_ID=0xC,
       LOCK_ACTION_TARGET=0x1C,
       CURSOR_ATTACK_AREA=0x4EC, CURSOR_CARD_ID=0x4F8, CURSOR_TRADE_SLOT=0x510,
       CURSOR_RAMPS=0x5C, CURSOR_RAMP_SIZE=0x124,
       WARP_ANIM_TIME=0xC4, WARP_STACK_HI=8, WARP_STACK_LO=12,
       PART_POS=0x38, PART_ORIENT=0x5C, PART_FLAG_A=0x84, PART_FLAG_B=0x8C, PART_EFFECT=0x90,
       CAMERA_POS=0x178,
       PLAYER_PALETTE=0x500, PLAYER_BUTTONS=0x550, PLAYER_STATE_FLAGS=0x4AC, BINMODEL_MOTIONS=0x434 };
static u32 virtual_method(CPUState* ctx,u32 object,u32 field,u32 slot){return g_u32(ctx,g_u32(ctx,object+field)+slot);}
static void set_fpr(CPUState* ctx,double value){ctx->fpr[1]=value;ctx->ps1[1]=value;}
static void float_store18(CPUState* ctx,u32 at,float value){g_w32(ctx,at,lf_f32bits(value));}

/** 80219738 PSO3_StageComp_ChildHost_GetSlotAnchor (55 instructions).
 * r3=host,r4=slot,r5=transform output,r6=position output,r7=table,r8=transform kind.
 * Resolve the slot, query its position, then optionally its transform; return success. */
void port_StageComp_ChildHost_GetSlotAnchor(CPUState* ctx){
    u32 host=ctx->gpr[3],slot=ctx->gpr[4],transform=ctx->gpr[5],position=ctx->gpr[6];
    u32 table=ctx->gpr[7],kind=ctx->gpr[8],sp=port_frame_enter(ctx,0x30);
    u32 child=guest_call(ctx,PSO3_Table_GetSlotEntry,host,table,slot),ok=0;
    if(child){
        ok=guest_call(ctx,virtual_method(ctx,child,0x88,0x14),child,sp+SLOT_ANCHOR_VEC);
        if(ok){
            if(position)guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,position,sp+SLOT_ANCHOR_VEC);
            if(transform)ok=guest_call(ctx,virtual_method(ctx,child,0x88,kind?0xC:0x10),child,transform);
        }
    }
    ctx->gpr[3]=ok!=0;port_frame_leave(ctx,0x30);
}

/** 8019616C PSO3_Global5CF4_CheckActiveAndMode (35 instructions).
 * r3=effect kind. Find an indirect effect; clear its pending flag outside active modes.
 * Return its signed byte slot, or -1. */
void port_Global5CF4_CheckActiveAndMode(CPUState* ctx){
    u32 kind=ctx->gpr[3]&255;
    for(u32 i=0;i<g_u8(ctx,SMALL_DATA(SD_EFFECT_COUNT));i++){
        u32 effect=g_u32(ctx,EFFECT_SLOTS+i*4);
        if(effect&&(guest_call(ctx,PSO3_Object_GetByte25,effect)&255)==kind){
            if(!guest_call(ctx,PSO3_Global5CF4_ActiveAndModeNot2or4))guest_call(ctx,PSO3_Object_Clear46,g_u32(ctx,EFFECT_SLOTS+i*4));
            ctx->gpr[3]=(u32)(s32)(s8)i;return;
        }
    }
    ctx->gpr[3]=0xFFFFFFFFu;
}

/** 801960F0 PSO3_TEffIndirectCtrl_CreateAndSetup (31 instructions).
 * r3=effect kind. Allocate/setup a missing effect when fewer than six slots exist.
 * Allocation and texture setup have guest heap/render side effects. */
void port_TEffIndirectCtrl_CreateAndSetup(CPUState* ctx){
    u32 kind=ctx->gpr[3];
    if((s8)guest_call(ctx,PSO3_Global5CF4_CheckActiveAndMode,kind)>=0||g_u8(ctx,SMALL_DATA(SD_EFFECT_COUNT))>=6)return;
    u32 effect=guest_call(ctx,PSO3_Heap_Alloc_80134514,0x54);
    if(effect)effect=guest_call(ctx,PSO3_TEffIndirectCtrl_SetupTexture,effect,kind,g_u32(ctx,SMALL_DATA(SD_EFFECT_TEXTURE)));
    u32 count=g_u8(ctx,SMALL_DATA(SD_EFFECT_COUNT));g_w32(ctx,EFFECT_SLOTS+count*4,effect);
    g_w8(ctx,SMALL_DATA(SD_EFFECT_COUNT),count+1);
}

/** 80213078 PSO3_TCFrameItem_AdjustPosition (43 instructions).
 * r3=frame,r4=position. Expand positions beyond the owner's radial limit.
 * Keep single-precision intermediates and the guest vector scratch writes. */
void port_TCFrameItem_AdjustPosition(CPUState* ctx){
    u32 frame=ctx->gpr[3],position=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    if(guest_call(ctx,PSO3_TCAeFrm_HasOwner_802132EC,frame)){
        float x=(float)(g_f32(ctx,position)-g_f32(ctx,CP_ANCHOR_X));
        float y=(float)(g_f32(ctx,position+4)-g_f32(ctx,CP_ANCHOR_Y));
        float_store18(ctx,sp+8,x);float_store18(ctx,sp+12,y);
        g_w32(ctx,sp+16,g_u32(ctx,CP_ANCHOR_Z));guest_call(ctx,PSO3_Nj_Vec3_Length_8038725C,sp+8);
        double length=ctx->fpr[1];
        if(length>g_f32(ctx,CP_ANCHOR_RADIUS)){
            float cx=g_f32(ctx,CP_ANCHOR_X),cy=g_f32(ctx,CP_ANCHOR_Y);
            float sum=(float)(cx+length),scale=(float)(sum/length);
            x=(float)(g_f32(ctx,sp+8)*scale);y=(float)(g_f32(ctx,sp+12)*scale);
            float_store18(ctx,sp+8,x);float_store18(ctx,sp+12,y);
            float_store18(ctx,position,(float)(cx+x));float_store18(ctx,position+4,(float)(cy+g_f32(ctx,sp+12)));
        }
    }
    port_frame_leave(ctx,0x20);
}

/** 8005C618 PSO3_TItem_UpdatePendingFlag (31 instructions).
 * r3=item. Clear its pending flag only for a present, eligible owner in the battle scene. */
void port_TItem_UpdatePendingFlag(CPUState* ctx){
    u32 item=ctx->gpr[3],owner=g_u32(ctx,item+ITEM_OWNER);
    int clear=owner&&!guest_call(ctx,PSO3_TObjPlayer_IsFlag30_2000000,owner)&&guest_call(ctx,PSO3_Scene_IsBattleOrSubOutsideList)==1
        &&!guest_call(ctx,PSO3_TItem_OwnerTestFlag20000,g_u32(ctx,item+ITEM_OWNER));
    guest_call(ctx,clear?PSO3_TItem_ClearFlag40:PSO3_TItem_SetFlag40,item);
}

/** 8006AD38 PSO3_Bits32_SetAndTest3 (27 instructions).
 * r3=loader. Dispatch its state: initialize, finish flags, or virtual load update. */
void port_Bits32_SetAndTest3(CPUState* ctx){
    u32 loader=ctx->gpr[3];s32 state=g_s32(ctx,loader+LOADER_STATE);
    if(state==1)guest_call(ctx,PSO3_Bits32_SetAndTest2,loader);
    else if(state==2)guest_call(ctx,PSO3_Flags_AndNotAndBits32Set,loader);
    else if(state==4)guest_call(ctx,virtual_method(ctx,loader,LOADER_VTABLE,0xC),loader);
}

/** 8005C96C PSO3_TItem_BeginConstMaterial10 (26 instructions).
 * r3=material. Enable material bit 0x10 once and set the Ninja constant material. */
void port_TItem_BeginConstMaterial10(CPUState* ctx){
    u32 material=ctx->gpr[3];
    if(material&&!guest_call(ctx,PSO3_Bits32_Test_8001968C,G_GAME_ITEM_BITS,1)){
        u32 flags=g_u32(ctx,G_NJ_RENDER_MODE)&~0x20u;
        g_w32(ctx,G_NJ_RENDER_MODE,flags);g_w32(ctx,G_NJ_RENDER_MODE,flags|0x10);
        guest_call(ctx,PSO3_Nj_SetConstantMaterial_8038D528,material);guest_call(ctx,PSO3_Bits32_Set,G_GAME_ITEM_BITS,1);
    }
}

/** 801F5014 PSO3_TOwnerStateSync_SyncOwnerState (25 instructions).
 * r3=motion synchronizer. Query owner damage and animation state, then advance its motion. */
void port_TOwnerStateSync_SyncOwnerState(CPUState* ctx){
    u32 sync=ctx->gpr[3],owner=g_u32(ctx,sync+SYNC_OWNER);
    if(owner){u32 dead=guest_call(ctx,PSO3_TCFigureCreatureBase_IsDeadOrOverDamaged_8020BF00,owner);
        u32 state=guest_call(ctx,virtual_method(ctx,owner,VTABLE,0xE8),owner);
        guest_call(ctx,PSO3_TObjMotion_PauseAndAdvance,sync,state,dead);}
}

/** 8015ED7C PSO3_WinParts_UpdateAll (27 instructions).
 * r4=count/pointer array,r5=update argument. Update non-disabled window parts in order. */
void port_WinParts_UpdateAll(CPUState* ctx){
    u32 list=ctx->gpr[4],arg=ctx->gpr[5],count=g_u32(ctx,list),items=g_u32(ctx,list+4);
    while(count--){u32 part=g_u32(ctx,items);
        if(!guest_call(ctx,PSO3_Object_Get2Bit0,part)){
            part=g_u32(ctx,items);guest_call(ctx,virtual_method(ctx,part,8,0x10),part,arg);}
        items+=4;}
}

/** 80149730 PSO3_List_AdjustType8Flags (26 instructions).
 * r3=counted record list. Give type-8 sound records the required two mode flags. */
void port_List_AdjustType8Flags(CPUState* ctx){
    u32 list=ctx->gpr[3];if(!list)return;
    for(u32 i=0,entry=g_u32(ctx,list);i<g_u32(ctx,list+4);i++,entry+=8){
        if(g_u8(ctx,entry)==8){
            g_w32(ctx,entry+4,g_u32(ctx,entry+4)&~0xC0000u);
            g_w32(ctx,entry+4,g_u32(ctx,entry+4)|0x40000u);
            g_w32(ctx,entry+4,g_u32(ctx,entry+4)&~0x30000u);
            g_w32(ctx,entry+4,g_u32(ctx,entry+4)|0x10000u);
        }
    }
}

/** 80125720 PSO3_TSetManager_Update (39 instructions).
 * r3=set manager. Initialize two member-function descriptors once, dispatch its state,
 * then call the empty post-update hook. Member descriptors retain guest ABI dispatch. */
void port_TSetManager_Update(CPUState* ctx){
    u32 manager=ctx->gpr[3];
    if(!g_s8(ctx,SMALL_DATA(SD_SET_UPDATE_INIT))){
        /* first call: copy the six-word descriptor table to its runtime copy */
        u32 words[6];for(u32 i=0;i<6;i++)words[i]=g_u32(ctx,SET_UPDATE_METHODS+4*i);
        for(u32 i=0;i<6;i++)g_w32(ctx,SET_UPDATE_METHODS+0x18+4*i,words[i]);
        g_w8(ctx,SMALL_DATA(SD_SET_UPDATE_INIT),1);
    }
    /* r12 = descriptor for the manager's current state; __ptmf_scall dispatches through it */
    ctx->gpr[12]=SET_UPDATE_METHODS+0x18+g_u32(ctx,manager+SETMGR_STATE)*12;
    guest_call(ctx,SDK___ptmf_scall,manager);guest_call(ctx,PSO3_TSetManager_EmptyStub,manager);
}

/** 8006B80C PSO3_TItemLoad_TickLoaders (31 instructions).
 * r3=loader. Tick shared loading, update the pending object, attach it when ready. */
void port_TItemLoad_TickLoaders(CPUState* ctx){
    guest_call(ctx,PSO3_Bits32_SetAndTest3_Thunk,ctx->gpr[3]);u32 loader=g_u32(ctx,SMALL_DATA(SD_LOADER_CURRENT));
    if(loader&&g_u32(ctx,SMALL_DATA(SD_LOADER_PARENT))){u32 pending=g_u32(ctx,loader+LOADER_PENDING);
        if(pending){guest_call(ctx,virtual_method(ctx,pending,VTABLE,0xC),pending);
            if(guest_call(ctx,PSO3_Object_Check20Zero,pending)==1)guest_call(ctx,PSO3_TObject_SetParent,pending,g_u32(ctx,SMALL_DATA(SD_LOADER_PARENT)));}}
}

/** 802357C4 PSO3_Board_IsSquareFree (25 instructions).
 * r3=board,r4=x,r5=y. Return true only for a valid square with signed occupancy byte 1. */
void port_Board_IsSquareFree(CPUState* ctx){
    u32 board=ctx->gpr[3],x=ctx->gpr[4],y=ctx->gpr[5];
    ctx->gpr[3]=guest_call(ctx,PSO3_Board_IsValidSquare,board,x,y)&&g_s8(ctx,board+y*16+x+4)==1;
}

/** 80157F44 PSO3_Kbd_CheckModifiersAndQueue (40 instructions).
 * Return shortcut selection for Shift+D/E/F, or 0x28 when modifiers/input disallow it. */
void port_Kbd_CheckModifiersAndQueue(CPUState* ctx){
    u32 result=0x28;
    if(g_s32(ctx,G_STORY_MODE_WORD_EZ)!=1&&!guest_call(ctx,PSO3_Kbd_IsCtrlHeldGlobal)&&guest_call(ctx,PSO3_Kbd_IsShiftHeld_Thunk)){
        if(guest_call(ctx,PSO3_Kbd_HasQueuedChar,0x44))result=0x17;
        else if(guest_call(ctx,PSO3_Kbd_HasQueuedChar,0x45))result=0x19;
        else if(guest_call(ctx,PSO3_Kbd_HasQueuedChar,0x46))result=0x12;
    }
    ctx->gpr[3]=result;
}

/** 800B945C PSO3_TObjCardCityDoor_StateClosed (29 instructions).
 * r3=door. On proximity, enter opening state, invoke its transition and clear model bit0. */
void port_TObjCardCityDoor_StateClosed(CPUState* ctx){
    u32 door=ctx->gpr[3],data=g_u32(ctx,door+DOOR_DATA);set_fpr(ctx,g_f32(ctx,data+4));
    if(guest_call(ctx,virtual_method(ctx,door,VTABLE,0x38),door,data)){
        g_w32(ctx,door+DOOR_STATE,1);guest_call(ctx,virtual_method(ctx,door,VTABLE,0x50),door);
        u32 model=g_u32(ctx,door+DOOR_MODEL);g_w32(ctx,model+MODEL_FLAGS,g_u32(ctx,model+MODEL_FLAGS)&~1u);
    }
}

/** 80213BAC PSO3_TCFrameItem_FindAndInvokeByKind (49 instructions).
 * r3=frame,r4=kind. Find its last kind-2 child and invoke action 0x20000/0x10000.
 * Return the child's virtual action result, or zero for a missing child/unsupported kind. */
void port_TCFrameItem_FindAndInvokeByKind(CPUState* ctx){
    u32 frame=ctx->gpr[3],kind=ctx->gpr[4];
    u32 rect=guest_call(ctx,PSO3_TCAeFrm_GetRectPtr_802132E4,frame);s32 index=g_s16(ctx,rect+4);
    u32 owner=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,frame),child=guest_call(ctx,PSO3_TObject_CallVf12_801DD254,owner,(u32)index);
    if(child)child=guest_call(ctx,PSO3_List_FindLastKind2_801E58CC,child);
    ctx->gpr[3]=child&&kind<=1?guest_call(ctx,virtual_method(ctx,child,8,0x48),child,kind?0x10000:0x20000,1,0):0;
}

/** 801517B8 PSO3_WEntry_IsActive (30 instructions).
 * r3=window entry. Test disable flag, owner status, then optional positive countdown. */
void port_WEntry_IsActive(CPUState* ctx){
    u32 entry=ctx->gpr[3],result=0;
    if(!(g_u16(ctx,entry+WENTRY_FLAGS)&1)){
        if(guest_call(ctx,PSO3_Object_CheckFields,g_u32(ctx,entry+WENTRY_OWNER))||!(g_u16(ctx,entry+WENTRY_FLAGS)&2))result=1;
        else result=guest_call(ctx,PSO3_Object_Check6cPositiveB,g_u32(ctx,entry+WENTRY_COUNTDOWN))!=0;
    }
    ctx->gpr[3]=result;
}

/** 8013F108 PSO3_TTriggerNotifier_Update (33 instructions).
 * r3=trigger. Notify all slots immediately, or wait for all split-screen players in range. */
void port_TTriggerNotifier_Update(CPUState* ctx){
    u32 trigger=ctx->gpr[3];
    if(guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)&&!g_s32(ctx,trigger+TRIGGER_NOTIFIED)){
        set_fpr(ctx,g_f32(ctx,CP_TRIGGER_RANGE));
        if(!guest_call(ctx,PSO3_Trigger_AllPlayersInRangeAndPressed,trigger+TRIGGER_PLAYERS,0))return;
    }
    guest_call(ctx,PSO3_TObjFieldBase_NotifyAllPlayerSlots,trigger,0xFFFFFFFFu);
}

/** 80132E20 PSO3_StrBuf_WriteInt (49 instructions).
 * r3=signed value,r4=destination. Write decimal text; return terminator address.
 * Preserve digit scratch bytes, including the original INT_MIN wrapping behavior. */
void port_StrBuf_WriteInt(CPUState* ctx){
    u32 value=ctx->gpr[3],out=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    if(!value){g_w8(ctx,out,'0');out++;}   /* zero prints a single digit */
    else{
        if((s32)value<0){g_w8(ctx,out++,'-');value=0u-value;}   /* sign, then work on the magnitude */
        u32 last=0;
        /* split into decimal digits, least significant first, into the stack scratch (max 16) */
        for(u32 i=0;i<16;i++){
            s32 q=port_div((s32)value,10);g_w8(ctx,sp+STRBUF_DIGITS+i,value-(u32)q*10);value=(u32)q;
            if(q<=0)break;last++;
        }
        if(last>=16)last=15;
        /* emit the digits most significant first */
        for(u32 i=0;i<=last;i++)g_w8(ctx,out++,g_u8(ctx,sp+STRBUF_DIGITS+last-i)+'0');
    }
    g_w8(ctx,out,0);ctx->gpr[3]=out;port_frame_leave(ctx,0x20);
}

/** 80132CA4 PSO3_StrBuf_WriteIntPadded (57 instructions).
 * r3=signed value,r4=byte width. Append exactly width decimal digits to the shared
 * string buffer, prefixing a minus sign. Preserve truncation and guest scratch writes. */
void port_StrBuf_WriteIntPadded(CPUState* ctx){
    u32 value=ctx->gpr[3],width=ctx->gpr[4]&255,sp=port_frame_enter(ctx,0x20);
    /* zero: width '0' characters appended at the shared buffer cursor */
    if(!value){for(u32 i=0;i<width;i++){u32 out=g_u32(ctx,SMALL_DATA(SD_STRBUF_CURSOR));g_w32(ctx,SMALL_DATA(SD_STRBUF_CURSOR),out+1);g_w8(ctx,out,'0');}}
    else{
        if((s32)value<0){u32 out=g_u32(ctx,SMALL_DATA(SD_STRBUF_CURSOR));value=0u-value;
            g_w32(ctx,SMALL_DATA(SD_STRBUF_CURSOR),out+1);g_w8(ctx,out,'-');}
        /* extract exactly width digits, least significant first */
        for(u32 i=0;i<width;i++){s32 q=port_div((s32)value,10);g_w8(ctx,sp+STRBUF_DIGITS+i,value-(u32)q*10);value=(u32)q;}
        /* append them most significant first */
        for(u32 i=0;i<width;i++){u32 out=g_u32(ctx,SMALL_DATA(SD_STRBUF_CURSOR)),digit=g_u8(ctx,sp+STRBUF_DIGITS+width-i-1);
            g_w32(ctx,SMALL_DATA(SD_STRBUF_CURSOR),out+1);g_w8(ctx,out,digit+'0');}
    }
    u32 out=g_u32(ctx,SMALL_DATA(SD_STRBUF_CURSOR));g_w8(ctx,out,0);ctx->gpr[3]=out;port_frame_leave(ctx,0x20);
}

/** 80132BD8 PSO3_StrBuf_WritePaddedInt (25 instructions).
 * r3=elapsed seconds. Append hours modulo24, separator, and two-digit minutes. */
void port_StrBuf_WritePaddedInt(CPUState* ctx){
    u32 seconds=ctx->gpr[3],hours=seconds/SECONDS_PER_HOUR,remainder=seconds-hours*SECONDS_PER_HOUR;
    /* hours modulo 24, then the separator string, then minutes as two digits */
    guest_call(ctx,PSO3_StrBuf_AppendInt,hours%24);guest_call(ctx,PSO3_StrBuf_Append,CP_STR_COLON);
    guest_call(ctx,PSO3_StrBuf_WriteIntPadded,remainder/SECONDS_PER_MINUTE,2);
}

/** 80124498 PSO3_SetData_GetEnemySetAt (35 instructions).
 * r3=scene,r4=signed set identifier. Return false when a matching set has bit1 but not bit3. */
void port_SetData_GetEnemySetAt(CPUState* ctx){
    u32 scene=ctx->gpr[3];s32 id=(s16)ctx->gpr[4];u32 sets=guest_call(ctx,PSO3_SetData_GetEnemySets,scene);
    s32 count=(s32)guest_call(ctx,PSO3_SetData_GetEnemySetCount,scene);u32 result=1;
    if(sets)for(s32 i=0;i<count;i++,sets+=ENEMYSET_SIZE){s32 flags=g_s16(ctx,sets+ENEMYSET_FLAGS);
        if(g_s16(ctx,sets+ENEMYSET_ID)==id&&!(flags&8)&&(flags&2)){result=0;break;}}
    ctx->gpr[3]=result;
}

/** 800EE244 PSO3_TPlyPKEditor_ActionPalette_RefreshAvailability (38 instructions).
 * r3=palette,r4=player. Refresh each of four active-page actions for this player. */
void port_TPlyPKEditor_ActionPalette_RefreshAvailability(CPUState* ctx){
    u32 palette=ctx->gpr[3],player=ctx->gpr[4];
    for(u32 i=0;i<4;i++){u32 action=guest_call(ctx,PSO3_TPlyPKEditor_ActionPalette_GetActivePage,palette)+i*4;
        if(!guest_call(ctx,PSO3_Object_UpdateAt340,player,i))guest_call(ctx,PSO3_TLOC_ListClear_MarkDone,action);
        else if(guest_call(ctx,PSO3_TPlyPKEditor_ActionEntry_IsValidForPlayer,action,player))guest_call(ctx,PSO3_Record_ClearBit2,action);
        else guest_call(ctx,PSO3_TLOC_ListClear_MarkDone,action);}
}

/** 800DCD1C PSO3_SetData_GetEnemySetFlags (45 instructions).
 * r3=player state,r4=scene object. Refresh set availability, keeping a 90-tick grace period. */
void port_SetData_GetEnemySetFlags(CPUState* ctx){
    u32 player=ctx->gpr[3],object=ctx->gpr[4];if(guest_call(ctx,PSO3_Bits32_Test_Thunk11,player))return;
    u32 id=guest_call(ctx,PSO3_Obj_GetIdForScene,object),scene=guest_call(ctx,PSO3_Scene_GetCurrentSceneObj);
    if(guest_call(ctx,PSO3_SetData_GetEnemySetAt,scene,id)){
        if(guest_call(ctx,PSO3_Bits32_Test_Thunk12,player)){guest_call(ctx,PSO3_Flags_AndNot_Thunk11,player);guest_call(ctx,PSO3_Object_Set4E,player,0x5A);}
        else if(!guest_call(ctx,PSO3_Counter_DecToZero,player))guest_call(ctx,PSO3_Flags_AndNot_Thunk,player);
    }else if(!guest_call(ctx,PSO3_Bits32_Test_Thunk12,player))guest_call(ctx,PSO3_Bits32_SetViaThunk2,player);
}

/** 800D2E6C PSO3_TPlyPKEditor_ActionPalette_InitThunk (41 instructions).
 * r3=player. Resolve palette input and update its active action substate, then refresh. */
void port_TPlyPKEditor_ActionPalette_InitThunk(CPUState* ctx){
    u32 player=ctx->gpr[3];if(!guest_call(ctx,PSO3_TObjPlayer_IsState324Eq1,player))return;
    u32 slot=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,player)&0xFFFF,flags=guest_call(ctx,PSO3_GameData_TestFlags10ViaThunk2,slot);
    u32 active=guest_call(ctx,PSO3_Object_ProcessNodeAtC,player+PLAYER_BUTTONS,flags);
    guest_call(ctx,active?PSO3_Flag_Set1_Thunk:PSO3_Flag_Set0_Thunk,player+PLAYER_PALETTE);
    if(guest_call(ctx,PSO3_Bits32_Test_Thunk8,player+PLAYER_STATE_FLAGS))guest_call(ctx,active?PSO3_Object_ProcessSub24B:PSO3_Object_ProcessSub24C,player+PLAYER_PALETTE);
    guest_call(ctx,PSO3_TPlyPKEditor_ActionPalette_Refresh_Thunk,player);
}

/** 80099BA8 PSO3_TLOC_Start_Update (55 instructions).
 * r3=lock-on action. Reset owner cursor/trade slots and notify local players.
 * Online scene15 notifies every present non-remote player, other scenes only the owner. */
void port_TLOC_Start_Update(CPUState* ctx){
    u32 action=ctx->gpr[3],slot=guest_call(ctx,PSO3_TLOC_Start_GetOwnerSlot,action+LOCK_ACTION_TARGET)&0xFFFF;
    u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,slot);if(!player)return;
    u32 cursor=g_u32(ctx,player+PLAYER_CURSOR);if(!cursor)return;
    guest_call(ctx,PSO3_TLOC_Start_ResetTradeSlot,cursor+CURSOR_TRADE_SLOT);guest_call(ctx,PSO3_TLOC_Start_ResetPendingSlot,cursor+CURSOR_ATTACK_AREA);
    guest_call(ctx,PSO3_TLOC_Start_SetCardId,cursor+CURSOR_CARD_ID,0xFFFF);guest_call(ctx,PSO3_TLOC_ListClear_MarkDoneViaThunk2,cursor);
    guest_call(ctx,PSO3_TLockOnCursor_SetupLocalAttackArea,cursor);
    if(guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8)==15){for(u32 i=0;i<12;i++){
        u32 other=g_u32(ctx,SETS_PLAYERS_TABLE+i*4);
        if(other&&!guest_call(ctx,PSO3_TObjPlayer_IsFlag30_2000000,other))guest_call(ctx,PSO3_TObjFieldBase_NotifyAllPlayerSlots,other,0xFFFFFFFFu);}}
    else guest_call(ctx,PSO3_TObjFieldBase_NotifyAllPlayerSlots,player,0xFFFFFFFFu);
}

/** 80099974 PSO3_TLOC_End_Update (50 instructions).
 * r3=lock-on action. Rebuild four action cursors, commit the trade slot, rebuild four ramps. */
void port_TLOC_End_Update(CPUState* ctx){
    u32 action=ctx->gpr[3];if(!guest_call(ctx,PSO3_TLOC_Start_GetOwnerSlotThunk,action+LOCK_ACTION_TARGET))return;
    u32 target=guest_call(ctx,PSO3_TLOC_ListClear_GetTarget,action+LOCK_ACTION_TARGET);if(!g_u32(ctx,target+PLAYER_CURSOR))return;
    for(u32 i=0;i<4;i++){
        target=guest_call(ctx,PSO3_TLOC_ListClear_GetTarget,action+LOCK_ACTION_TARGET);guest_call(ctx,PSO3_Quicksort_FloatKeyed8_Thunk2,g_u32(ctx,target+PLAYER_CURSOR),i);
        target=guest_call(ctx,PSO3_TLOC_ListClear_GetTarget,action+LOCK_ACTION_TARGET);guest_call(ctx,PSO3_TMainCursor_CreateForAction,g_u32(ctx,target+PLAYER_CURSOR),i);
    }
    target=guest_call(ctx,PSO3_TLOC_ListClear_GetTarget,action+LOCK_ACTION_TARGET);guest_call(ctx,PSO3_TLOC_End_CommitTradeSlot,g_u32(ctx,target+PLAYER_CURSOR)+CURSOR_TRADE_SLOT);
    for(u32 i=0;i<4;i++){
        target=guest_call(ctx,PSO3_TLOC_ListClear_GetTarget,action+LOCK_ACTION_TARGET);guest_call(ctx,PSO3_Array_BuildFloatRamp,g_u32(ctx,target+PLAYER_CURSOR)+CURSOR_RAMPS+i*CURSOR_RAMP_SIZE);}
}

/** 800B9C2C PSO3_TObjCityAreaWarp_Update (40 instructions).
 * r3=city warp. Advance and wrap its animation in a city subscene, then refresh interaction. */
void port_TObjCityAreaWarp_Update(CPUState* ctx){
    u32 warp=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    if(guest_call(ctx,PSO3_TObjCityAreaWarp_IsSceneCity,warp)){
        if(guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0)){
            u32 model=g_u32(ctx,SMALL_DATA(SD_CITY_WARP_MODEL));model=g_u32(ctx,model+BINMODEL_MOTIONS);model=g_u32(ctx,model+0x3C);
            u32 frames=g_u32(ctx,model+4)-1;g_w32(ctx,sp+WARP_STACK_HI,0x43300000);
            float time=(float)(g_f32(ctx,warp+WARP_ANIM_TIME)+g_f32(ctx,CP_WARP_ANIM_STEP));float_store18(ctx,warp+WARP_ANIM_TIME,time);
            g_w32(ctx,sp+WARP_STACK_LO,frames);
            double bias=lf_f64(((u64)g_u32(ctx,DOUBLE_INT_BIAS)<<32)|g_u32(ctx,DOUBLE_INT_BIAS_LO));
            float length=(float)(lf_f64(0x4330000000000000ULL|frames)-bias);
            if(time>=length)float_store18(ctx,warp+WARP_ANIM_TIME,(float)(time-length));
        }
        guest_call(ctx,PSO3_TObjMapWarp_CancelOrRefresh,warp);
    }
    port_frame_leave(ctx,0x20);
}

/** 800BDE0C PSO3_TObjParticle_Update (50 instructions).
 * r3=particle. Choose its scene-dependent culling distance, delete distant particles,
 * otherwise copy position and orientation into the attached effect object. */
void port_TObjParticle_Update(CPUState* ctx){
    u32 particle=ctx->gpr[3],sub=guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);
    float distance=g_f32(ctx,CP_PARTICLE_DIST);
    if((sub==14||g_s32(ctx,particle+PART_FLAG_A)==1)&&g_s32(ctx,particle+PART_FLAG_B)!=1)distance=g_f32(ctx,CP_PARTICLE_DIST_FAR);
    if(g_s32(ctx,particle+PART_FLAG_B)==1&&g_s32(ctx,particle+PART_FLAG_A)==1)distance=g_f32(ctx,CP_PARTICLE_DIST_ALL);
    guest_call(ctx,PSO3_Vec3_DistSq,particle+PART_POS,g_u32(ctx,G_GAME_CAMERA_OBJ)+CAMERA_POS);
    if(ctx->fpr[1]>distance)guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,particle);
    else{u32 effect=g_u32(ctx,particle+PART_EFFECT);if(effect){guest_call(ctx,PSO3_TObj_SetPos70,effect,particle+PART_POS);
        guest_call(ctx,PSO3_Object_StoreTriple,g_u32(ctx,particle+PART_EFFECT),particle+PART_ORIENT);}}
}
