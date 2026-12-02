/* Batch21: shared PAL battle ranges, sound control, menus and asset tasks. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
enum { SOUND_CHANNELS21=G_SE_TABLE, MESSAGE_VTABLE21=VTABLE_TWindowMessage,
       MODEL_REQUEST_VTABLE21=VTABLE_TChCrLoadGmNjReq, TEXTURE_TASK_VTABLE21=G_VTABLE_TCARDTEXLOADTASK };
/* Field offsets of the objects this file touches (named only where the code makes the meaning clear). */
enum {
    /* sound channel (G_SE_TABLE, 40 entries of 0x28 bytes) */
    SECH_FLAGS=0, SECH_OBJECT=8, SECH_STATE16=0x18,
    /* sound voice slot */
    SNDSLOT_INACTIVE=0xC, SNDSLOT_TYPE=0x10, SNDSLOT_SUBTYPE=0x14, SNDSLOT_VOICE=0x20,
    SNDSLOT_PAN_SENT=0x24, SNDSLOT_PAN_PENDING=0x28, SNDSLOT_MOD_SENT=0x34, SNDSLOT_MOD_PENDING=0x38,
    SNDSLOT_FADE_STEP=0x48, SNDSLOT_FADE_FRAMES=0x4C, SNDSLOT_SENT_VOLUME=0x8E, SNDSLOT_VOLUME=0x9C,
    /* wave emitter */
    WAVE_INTERVAL=0x10, WAVE_PHASE=0x14, WAVE_THRESHOLD=0x18,
    /* TItem */
    ITEM_EQUIP_STATE=0xEB, ITEM_OWNER=0xF0,
    /* NPC */
    NPC_FLAGS=0x30, NPC_VELOCITY=0x260, NPC_STATUS_FLAGS=0x330,
    /* TObjPlayer, TItemMag, TItemDualTrail, TObject (names as in the other port files) */
    PLAYER_STATE_FLAGS=0x4AC, PLAYER_PALETTE=0x500, PLAYER_ENTRY730=0x730, MAG_STATS=0x1A0,
    DUALTRAIL_PAIRS=0x1AC, DUALTRAIL_STAT_BYTE=0x1D9, WEAPON_SPECIAL_BYTE=0x1DA, DUALTRAIL_DEFINITION=0x1E4,
    TOBJ_NEXT=0xC, TOBJ_CHILD=0x14,
    /* battle result screen */
    BTLRES_INTRO_LAYOUT=0x68, BTLRES_RANK_ICONS=0x74,
    /* rule menu player record (0x804F2FE8 + slot*0x8C) */
    DECKSLOT_CHOICE=0x5C, DECKSLOT_READY=0x66,
    /* TWindowMessage */
    MSGWIN_VTABLE=0x18, MSGWIN_F74=0x74, MSGWIN_F78=0x78, MSGWIN_ENTRIES=0x80, MSGWIN_TIMER=0x7C,
    MSGWIN_F84=0x84, MSGWIN_F88=0x88, MSGWIN_F8C=0x8C, MSGWIN_COUNT=0x90,
    /* TWindow menu and its text entries */
    WMENU_FLAGS=0x30, WMENU_TARGET_W=0x3C, WMENU_TARGET_H=0x40, WMENU_ENTRY_COUNT=0x7A, WMENU_CONTENT_H=0x80,
    WENTRY_ALIGN_X=12, WENTRY_WIDTH=0x14, WENTRY_HEIGHT=0x18,
    /* TChCrLoadGmNjReq model load request */
    LDREQ_VTABLE=0x18, LDREQ_DESC_04=0x1C, LDREQ_DESC_0C=0x20, LDREQ_DESC_08=0x24, LDREQ_DESC_10=0x28,
    LDREQ_F2C=0x2C, LDREQ_FILENAME=0x30, LDREQ_FILENAME_PTR=0x60, LDREQ_F64=0x64, LDREQ_MODEL=0x68,
    LDREQ_F6C=0x6C, LDREQ_TIMEOUT=0x70,
    /* TCardTexLoadTask and TGvrTextureLoader */
    TEXTASK_VTABLE=0x18, TEXTASK_STATE=0x20, TEXTASK_TEXTURES=0x3C, GVRLOAD_TEXTURE_LIST=0x24
};
/* Constant-pool floats (value in the comment) and the channel-flag keep mask. */
#define SE_F32_0          (GUEST_R2-0x62C0)  /* f32 0.0 */
#define SE_F32_127        (GUEST_R2-0x62B4)  /* f32 127.0: full byte volume scale */
#define SE_F32_1_0        (GUEST_R2-0x6540)  /* f32 1.0: environment setting argument */
#define SE_CHANNEL_KEEP_MASK (GUEST_R2-0x6560) /* u32 1: channel flags kept by a slot reset */
#define WAVE_F32_600      (GUEST_R2-0x4830)  /* f32 600.0 */
#define WIN_F32_0         (GUEST_R2-0x5C90)  /* f32 0.0 */
#define WIN_F32_2_0       (GUEST_R2-0x5C74)  /* f32 2.0: gap between entries */
#define WIN_F32_4_0       (GUEST_R2-0x5C98)  /* f32 4.0 */
#define WIN_F32_6_0       (GUEST_R2-0x5C88)  /* f32 6.0: extra margin with flag 0x40 */
#define WIN_F32_8_0       (GUEST_R2-0x5C84)  /* f32 8.0 */
#define WIN_F32_18_0      (GUEST_R2-0x5C78)  /* f32 18.0: tall-entry height limit */
#define WIN_F32_20_0      (GUEST_R2-0x5C8C)  /* f32 20.0 */
#define WIN_F32_0_5       (GUEST_R2-0x5C80)  /* f32 0.5 */
static void set_fpr(CPUState* ctx,double value){ctx->fpr[1]=value;ctx->ps1[1]=value;}
static void float_store21(CPUState* ctx,u32 address,float value){g_w32(ctx,address,lf_f32bits(value));}
static double read_f64(CPUState* ctx,u32 address){return lf_f64(((u64)g_u32(ctx,address)<<32)|g_u32(ctx,address+4));}
static double fused21(CPUState* ctx,double a,double c,double b,int sub,int neg,double previous){
    double result;if(ppc_fma(ctx,a,c,b,true,sub!=0,neg!=0,&result))return result;return previous;
}

/** 80230CAC PSO3_Board_IsEntryInRange (53 instructions).
 * r3=optional range mask,r4=origin signed bytes,r5=card record. Reject sentinel cards;
 * null/type2 masks accept everything else. Otherwise test its signed offset in the
 * 9x9 range data (the original index is 40+dx+9*dy). */
void port_Board_IsEntryInRange(CPUState* ctx){
    u32 mask=ctx->gpr[3],origin=ctx->gpr[4],entry=ctx->gpr[5];u32 result=0;
    if(g_s16(ctx,entry)!=-1){
        if(!mask||g_u8(ctx,mask)==2)result=1;
        else{s32 dx=g_s8(ctx,entry+8)-g_s8(ctx,origin),dy=g_s8(ctx,entry+9)-g_s8(ctx,origin+1);
            if(dx>=-4&&dx<=4&&dy>=-4&&dy<=4)result=g_s8(ctx,mask+40+(u32)(dx+9*dy))!=0;}
    }
    ctx->gpr[3]=result;
}

/** 80230BA4 PSO3_Board_CheckEntryRange (66 instructions).
 * r3=mask,r4=origin,r5=card,r6=radius. Radius0 uses its position directly; otherwise
 * test a square of candidate positions excluding the four corners. Preserve guest
 * scratch initialization, byte truncation and scan order. Return first successful test. */
void port_Board_CheckEntryRange(CPUState* ctx){
    u32 mask=ctx->gpr[3],origin=ctx->gpr[4],entry=ctx->gpr[5],radius=ctx->gpr[6];
    if(!radius){guest_call(ctx,PSO3_Board_IsEntryInRange,mask,origin,entry);return;}
    u32 sp=port_frame_enter(ctx,0x40);guest_call(ctx,PSO3_Object_ClearByteF_8022F2D0,sp+8);guest_call(ctx,PSO3_Record14_Copy,sp+8,entry);
    u32 result=0,y=(u32)g_s8(ctx,entry+9)-radius;
    while(!result&&(s32)y<=(s32)((u32)g_s8(ctx,entry+9)+radius)){
        u32 x=(u32)g_s8(ctx,entry+8)-radius;
        while((s32)x<=(s32)((u32)g_s8(ctx,entry+8)+radius)){
            u32 cy=(u32)g_s8(ctx,entry+9),cx=(u32)g_s8(ctx,entry+8);
            int corner=(y==cy-radius||y==cy+radius)&&(x==cx-radius||x==cx+radius);
            if(!corner){g_w8(ctx,sp+16,x);g_w8(ctx,sp+17,y);result=guest_call(ctx,PSO3_Board_IsEntryInRange,mask,origin,sp+8);if(result)break;}
            x++;
        }
        y++;
    }
    ctx->gpr[3]=result;port_frame_leave(ctx,0x40);
}

/** 801E1CE4 PSO3_TWaveEmitter_UpdateWave (38 instructions).
 * r3=emitter. Decrement its interval, randomize on the old zero value, clamp a long
 * interval when its wave exceeds the threshold, then advance by the scene's frame step. */
void port_TWaveEmitter_UpdateWave(CPUState* ctx){
    u32 emitter=ctx->gpr[3],old=g_u32(ctx,emitter+WAVE_INTERVAL);g_w32(ctx,emitter+WAVE_INTERVAL,old-1);
    if(!old)guest_call(ctx,PSO3_TWaveEmitter_RandomizeParams,emitter);
    if(g_s32(ctx,emitter+WAVE_INTERVAL)>30){float threshold=(float)(g_f32(ctx,WAVE_F32_600)+g_f32(ctx,emitter+WAVE_THRESHOLD));
        if(g_f32(ctx,emitter+WAVE_PHASE)>threshold)g_w32(ctx,emitter+WAVE_INTERVAL,30);}
    float step=g_f32(ctx,G_WAVE_EMITTER_PHASE_STEP_F32);if(g_s32(ctx,G_PMOT_DOUBLE_FLAG))step=(float)(g_f32(ctx,GUEST_R2-0x4854)*step);
    float_store21(ctx,emitter+WAVE_PHASE,(float)(g_f32(ctx,emitter+WAVE_PHASE)+step));
}

/* Both sound request APIs decode the same packed id. Negative attenuation is clamped
 * to [-127,0]; the optional additional attenuation is applied only when flag2 is set. */
static u32 sound_flags21(u32 id,u32 position,u32 flags){
    u32 result=position?0:0xE;if(flags&1)result|=0xC;if(!(id&0x8000))result|=8;if(!(id&0x40000000))result|=0x10;return result;
}
static u32 sound_attenuation21(u32 id,u32 extra,u32 flags){
    u32 level=0u-((id>>8)&127);if((flags&2)&&(s32)extra<0)level+=extra;
    if((s32)level<-127)return (u32)-127;return (s32)level<0?level:0;
}

/** 80131B04 PSO3_SE_PlayWithFlags (64 instructions).
 * r3=packed sound id,r4=voice group,r5=position,r6=attenuation,r7=flags.
 * Request/reuse a voice when audio is ready, apply the optional environment setting,
 * and return its handle; otherwise return -1. */
void port_SE_PlayWithFlags(CPUState* ctx){
    u32 id=ctx->gpr[3],group=ctx->gpr[4],position=ctx->gpr[5],extra=ctx->gpr[6],flags=ctx->gpr[7];
    u32 mode=sound_flags21(id,position,flags),attenuation=sound_attenuation21(id,extra,flags),sound=id&0xBFFF00FF;
    if(guest_call(ctx,PSO3_Audio_StopBgm,id)!=1){ctx->gpr[3]=0xFFFFFFFFu;return;}
    u32 voice=guest_call(ctx,PSO3_SE_FindOrStartVoice,sound,group,position,attenuation,mode);
    if(guest_call(ctx,PSO3_Net_CheckCmd,sound)){set_fpr(ctx,g_f32(ctx,SE_F32_1_0));guest_call(ctx,PSO3_EnvSound_ProcessEntry,voice);}
    ctx->gpr[3]=voice;
}

/** 80130364 PSO3_SE_ChannelKick (31 instructions).
 * r3=channel index. Query its distance status unless nonpositional; mark bit0x100
 * and return false for status-256, otherwise clear that bit and return true. */
void port_SE_ChannelKick(CPUState* ctx){
    u32 channel=SOUND_CHANNELS21+ctx->gpr[3]*0x28,status=0;
    if(!(g_u32(ctx,channel+SECH_FLAGS)&0x2000))status=guest_call(ctx,PSO3_DistXZSqToSqrt,g_u32(ctx,channel+SECH_OBJECT));
    if(status==0xFFFFFF00){g_w32(ctx,channel+SECH_FLAGS,g_u32(ctx,channel+SECH_FLAGS)|0x100);ctx->gpr[3]=0;}
    else{g_w32(ctx,channel+SECH_FLAGS,g_u32(ctx,channel+SECH_FLAGS)&~0x100u);ctx->gpr[3]=1;}
}

/** 8014CB60 PSO3_Sound_ApplySlotVolume (50 instructions).
 * r3=voice slot. Derive byte volume from its explicit value or owner fallback,
 * preserving conversion scratch, then send controller0x5B only when changed and
 * not one of the two protected type6 subtypes. */
void port_Sound_ApplySlotVolume(CPUState* ctx){
    u32 slot=ctx->gpr[3],sp=port_frame_enter(ctx,0x10),volume=0;double value=g_f32(ctx,slot+SNDSLOT_VOLUME);int convert=1;
    if(value<g_f32(ctx,SE_F32_0)){
        if(g_s32(ctx,slot+SNDSLOT_TYPE)==5||(g_u32(ctx,slot+8)&0x10))convert=0;
        else value=(float)(g_f32(ctx,SE_F32_127)*g_f32(ctx,g_u32(ctx,slot)+0x27C));
    }else value=(float)(g_f32(ctx,SE_F32_127)*value);
    if(convert){u64 bits=lf_f64bits(value),converted;if(ppc_fctiw(ctx,value,true,&converted))bits=converted;
        ctx->fpr[0]=lf_f64(bits);g_w32(ctx,sp+8,(u32)(bits>>32));g_w32(ctx,sp+12,(u32)bits);volume=(u32)bits;}
    s32 subtype=g_s32(ctx,slot+SNDSLOT_SUBTYPE);int protected=g_s32(ctx,slot+SNDSLOT_TYPE)==6&&(subtype==0x19||subtype==0xC);
    if(!protected&&g_u8(ctx,slot+SNDSLOT_SENT_VOLUME)!=(volume&255))guest_call(ctx,SDK_sndFXCtrl,g_u32(ctx,slot+SNDSLOT_VOICE),0x5B,volume);
    port_frame_leave(ctx,0x10);
}

/** 8014CC28 PSO3_Sound_FXCtrl (52 instructions).
 * r3=voice slot. For an active slot, update changed pan/modulation controllers in
 * order; type5 always sends controller0x83 zero instead of the pending third value. */
void port_Sound_FXCtrl(CPUState* ctx){
    u32 slot=ctx->gpr[3];if(g_s32(ctx,slot+SNDSLOT_INACTIVE))return;
    static const u32 previous[]={SNDSLOT_PAN_SENT,0x2C},pending[]={SNDSLOT_PAN_PENDING,0x30},control[]={7,10};
    for(u32 i=0;i<2;i++)if(g_u32(ctx,slot+previous[i])!=g_u32(ctx,slot+pending[i])){
        g_w32(ctx,slot+previous[i],g_u32(ctx,slot+pending[i]));
        guest_call(ctx,SDK_sndFXCtrl,g_u32(ctx,slot+SNDSLOT_VOICE),control[i],g_u32(ctx,slot+pending[i])&255);}
    if(g_s32(ctx,slot+SNDSLOT_TYPE)==5)guest_call(ctx,SDK_sndFXCtrl,g_u32(ctx,slot+SNDSLOT_VOICE),0x83,0);
    else if(g_u32(ctx,slot+SNDSLOT_MOD_SENT)!=g_u32(ctx,slot+SNDSLOT_MOD_PENDING)){
        g_w32(ctx,slot+SNDSLOT_MOD_SENT,g_u32(ctx,slot+SNDSLOT_MOD_PENDING));guest_call(ctx,SDK_sndFXCtrl,g_u32(ctx,slot+SNDSLOT_VOICE),0x83,g_u32(ctx,slot+SNDSLOT_MOD_PENDING)&255);}
}

/** 8014D128 PSO3_Sound_FXKeyOff (32 instructions).
 * r3=voice slot,r4=fade duration. Schedule a nonzero fade, otherwise key off a live
 * voice immediately and clear its state. Ignore inactive/already-fading slots; return0. */
void port_Sound_FXKeyOff(CPUState* ctx){
    u32 slot=ctx->gpr[3],duration=ctx->gpr[4];if(!g_s32(ctx,slot+SNDSLOT_INACTIVE)&&!g_s32(ctx,slot+SNDSLOT_FADE_FRAMES)){
        if(duration){g_w32(ctx,slot+SNDSLOT_FADE_FRAMES,duration);g_w32(ctx,slot+SNDSLOT_FADE_STEP,0u-duration);}
        else{if(g_s32(ctx,slot+4)==1)guest_call(ctx,SDK_sndFXKeyOff,g_u32(ctx,slot+SNDSLOT_VOICE));g_w32(ctx,slot+4,0);}}
    ctx->gpr[3]=0;
}

/** 80130140 PSO3_SE_ResetSlot (29 instructions).
 * r3=signed channel index. For initialized audio and indices0..39, stop its voice,
 * mask the channel flags with the original constant and clear attached object/state. */
void port_SE_ResetSlot(CPUState* ctx){
    u32 index=ctx->gpr[3];if(!g_s32(ctx,G_SND_SYSTEM_ON)||(s32)index<0||index>=40)return;
    guest_call(ctx,PSO3_Sound_FXKeyOff_Thunk5,index);u32 channel=SOUND_CHANNELS21+index*0x28,mask=g_u32(ctx,SE_CHANNEL_KEEP_MASK);
    g_w32(ctx,channel+SECH_FLAGS,g_u32(ctx,channel+SECH_FLAGS)&mask);g_w16(ctx,channel+SECH_STATE16,0);g_w32(ctx,channel+SECH_OBJECT,0);
}

/** 80131C04 PSO3_SE_StartById (62 instructions).
 * r3=packed sound id,r4=position,r5=attenuation,r6=flags. Request a new voice when
 * audio is ready, apply its optional environment setting, and return handle or -1. */
void port_SE_StartById(CPUState* ctx){
    u32 id=ctx->gpr[3],position=ctx->gpr[4],extra=ctx->gpr[5],flags=ctx->gpr[6];
    u32 mode=sound_flags21(id,position,flags),attenuation=sound_attenuation21(id,extra,flags),sound=id&0xBFFF00FF;
    if(guest_call(ctx,PSO3_Audio_StopBgm,id)!=1){ctx->gpr[3]=0xFFFFFFFFu;return;}
    u32 voice=guest_call(ctx,PSO3_SE_VoiceRequest,sound,position,attenuation,mode);
    if(guest_call(ctx,PSO3_Net_CheckCmd,sound)){set_fpr(ctx,g_f32(ctx,SE_F32_1_0));guest_call(ctx,PSO3_EnvSound_ProcessEntry,voice);}
    ctx->gpr[3]=voice;
}

/** 80016174 PSO3_TNpcGroupA_TickStatus12 (45 instructions).
 * r3=NPC. Tick status slot1; preserve its active flag and spawn a paralyze effect
 * every45 ticks while positive. On expiry clear motion/status velocity. Return active. */
void port_TNpcGroupA_TickStatus12(CPUState* ctx){
    u32 npc=ctx->gpr[3];if(!guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,npc,0x10)){ctx->gpr[3]=0;return;}
    s32 ticks=(s32)guest_call(ctx,PSO3_TNpcGroupA_StatusSlot_AddTimer,npc,1,0xFFFFFFFFu);
    guest_call(ctx,PSO3_TObjMotion_ClearFlags30,npc,0x3C);
    if(ticks>0){guest_call(ctx,PSO3_TObjFieldBase_OrFlags30,npc,0x10);if(ticks%45==0)guest_call(ctx,PSO3_TNpcGroupA_SpawnFxParalyze,npc,1);ctx->gpr[3]=1;}
    else{g_w32(ctx,npc+NPC_STATUS_FLAGS,g_u32(ctx,npc+NPC_FLAGS)&0x3F);guest_call(ctx,PSO3_Vec3_Zero,npc+NPC_VELOCITY);ctx->gpr[3]=0;}
}

/** 800D2C4C PSO3_Bits32_Test_Thunk13 (26 instructions).
 * r3=player. Process its action palette according to the input flag and substate,
 * preserving calls to the original no-op hook and their argument passthrough. */
void port_Bits32_Test_Thunk13(CPUState* ctx){
    u32 player=ctx->gpr[3];
    if(guest_call(ctx,PSO3_Bits32_Test_Thunk8,player+PLAYER_STATE_FLAGS)&&!guest_call(ctx,PSO3_Object_ProcessSub24D,player+PLAYER_PALETTE))guest_call(ctx,PSO3_Object_GetAt24C,player+PLAYER_PALETTE);
    else guest_call(ctx,PSO3_Stub_Nop_DT,player+PLAYER_PALETTE);
}

/** 800D1E3C PSO3_TObj_TestFlag334Bit1_Thunk (41 instructions).
 * r3=player,r4=position. If its region flag is set, compare squared XZ distance to
 * the stored threshold; return false only when the threshold is strictly greater.
 * Preserve single subtraction, multiplication, fused addition and unordered behavior. */
void port_TObj_TestFlag334Bit1_Thunk(CPUState* ctx){
    u32 player=ctx->gpr[3],position=ctx->gpr[4];if(!guest_call(ctx,PSO3_TObj_TestFlag334Bit1,player)){ctx->gpr[3]=0;return;}
    u32 center=guest_call(ctx,PSO3_Object_GetAtCD,player+PLAYER_ENTRY730);
    float dx=(float)(g_f32(ctx,center)-g_f32(ctx,position)),dz=(float)(g_f32(ctx,center+4)-g_f32(ctx,position+8));
    guest_call(ctx,PSO3_Object_GetFloat8B,player+PLAYER_ENTRY730);double threshold=ctx->fpr[1],squared=(float)(dz*dz);
    squared=fused21(ctx,dx,dx,squared,0,0,squared);ctx->gpr[3]=!(threshold>squared);
}

/** 8006E8A4 PSO3_TItemMag_ValidateStats (33 instructions).
 * r3=mag. Check total level<=200 and nonnegative signed component levels in their
 * original order. Invoke local-slot validation when any check fails. */
void port_TItemMag_ValidateStats(CPUState* ctx){
    u32 mag=ctx->gpr[3],stats=mag+MAG_STATS;
    if((s16)guest_call(ctx,PSO3_TItemMag_Stats_GetLevel,stats)>200||(s16)guest_call(ctx,PSO3_MagStats_GetDefLevel,stats)<0
        ||(s16)guest_call(ctx,PSO3_MagStats_GetPowLevel,stats)<0||(s16)guest_call(ctx,PSO3_MagStats_GetDexLevel,stats)<0
        ||(s16)guest_call(ctx,PSO3_MagStats_GetMindLevel,stats)<0)guest_call(ctx,PSO3_Object_CheckLocalSlot,mag);
}

/* TItemDualTrail fields (named in readability round 3). */
enum {
    DUALDEF_SUPPRESS_SPECIAL = 0x18,   /* u8 nonzero = special byte not written to item data */
};

/** 8007B1B8 PSO3_TItemDualTrail_WriteItemData (43 instructions).
 * r3=item,r4=output record. Copy three attribute pairs, item byte3, and the eligible
 * special byte, retaining the wrapped-bit override even when the definition suppresses it. */
void port_TItemDualTrail_WriteItemData(CPUState* ctx){
    u32 item=ctx->gpr[3],out=ctx->gpr[4];for(u32 i=0;i<3;i++)guest_call(ctx,PSO3_Struct_Copy2Bytes,out+6+i*2,item+DUALTRAIL_PAIRS+i*2);
    g_w8(ctx,out+3,g_u8(ctx,item+DUALTRAIL_STAT_BYTE));u32 special=g_u8(ctx,item+WEAPON_SPECIAL_BYTE),definition=g_u32(ctx,item+DUALTRAIL_DEFINITION);
    g_w8(ctx,out+4,g_u8(ctx,definition+DUALDEF_SUPPRESS_SPECIAL)?0:special);
    if(special&0x80)g_w8(ctx,out+4,g_u8(ctx,out+4)|g_u8(ctx,GUEST_R2-0x7294));
}

/* TItemDualTrail fields (named in readability round 3). */
enum {
    FIELDOBJ_ID = 0x1C,   /* u16 field object id copied from set record +4 */
    OBJ_POSITION = 0x38,   /* vec3 object position copied from set record +0xC */
};

/** 800C5AA4 PSO3_TItemDualTrail_InitFromSetRecord (37 instructions).
 * r3=field object,r4=set record. Copy its id, position/history, angles, scale, signed
 * set field and three trailing words, preserving chained copy returns. */
void port_TItemDualTrail_InitFromSetRecord(CPUState* ctx){
    u32 object=ctx->gpr[3],record=ctx->gpr[4];g_w16(ctx,object+FIELDOBJ_ID,g_u16(ctx,record+4));
    u32 vector=guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+OBJ_POSITION,record+12);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+0x50,vector);
    guest_call(ctx,PSO3_Copy12Bytes,object+0x5C,record+0x18);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+0x68,record+0x24);
    g_w16(ctx,object+0x28,(u32)g_s16(ctx,record+8));for(u32 i=0;i<3;i++)g_w32(ctx,object+0x84+i*4,g_u32(ctx,record+0x30+i*4));
}

/** 8005CEBC PSO3_TItem_SetEquipState (27 instructions).
 * r3=item,r4=state byte. Clear owner for states0/3; state0 places the item on the
 * floor, all other states remove it. Store the new byte after the floor operation. */
void port_TItem_SetEquipState(CPUState* ctx){
    u32 item=ctx->gpr[3],state=ctx->gpr[4];if((s8)state==3)g_w32(ctx,item+ITEM_OWNER,0);
    if((s8)state==0){g_w32(ctx,item+ITEM_OWNER,0);guest_call(ctx,PSO3_TItem_PlaceOnFloor,item,0);}
    else guest_call(ctx,PSO3_TItem_RemoveFromFloor,item);g_w8(ctx,item+ITEM_EQUIP_STATE,state);
}

/** 8005CDDC PSO3_TItem_RemoveFromFloor (27 instructions).
 * r3=item. For an assigned floor id, unregister it, return its id to the queue,
 * set sentinel0xFFFF and disable its collision volume. */
void port_TItem_RemoveFromFloor(CPUState* ctx){
    u32 item=ctx->gpr[3];if((guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,item)&0xFFFF)==0xFFFF)return;
    guest_call(ctx,PSO3_TObjFieldBase_Unregister,item);u32 id=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,item);guest_call(ctx,PSO3_Queue_PushShort,id);
    guest_call(ctx,PSO3_TItem_SetFloorId,item,0xFFFF);guest_call(ctx,PSO3_TObjFieldBase_SetVolumeFlags,item,0,1);
}

/** 8006B40C PSO3_Item_ExistsById (25 instructions).
 * r3=item id. Walk the loaded-item child list in order; return true on exact word-id match. */
void port_Item_ExistsById(CPUState* ctx){
    u32 id=ctx->gpr[3],manager=g_u32(ctx,G_ITEM_LIST_A);
    if(manager)for(u32 node=g_u32(ctx,manager+TOBJ_CHILD);node;node=g_u32(ctx,node+TOBJ_NEXT))
        if(guest_call(ctx,PSO3_Object_Get1cE,node)==id){ctx->gpr[3]=1;return;}
    ctx->gpr[3]=0;
}

/** 802A8C8C PSO3_TCCAdBattleResult_Person_StateIntro (33 instructions).
 * r3=result screen. Build on entry; absent intro layout proceeds immediately,
 * otherwise handle input, update scrolling and wait for all rank icons to finish. */
void port_TCCAdBattleResult_Person_StateIntro(CPUState* ctx){
    u32 screen=ctx->gpr[3];if(guest_call(ctx,PSO3_TCCMenuSeqBase_IsStateJustChanged,screen))guest_call(ctx,PSO3_TCCAdBattleResult_Person_BuildLayoutIntro,screen);
    if(!g_u32(ctx,screen+BTLRES_INTRO_LAYOUT)){guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,screen,1);return;}
    guest_call(ctx,PSO3_TCCAdBattleResult_Person_HandleInput,screen);guest_call(ctx,PSO3_TCCAdBattleResult_Person_UpdateScroll,screen);
    if(guest_call(ctx,PSO3_TCCAdBattleResult_Person_AreRankIconsDone,screen))guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,screen,1);
}

/* TCCAdBattleResult fields (named in readability round 3). */
enum {
    LAYER_ELEMS = 0x1C,   /* element list inside a layout layer */
};

/** 802A7BDC PSO3_TCCAdBattleResult_Person_AreRankIconsDone (27 instructions).
 * r3=result screen. Return true when each of its four present rank icons is finished. */
void port_TCCAdBattleResult_Person_AreRankIconsDone(CPUState* ctx){
    u32 screen=ctx->gpr[3];for(u32 i=0;i<4;i++){u32 icon=g_u32(ctx,screen+BTLRES_RANK_ICONS+i*4);
        if(icon&&!guest_call(ctx,PSO3_CardObjFlags_Test80,icon+LAYER_ELEMS)){ctx->gpr[3]=0;return;}}
    ctx->gpr[3]=1;
}

/** 8017040C PSO3_TWindowMessage_Ctor (45 instructions).
 * r3=message,r4=window argument,r5=entry count,r6=style. Construct its base and
 * identity, initialize timing/layout fields and allocate zeroed eight-byte entries. */
void port_TWindowMessage_Ctor(CPUState* ctx){
    u32 message=ctx->gpr[3],arg=ctx->gpr[4],count=ctx->gpr[5],style=ctx->gpr[6];
    guest_call(ctx,PSO3_TWindowAdditionEx_Ctor,message,G_WINDOWMESSAGE_POS,(u32)(s32)(s16)style,arg);g_w32(ctx,message+MSGWIN_VTABLE,MESSAGE_VTABLE21);
    g_w32(ctx,message,g_u32(ctx,G_TWINDOWMESSAGE_CLASS_NAME_PTR));g_w32(ctx,message+MSGWIN_F74,0);g_w32(ctx,message+MSGWIN_F78,0);
    g_w32(ctx,message+MSGWIN_F8C,0);g_w32(ctx,message+MSGWIN_COUNT,count);g_w32(ctx,message+MSGWIN_TIMER,180);
    u32 initial=g_u32(ctx,GUEST_R2-0x5BDC);g_w32(ctx,message+MSGWIN_F88,initial);g_w32(ctx,message+MSGWIN_F84,initial);
    g_w32(ctx,message+MSGWIN_ENTRIES,guest_call(ctx,PSO3_OperatorNew_800A5494,count*8));u32 entries=g_u32(ctx,message+MSGWIN_ENTRIES);
    for(u32 i=0;i<count;i++){g_w32(ctx,entries+i*8,0);g_w32(ctx,entries+i*8+4,0);}ctx->gpr[3]=message;
}

/** 801703A0 PSO3_TWindowMessage_Dtor (27 instructions).
 * r3=message,r4=delete flag. Free entries, destroy its base and optionally free for
 * a positive signed short flag. Return the original message address. */
void port_TWindowMessage_Dtor(CPUState* ctx){
    u32 message=ctx->gpr[3],flag=ctx->gpr[4];if(message){g_w32(ctx,message+MSGWIN_VTABLE,MESSAGE_VTABLE21);
        u32 entries=g_u32(ctx,message+MSGWIN_ENTRIES);if(entries)guest_call(ctx,PSO3_OperatorDelete_800A546C,entries);
        guest_call(ctx,PSO3_TChatBalloonBase_Dtor,message,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,message);}
    ctx->gpr[3]=message;
}

/** 802C5B4C PSO3_RuleMenu_GetPlayerChoice (28 instructions).
 * r3=signed player slot. Return its recorded choice only for valid slots0..3,
 * deck-check mode and ready byte1; otherwise -1. */
void port_RuleMenu_GetPlayerChoice(CPUState* ctx){
    u32 slot=ctx->gpr[3],result=0xFFFFFFFFu;if((s32)slot>=0&&slot<4&&guest_call(ctx,PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled,slot)){
        u32 player=G_RESULT_TABLE+slot*0x8C;if(g_u8(ctx,player+DECKSLOT_READY)==1)result=g_u32(ctx,player+DECKSLOT_CHOICE);}
    ctx->gpr[3]=result;
}

/** 8016BF90 PSO3_TWindow_SetScrollTop (64 instructions).
 * r3=menu,f1=target width. Sum measurable entry heights, add the optional margin,
 * set the target width/height and content height, then synchronize its rectangle. */
void port_TWindow_SetScrollTop(CPUState* ctx){
    u32 menu=ctx->gpr[3];double width=ctx->fpr[1];float height=g_f32(ctx,WIN_F32_0),gap=g_f32(ctx,WIN_F32_2_0);
    double cutoff=read_f64(ctx,G_F64_MENU_MIN_HEIGHT);
    for(u32 i=0;i<(u32)g_s16(ctx,menu+WMENU_ENTRY_COUNT);i++){
        u32 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,menu,i);
        if(guest_call(ctx,PSO3_WEntry_GetText,entry)){double h=g_f32(ctx,entry+WENTRY_HEIGHT);
            if(!(h<=cutoff)){float increment=(float)(gap+h);height=(float)(height+increment);}}
    }
    height=(float)(height-g_f32(ctx,WIN_F32_2_0));
    if(g_u32(ctx,menu+WMENU_FLAGS)&0x40)height=(float)(height+g_f32(ctx,WIN_F32_6_0));
    float_store21(ctx,menu+WMENU_TARGET_W,(float)width);float_store21(ctx,menu+WMENU_TARGET_H,(float)(g_f32(ctx,WIN_F32_20_0)+height));
    float_store21(ctx,menu+WMENU_CONTENT_H,height);guest_call(ctx,PSO3_TWindow_SyncRectFromTarget_8014E8F0,menu);
}

/** 8016BD60 PSO3_TWindow_LayoutEntriesScroll (51 instructions).
 * r3=menu. Measure present entry text using its available width; zero alignment
 * for tall entries, otherwise center them using the original fused-single expressions. */
void port_TWindow_LayoutEntriesScroll(CPUState* ctx){
    u32 menu=ctx->gpr[3];double width=(float)(g_f32(ctx,menu+WMENU_TARGET_W)-g_f32(ctx,WIN_F32_8_0));
    double center=fused21(ctx,g_f32(ctx,WIN_F32_0_5),g_f32(ctx,menu+WMENU_TARGET_W),g_f32(ctx,WIN_F32_4_0),1,0,ctx->fpr[30]);
    for(u32 i=0;i<(u32)g_s16(ctx,menu+WMENU_ENTRY_COUNT);i++){
        u32 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,menu,i);if(!guest_call(ctx,PSO3_WEntry_GetText,entry))continue;
        set_fpr(ctx,width);guest_call(ctx,PSO3_TWindowText_MeasureWrap,entry);
        if(g_f32(ctx,entry+WENTRY_HEIGHT)>g_f32(ctx,WIN_F32_18_0))g_w32(ctx,entry+WENTRY_ALIGN_X,g_u32(ctx,WIN_F32_0));
        else{double result=fused21(ctx,g_f32(ctx,WIN_F32_0_5),g_f32(ctx,entry+WENTRY_WIDTH),center,1,1,g_f32(ctx,entry+WENTRY_WIDTH));
            float_store21(ctx,entry+WENTRY_ALIGN_X,(float)result);}
    }
}

/** 80184F9C PSO3_TChCrLoadGmNjReq_Ctor (39 instructions).
 * r3=model request,r4=parent,r5=descriptor. Copy its descriptor fields and bounded
 * filename, initialize model/resource state and its original timeout value0x14FA. */
void port_TChCrLoadGmNjReq_Ctor(CPUState* ctx){
    u32 request=ctx->gpr[3],parent=ctx->gpr[4],desc=ctx->gpr[5];guest_call(ctx,PSO3_TObject_Ctor_80134A60,request,parent);
    g_w32(ctx,request+LDREQ_VTABLE,MODEL_REQUEST_VTABLE21);g_w32(ctx,request,g_u32(ctx,G_TCHCRLOADGMNJREQ_CLASS_NAME_PTR));
    g_w32(ctx,request+LDREQ_DESC_08,g_u32(ctx,desc+8));g_w32(ctx,request+LDREQ_DESC_10,g_u32(ctx,desc+0x10));
    g_w32(ctx,request+LDREQ_DESC_04,g_u32(ctx,desc+4));g_w32(ctx,request+LDREQ_DESC_0C,g_u32(ctx,desc+12));
    guest_call(ctx,SDK_strncpy,request+LDREQ_FILENAME,g_u32(ctx,desc),0x30);g_w32(ctx,request+LDREQ_FILENAME_PTR,request+LDREQ_FILENAME);
    g_w32(ctx,request+LDREQ_F64,0);g_w32(ctx,request+LDREQ_MODEL,0);g_w32(ctx,request+LDREQ_F6C,0);g_w32(ctx,request+LDREQ_TIMEOUT,0x14FA);
    g_w32(ctx,request+LDREQ_F2C,0);ctx->gpr[3]=request;
}

/** 80184F28 PSO3_TChCrLoadGmNjReq_Dtor (29 instructions).
 * r3=model request,r4=delete flag. Release its load slot, owned binary model and
 * base; optionally free for a positive signed short flag. Return the request address. */
void port_TChCrLoadGmNjReq_Dtor(CPUState* ctx){
    u32 request=ctx->gpr[3],flag=ctx->gpr[4];if(request){g_w32(ctx,request+LDREQ_VTABLE,MODEL_REQUEST_VTABLE21);
        guest_call(ctx,PSO3_TChCrLoadGmNjReq_ReleaseLoadSlot,request);u32 model=g_u32(ctx,request+LDREQ_MODEL);if(model)guest_call(ctx,PSO3_TBinModel_Release,model,1);
        guest_call(ctx,PSO3_TObject_Dtor,request,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,request);}
    ctx->gpr[3]=request;
}

/** 8006ABD4 PSO3_TGvrTextureLoader_UploadTexture (26 instructions).
 * r3=loader. When scratch is available, acquire it, decompress the shared PRS data,
 * upload the GVM to its texture list, release scratch, clear the list and close loading. */
void port_TGvrTextureLoader_UploadTexture(CPUState* ctx){
    u32 loader=ctx->gpr[3];if(guest_call(ctx,PSO3_GetGlobal5DDC_8001B7E0)!=1)return;
    u32 scratch=guest_call(ctx,PSO3_TmpBuf_Alloc,g_u32(ctx,SMALL_DATA(-0x7DD0)));guest_call(ctx,PSO3_PRS_Decompress_Thunk,scratch);
    guest_call(ctx,PSO3_Gvr_UploadToGX_8038C7E0,scratch,g_u32(ctx,loader+GVRLOAD_TEXTURE_LIST));guest_call(ctx,PSO3_TmpBuf_ReleaseByKey,g_u32(ctx,SMALL_DATA(-0x7DD0)));
    g_w32(ctx,loader+GVRLOAD_TEXTURE_LIST,0);guest_call(ctx,PSO3_TAdxFileHandle_CloseAndClearBits,loader);
}

/** 8006A688 PSO3_TCardTexLoadTask_Dtor (45 instructions).
 * r3=texture task,r4=delete flag. Release the selected shared loader, loaded texture,
 * child tasks and base, optionally free for a positive signed short flag; return task. */
void port_TCardTexLoadTask_Dtor(CPUState* ctx){
    u32 task=ctx->gpr[3],flag=ctx->gpr[4];if(task){g_w32(ctx,task+TEXTASK_VTABLE,TEXTURE_TASK_VTABLE21);
        s32 state=g_s32(ctx,task+TEXTASK_STATE);if(state==2)guest_call(ctx,PSO3_Bits32_TestAndClearIfNot,g_u32(ctx,G_TITEMLOAD_TEX_CACHE_B));
        else if(state==3)guest_call(ctx,PSO3_Bits32_TestAndClearIfNot,g_u32(ctx,G_TITEMLOAD_TEX_CACHE_A));
        u32 textures=g_u32(ctx,task+TEXTASK_TEXTURES);if(textures&&g_u32(ctx,g_u32(ctx,textures)+8))guest_call(ctx,PSO3_Nj_ReleaseTexture_Thunk2,textures);
        guest_call(ctx,PSO3_TObject_DeleteChildren_801348F0,task);guest_call(ctx,PSO3_TObject_Dtor,task,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,task);}
    ctx->gpr[3]=task;
}
