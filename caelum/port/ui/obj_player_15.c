/* Batch15: shared PAL windows, HUD frames, figure models, scene objects and draw queues.
 * Guest structures remain big-endian; one code path serves all source discs. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
static const u32 FN15_PushMatrix=PSO3_Nj_PushMatrix_803881B4, FN15_PopMatrix=PSO3_Nj_PopMatrix_80388200, FN15_TranslateM=PSO3_Nj_TranslateM_80387CA8;
static const u32 FN15_SetTexList=PSO3_Nj_SetTexList_80388E20, FN15_CallVf12=PSO3_TObject_CallVf12_801DD254, FN15_FrameGet20=PSO3_TCFrameItem_Get_20_80201DA0;
static const u32 FN15_MarkForDelete=PSO3_UIObject_MarkForDelete_80017B74, FN15_SE_Play=PSO3_SE_Play_80130608, FN15_GetEntry=PSO3_TWindowBase_GetEntry;
static const u32 FN15_ClearVelocity=PSO3_TObjPlayer_ClearVelocity, FN15_Thunk801960F0=PSO3_Thunk_801960f0_801B3D80;

static u32 virtual_method(CPUState* ctx,u32 object,u32 vtable_field,u32 slot){
    return g_u32(ctx,g_u32(ctx,object+vtable_field)+slot);
}
static void set_fpr(CPUState* ctx,int reg,f64 value){ctx->fpr[reg]=value;ctx->ps1[reg]=value;}
static void store_f32_15(CPUState* ctx,u32 at,f64 value){g_w32(ctx,at,lf_f32bits((f32)value));}
static f64 read_f64(CPUState* ctx,u32 at){return lf_f64(((u64)g_u32(ctx,at)<<32)|g_u32(ctx,at+4));}

/* Model draw queue (shared by Render and Update). */
enum { DQ_ENTRIES=0x1C, DQ_COUNT=0x20, DQ_ENTRY_SIZE=0x24 };

/* Constant-pool entries (GUEST_R2 - x) used below; values read with tools/port_peek.py. */
#define CP_F32_1_0        (GUEST_R2-0x699C)   /* f32 1.0: full opacity */
#define CP_F32_0_0_6650   (GUEST_R2-0x6650)   /* f32 0.0: texture animation restart frame */
#define CP_BONE_SPEED_IDLE   0x74F8u          /* f32 -0.016667 (-1/60) per tick */
#define CP_BONE_SPEED_BLEND  0x74F4u          /* f32 0.13333 (8/60) per tick */
#define CP_BONE_SPEED_MOVE   0x74F0u          /* f32 0.016667 (1/60) per tick */
#define CP_BONE_PHASE_MIN    0x74ECu          /* f32 0.0 */
#define CP_BONE_PHASE_MAX    0x74E8u          /* f32 1.0 */
#define CP_AE_ZERO        0x3FF8u             /* f32 0.0: z / unused coordinate */
#define CP_AE_DEG_TO_ANGLE 0x3FF4u            /* f32 182.0444 = 65536/360: degrees to angle units */
#define CP_AE_HALF        0x3FF0u             /* f32 0.5 */
#define CP_AE_ONE         0x3FECu             /* f32 1.0: scale z */
#define CP_SCROLL_MIN     (GUEST_R2-0x5C90)   /* f32 0.0: lowest scroll offset */
#define CP_SCROLL_MARGIN  (GUEST_R2-0x5C8C)   /* f32 20.0: height not scrollable */
#define CP_SCROLL_MARGIN_SUB (GUEST_R2-0x5C88) /* f32 6.0: extra margin with a sub-object */
#define CP_AE_FRAME_BIAS_ADDR G_CP_AE_FRAME_BIAS_ADDR     /* f64 bias for the int->double conversion of the last frame */
#define CP_SPIN_NEG       (GUEST_R2-0x2FA0)   /* f32 -1.0 */
#define CP_SPIN_POS       (GUEST_R2-0x2F9C)   /* f32 1.0 */

/** 8021A348 PSO3_TObject_CallVf12OnSlot (68 instructions).
 * r3 = battle object. Picks the slot table for the object's state (acting or not, layout
 * flag +0x5D94) and returns the entry selected by the current action's kind, or 0. */
void port_TObject_CallVf12OnSlot(CPUState* ctx){
    enum { OBJ_ALT_LAYOUT=0x5D94, TBL_ACTING=0x6C0, TBL_ACTING_ALT=0x720, TBL_IDLE=0x6F0, TBL_IDLE_ALT=0x750 };
    const u32 TABLES=G_GAME_FIGURE_ANIM_TABLES;
    u32 object=ctx->gpr[3],result=0;
    u32 state=guest_call(ctx,PSO3_Object_GetAt5e08_801E06D0);
    u32 action=guest_call(ctx,FN15_CallVf12,object,0xFFFFFFFFu),table;
    int alternate=g_u32(ctx,object+OBJ_ALT_LAYOUT)!=0;
    /* Pick the slot table: acting vs idle, normal vs alternate layout; indexed by state. */
    if(action&&guest_call(ctx,PSO3_Battle_PlayerMayActNowFromObj_80218EF0,object))table=g_u32(ctx,TABLES+(alternate?TBL_ACTING_ALT:TBL_ACTING)+(state<<2));
    else table=g_u32(ctx,TABLES+(alternate?TBL_IDLE_ALT:TBL_IDLE)+(state<<2));
    /* Entry chosen by the current action's kind (8-byte entries). */
    if(table){
        u32 current=guest_call(ctx,FN15_CallVf12,object,0xFFFFFFFFu);
        u32 kind=guest_call(ctx,virtual_method(ctx,current,8,0x14),current);
        result=g_u32(ctx,table+(kind<<3));
    }
    ctx->gpr[3]=result;
}

/** 800D16B0 PSO3_TObjPlayer_SetTransparencyMaterial (25 instructions).
 * r3 = player. While the player is faded below full opacity, enables alpha blending and
 * the player's constant material. No result. */
void port_TObjPlayer_SetTransparencyMaterial(CPUState* ctx){
    enum { PLAYER_OPACITY_OBJ=0x608, PLAYER_CONST_MATERIAL=0x624 };
    u32 player=ctx->gpr[3];
    /* Read the player's current opacity (returned in f1). */
    guest_call(ctx,PSO3_TItem_GetF1C_8005C610,player+PLAYER_OPACITY_OBJ);
    /* Fully opaque: nothing to set up. */
    if(ctx->fpr[1]>=g_f32(ctx,CP_F32_1_0))return;
    /* Faded: enable source-alpha blending and the constant material. */
    guest_call(ctx,PSO3_Nj_SetBlendSrcAlpha_8009F584);
    g_w32(ctx,G_NJ_RENDER_MODE,g_u32(ctx,G_NJ_RENDER_MODE)|0x810);
    guest_call(ctx,PSO3_Nj_SetConstantAttr_8038D51C,0xFFFFFFFFu,0x800);
    guest_call(ctx,PSO3_Nj_SetConstantMaterial_8038D528,player+PLAYER_CONST_MATERIAL);
}

/** 8013445C PSO3_Object_ProcessFlag (25 instructions).
 * r3 = object. Returns 1 after marking it (bit 0x200) when not yet processed; clears the
 * process bits and returns 0 otherwise or when disabled (bit 0x400). */
void port_Object_ProcessFlag(CPUState* ctx){
    enum { OBJ_FLAGS=4, OBJ_FLAG_DISABLED=0x400 };
    u32 object=ctx->gpr[3];
    /* Disabled objects are never processed. */
    if(g_u16(ctx,object+OBJ_FLAGS)&OBJ_FLAG_DISABLED){ctx->gpr[3]=0;return;}
    if(!guest_call(ctx,PSO3_Object_Mask4_400)){guest_call(ctx,PSO3_Object_Set4Bit200,object);ctx->gpr[3]=1;}
    else{guest_call(ctx,PSO3_Object_Clear4Bits_801344C0,object);ctx->gpr[3]=0;}
}

/** 801F4F4C PSO3_TObjMotion_PauseAndAdvance (50 instructions).
 * r3 = motion object, r4 = 0 to wrap with the B0 flag, r5 = pause around the advance.
 * Advances the motion one step, pausing/resuming it unless bit 5 already pauses it. */
void port_TObjMotion_PauseAndAdvance(CPUState* ctx){
    u32 motion=ctx->gpr[3],wrap=ctx->gpr[4]==0,pause=ctx->gpr[5];
    if(wrap)guest_call(ctx,PSO3_Object_SetFlagB0_8003E9E8);
    u32 paused=guest_call(ctx,PSO3_Object_GetB0Bit5_800E7618,motion);
    if(pause&&!paused)guest_call(ctx,PSO3_TObjMotion_PauseMotion_800DF8AC,motion);
    guest_call(ctx,PSO3_TObjMotion_AdvanceMotion_800A0BAC,motion);
    if(pause&&!paused)guest_call(ctx,PSO3_TObjMotion_ResumeMotion_800E0928,motion);
    if(wrap)guest_call(ctx,PSO3_Object_ClearB0Bit0_8003D08C,motion);
}

/** 80149798 PSO3_Ui2D_ShiftVertices (70 instructions).
 * r3 = 2D UI list, r4/r5 = x/y shift, r6 = type-8 value, r7 = also adjust flags. When a
 * linked type-8 list matches, shifts every vertex of the quad/strip blocks (kinds 5/6) and
 * flushes them. No result. */
void port_Ui2D_ShiftVertices(CPUState* ctx){
    enum { UI_LINK_A=8, UI_LINK_B=0xC, UI_KIND_QUAD=5, UI_KIND_STRIP=6, UI_BLOCK_SIZE=0x10, UI_BLOCK_COUNT=2, UI_BLOCK_VERTS=8 };
    u32 list=ctx->gpr[3];s32 dx=(s32)ctx->gpr[4],dy=(s32)ctx->gpr[5];
    u32 value=ctx->gpr[6],adjust=ctx->gpr[7];int matched=0;
    /* Test both linked type-8 lists against the value; optionally adjust their flags. */
    for(u32 at=UI_LINK_A;at<=UI_LINK_B;at+=4){
        u32 linked=g_u32(ctx,list+at);
        if(linked&&guest_call(ctx,PSO3_List_TestType8Value,linked,value)==1){
            matched=1;
            if(adjust)guest_call(ctx,PSO3_List_AdjustType8Flags,g_u32(ctx,list+at));
        }
    }
    if(!matched)return;
    /* Walk the blocks (terminated by kind 0xFF); shift the vertices of quad/strip blocks. */
    for(u32 block=g_u32(ctx,list);block&&g_u8(ctx,block)!=0xFF;block+=UI_BLOCK_SIZE){
        u32 kind=g_u8(ctx,block);
        if(kind!=UI_KIND_QUAD&&kind!=UI_KIND_STRIP)continue;
        u32 count=g_u16(ctx,block+UI_BLOCK_COUNT),vertex=g_u32(ctx,block+UI_BLOCK_VERTS);
        for(u32 i=0;i<count;i++,vertex+=4){
            g_w16(ctx,vertex,(u16)(g_s16(ctx,vertex)+dx));
            g_w16(ctx,vertex+2,(u16)(g_s16(ctx,vertex+2)+dy));
        }
        /* Flush the moved vertices (4 bytes each) out of the data cache. */
        guest_call(ctx,SDK_DCFlushRangeNoSync,g_u32(ctx,block+UI_BLOCK_VERTS),g_u16(ctx,block+UI_BLOCK_COUNT)<<2);
    }
}

/* Shared body of the creature figure draw functions: texture list, offset, scale table. */
static void figure_draw15(CPUState* ctx,u32 offset_constant,u32 scale_table){
    enum { FIG_TEXLIST=0xFC, FIG_Y=0x53C, FIG_KIND=0x540, FIG_SCALE_STRIDE=0xC };
    u32 figure=ctx->gpr[3];
    guest_call(ctx,FN15_SetTexList,g_u32(ctx,figure+FIG_TEXLIST));
    guest_call(ctx,FN15_PushMatrix);
    f64 offset=g_f32(ctx,GUEST_R2-offset_constant);
    set_fpr(ctx,1,offset);set_fpr(ctx,2,g_f32(ctx,figure+FIG_Y));set_fpr(ctx,3,offset);
    guest_call(ctx,FN15_TranslateM,0);
    guest_call(ctx,PSO3_Nj_ScaleV_80388228,scale_table+g_u32(ctx,figure+FIG_KIND)*FIG_SCALE_STRIDE);
    guest_call(ctx,PSO3_TCFigureCreatureBase_DrawMotionEnvMap,figure);
    guest_call(ctx,FN15_PopMatrix);
}
/** 80205FB4 PSO3_TCFigureShark_DrawModel (27 instructions). r3 = figure. No result. */
void port_TCFigureShark_DrawModel(CPUState* ctx){figure_draw15(ctx,0x44EC,G_SHARK_SCALE_TABLE);}
/** 802025A0 PSO3_TCFigureMoja_DrawModel (27 instructions). r3 = figure. No result. */
void port_TCFigureMoja_DrawModel(CPUState* ctx){figure_draw15(ctx,0x4578,G_TCFIGUREMOJA_DRAW_PARAMS);}

/** 8016FCD0 PSO3_TWindowMessage_ScrollOutOldEntries (66 instructions).
 * r3 = message window. Releases entries whose bottom edge scrolled above the view (+0x70),
 * advancing the write cursor (+0x74, and the read cursor when equal) with wraparound. */
void port_TWindowMessage_ScrollOutOldEntries(CPUState* ctx){
    enum { WRITE=0x74, READ=0x78, FLAGS=0x80, COUNT=0x90, VIEW=0x70, ENTRY_Y=0x10, ENTRY_H=0x18, SLOT_FLAG_PENDING=8 };
    u32 window=ctx->gpr[3];
    u32 entry=guest_call(ctx,FN15_GetEntry,window,g_u32(ctx,window+WRITE));
    u32 slot=g_u32(ctx,window+FLAGS)+(g_u32(ctx,window+WRITE)<<3);
    while(guest_call(ctx,PSO3_WEntry_GetText,entry)){
        f64 bottom=(f32)(g_f32(ctx,entry+ENTRY_Y)+g_f32(ctx,entry+ENTRY_H));
        if(!(bottom<g_f32(ctx,window+VIEW)))break;
        guest_call(ctx,PSO3_TWindow_SetTextInEntry,window,entry);
        g_w32(ctx,slot,0);g_w32(ctx,slot+4,0);
        s32 read=(s32)g_u32(ctx,window+READ);
        if(read==(s32)g_u32(ctx,window+WRITE)){
            g_w32(ctx,window+READ,(u32)(read+1));
            if(read+1>=(s32)g_u32(ctx,window+COUNT))g_w32(ctx,window+READ,0);
        }
        s32 write=(s32)g_u32(ctx,window+WRITE)+1;
        g_w32(ctx,window+WRITE,(u32)write);
        if(write>=(s32)g_u32(ctx,window+COUNT))g_w32(ctx,window+WRITE,0);
        entry=guest_call(ctx,FN15_GetEntry,window,g_u32(ctx,window+WRITE));
        slot=g_u32(ctx,window+FLAGS)+(g_u32(ctx,window+WRITE)<<3);
        u32 flags=g_u32(ctx,slot);
        if(flags&SLOT_FLAG_PENDING){g_w32(ctx,slot,flags&~(u32)SLOT_FLAG_PENDING);guest_call(ctx,PSO3_Object_Clear2BitsB);}
    }
}

/** 8011C550 PSO3_TScene_AdvanceTextureAnimations (70 instructions).
 * No arguments. Clears every texture animation's "stepped" bit, then steps each animation
 * once (shared animations step only once), wrapping the frame past the last one. */
void port_TScene_AdvanceTextureAnimations(CPUState* ctx){
    enum { STEPPED=0x40000, ANIMS=0x24, ANIM_COUNT=0x2C, GROUP=0x34, ANIM=0x20,
           MGR_GROUPS=0x10, MGR_GROUP_COUNT=8,
           ANIM_FRAMES=4, ANIM_CURRENT=0xC, ANIM_SPEED=0x10, ANIM_FLAGS=0x1C, FRAMES_COUNT=4 };
    u32 sp=port_frame_enter(ctx,0x10);
    if(g_u32(ctx,G_GAME_ANIM_SCRIPT_MGR)){
        u32 group=g_u32(ctx,g_u32(ctx,G_GAME_ANIM_SCRIPT_MGR)+MGR_GROUPS);
        for(s32 i=0;i<g_s16(ctx,g_u32(ctx,G_GAME_ANIM_SCRIPT_MGR)+MGR_GROUP_COUNT);i++,group+=GROUP){
            u32 anim=g_u32(ctx,group+ANIMS);
            for(s32 j=0;j<(s32)g_u32(ctx,group+ANIM_COUNT);j++,anim+=ANIM)
                g_w32(ctx,anim+ANIM_FLAGS,g_u32(ctx,anim+ANIM_FLAGS)&~(u32)STEPPED);
        }
        group=g_u32(ctx,g_u32(ctx,G_GAME_ANIM_SCRIPT_MGR)+MGR_GROUPS);
        for(s32 i=0;i<g_s16(ctx,g_u32(ctx,G_GAME_ANIM_SCRIPT_MGR)+MGR_GROUP_COUNT);i++,group+=GROUP){
            u32 anim=g_u32(ctx,group+ANIMS);
            for(s32 j=0;j<(s32)g_u32(ctx,group+ANIM_COUNT);j++,anim+=ANIM){
                /* Shared animations step only once per call. */
                if(g_u32(ctx,anim+ANIM_FLAGS)&STEPPED)continue;
                store_f32_15(ctx,anim+ANIM_CURRENT,(f32)(g_f32(ctx,anim+ANIM_CURRENT)+g_f32(ctx,anim+ANIM_SPEED)));
                u32 frames=g_u32(ctx,anim+ANIM_FRAMES);
                if(frames){
                    /* Wrap to the restart frame once past the last frame. */
                    u32 last=g_u32(ctx,frames+FRAMES_COUNT)-1;
                    g_w32(ctx,sp+8,0x43300000u);g_w32(ctx,sp+0xC,last);
                    f64 limit=(f32)(lf_f64(((u64)0x43300000u<<32)|last)-read_f64(ctx,CP_AE_FRAME_BIAS_ADDR));
                    if(g_f32(ctx,anim+ANIM_CURRENT)>limit)g_w32(ctx,anim+ANIM_CURRENT,g_u32(ctx,CP_F32_0_0_6650));
                }
                g_w32(ctx,anim+ANIM_FLAGS,g_u32(ctx,anim+ANIM_FLAGS)|STEPPED);
            }
        }
    }
    port_frame_leave(ctx,0x10);
}

/** 800AF884 PSO3_TObjFogCollision_Manager_Update (65 instructions).
 * r3 = fog collision manager. State 0 applies a pending fog request (+0x1C, value +0x20
 * clamped to 0..127) or moves to state 1; state 1 resets on a new request. No result. */
void port_TObjFogCollision_Manager_Update(CPUState* ctx){
    enum { PENDING=0x1C, VALUE=0x20, OFF=0x24, FOG=0x28, STATE=0x2C, FOG_VALUE_BIAS=0x1000, FOG_VALUE_MAX=0x7F };
    u32 manager=ctx->gpr[3];
    s32 state=(s32)g_u32(ctx,manager+STATE);
    if(state==0){
        if((s32)g_u32(ctx,manager+PENDING)>0){
            s32 value=(s32)g_u32(ctx,manager+VALUE);
            if(value>=FOG_VALUE_BIAS)value-=FOG_VALUE_BIAS;
            if(value<0)value=0;else if(value>FOG_VALUE_MAX)value=FOG_VALUE_MAX;
            guest_call(ctx,PSO3_Stub_Return0_Thunk6,g_u32(ctx,manager+FOG),(u32)value,g_u32(ctx,manager+OFF)?0:1);
            g_w32(ctx,manager+PENDING,0);
        }else{
            g_w32(ctx,manager+STATE,1);
            guest_call(ctx,PSO3_Stub_Return0_ThunkC,g_u32(ctx,manager+FOG),g_u32(ctx,manager+OFF)?0:1);
        }
    }else if(state==1&&(s32)g_u32(ctx,manager+PENDING)>0){
        g_w32(ctx,manager+PENDING,0);g_w32(ctx,manager+STATE,0);
    }
    g_w32(ctx,manager+VALUE,0);
}

/** 802F4DC4 PSO3_TWindowTacticalSituation_Update (61 instructions).
 * r3 = tactical-situation window. Updates the player rows while open, otherwise deletes
 * the row objects and resets the animation; then updates or clears the header. */
void port_TWindowTacticalSituation_Update(CPUState* ctx){
    enum { TAC_STATE=0x1C, TAC_STATE_OPEN=1, TAC_STATE_HEADER=2, TAC_ANIM=0x28, TAC_ANIM_CHANNELS=0x1C,
           TAC_ROWS=0x2C, TAC_ROW_STRIDE=0x20, TAC_ROW_ELEMS=8, TAC_HEADERS=0xAC };
    u32 window=ctx->gpr[3];
    if(g_u32(ctx,window+TAC_STATE)&TAC_STATE_OPEN){
        /* Open: refresh the rows and clear the animation's flags. */
        guest_call(ctx,PSO3_TWindowTacticalSituation_UpdatePlayerRows);
        guest_call(ctx,PSO3_AeFlags4_ClearE0,g_u32(ctx,window+TAC_ANIM)+TAC_ANIM_CHANNELS);
    }else{
        /* Closed: delete every row element (4 players x 8) and header object. */
        for(u32 player=0;player<4;player++){
            for(u32 i=0;i<TAC_ROW_ELEMS;i++){
                u32 at=window+player*TAC_ROW_STRIDE+TAC_ROWS+i*4;
                if(g_u32(ctx,at)){guest_call(ctx,FN15_MarkForDelete,g_u32(ctx,at));g_w32(ctx,at,0);}
            }
            u32 at=window+TAC_HEADERS+player*4;
            if(g_u32(ctx,at)){guest_call(ctx,FN15_MarkForDelete,g_u32(ctx,at));g_w32(ctx,at,0);}
        }
        guest_call(ctx,PSO3_AeAnim_ResetChannelFrames_8024EEAC,g_u32(ctx,window+TAC_ANIM)+TAC_ANIM_CHANNELS);
        guest_call(ctx,PSO3_CardObjFlags_Set20_8024F244,g_u32(ctx,window+TAC_ANIM)+TAC_ANIM_CHANNELS);
    }
    /* Header: updated when its state bit is set, otherwise cleared. */
    guest_call(ctx,(g_u32(ctx,window+TAC_STATE)&TAC_STATE_HEADER)?PSO3_TWindowTacticalSituation_UpdateHeader:PSO3_TWindowTacticalSituation_ClearAllElements,window);
}

/** 801DCD34 PSO3_StageComp_AnimModelB_Update (54 instructions).
 * r3 = animated board model. Builds the height grid once, then (outside pauses) counts
 * the idle sound timer and plays the ambient keyed sound up to 120 times. No result. */
void port_StageComp_AnimModelB_Update(CPUState* ctx){
    enum { TICKS=0x1820, SOUND=0x1824, BUILT=0x1828, SOUND_RESUME_LIMIT=0x3C, SOUND_MAX=0x78 };
    u32 model=ctx->gpr[3];
    if(!g_u32(ctx,model+BUILT)){g_w32(ctx,model+BUILT,1);guest_call(ctx,PSO3_BoardMesh_BuildHeightGrid);}
    guest_call(ctx,FN15_Thunk801960F0,0x1F);
    if(guest_call(ctx,PSO3_Object_SetFlagF0,0))return;
    if(guest_call(ctx,PSO3_Global_Test3fbc))return;
    if(guest_call(ctx,PSO3_Global_Get164OrNull_802296B8)<SOUND_RESUME_LIMIT){
        u32 sound=g_u32(ctx,model+SOUND);
        if(sound)g_w32(ctx,model+SOUND,sound-1);
    }else if((s32)g_u32(ctx,model+SOUND)<SOUND_MAX){
        guest_call(ctx,PSO3_ObjRef_GetA8,model);
        u32 owner=guest_call(ctx,PSO3_Object_Get66d0);
        guest_call(ctx,PSO3_SE_PlayKeyed_80130424,0x40059472u,owner,0,0,0);
        g_w32(ctx,model+SOUND,g_u32(ctx,model+SOUND)+1);
    }
    g_w32(ctx,model+TICKS,g_u32(ctx,model+TICKS)+1);
}

/** 80232F90 PSO3_StageComp_UnguisLapisProp_RenderPass2Stub (25 instructions).
 * No arguments: pushes/pops a matrix translated by the sum of two prop offsets. */
void port_StageComp_UnguisLapisProp_RenderPass2Stub(CPUState* ctx){
    const u32 A=G_UNGUISLAPIS_PROP_OFFSET_A,B=G_UNGUISLAPIS_PROP_OFFSET_B;   /* two f32[3] prop offsets, summed into the translation */
    enum { STK_TRANSLATION=8 };
    u32 sp=port_frame_enter(ctx,0x20);
    for(u32 i=0;i<3;i++)store_f32_15(ctx,sp+STK_TRANSLATION+i*4,(f32)(g_f32(ctx,A+i*4)+g_f32(ctx,B+i*4)));
    guest_call(ctx,FN15_PushMatrix);
    guest_call(ctx,PSO3_Nj_Translate_80388288,sp+STK_TRANSLATION);
    guest_call(ctx,FN15_PopMatrix);
    port_frame_leave(ctx,0x20);
}

/** 802FA120 PSO3_TCAeLayKirikaeZ_Update (67 instructions).
 * r3 = switch-Z layer frame. Shows it while the figure animates or the action is kind 10;
 * otherwise hides it and switches its animation mode/speed on change. No result. */
void port_TCAeLayKirikaeZ_Update(CPUState* ctx){
    enum { COLOR=0x58, ANIM=0x90, MODE=0xD8, ACTION_KIND_SHOWN=0xA };
    u32 frame=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);
    guest_call(ctx,PSO3_TCAeFrm_Update_8021DAD0,frame);
    u32 mode=g_u32(ctx,frame+MODE);
    u32 item=guest_call(ctx,FN15_FrameGet20,frame);
    u32 action=guest_call(ctx,FN15_CallVf12,item,0xFFFFFFFFu);
    guest_call(ctx,FN15_FrameGet20,frame);
    int shown=guest_call(ctx,PSO3_TCFigure_IsAnimPlaying_8021CB48)!=0;
    if(!shown&&action)shown=guest_call(ctx,virtual_method(ctx,action,8,0x14),action)==ACTION_KIND_SHOWN;
    /* Shown: colour without alpha; hidden: full white and the mode follows the figure. */
    if(shown)g_w32(ctx,frame+COLOR,0xFFFFFFu);
    else{
        g_w32(ctx,frame+COLOR,0xFFFFFFFFu);
        mode=guest_call(ctx,PSO3_TCFigure_IsAnimPlaying_Thunk)?0:1;
    }
    (void)sp;
    if(g_u32(ctx,frame+MODE)!=mode){
        guest_call(ctx,PSO3_TCAeFrm_RebuildSprite_8021DFF4,frame,0x10);
        u32 anim=g_u32(ctx,frame+ANIM);
        if(anim){
            guest_call(ctx,PSO3_AeAnim_SetMode_8024F1E4,anim,mode?1:0);
            set_fpr(ctx,1,g_f32(ctx,mode?CP_SPIN_NEG:CP_SPIN_POS));
            guest_call(ctx,PSO3_Ae_SetF30_8024F298,g_u32(ctx,frame+ANIM));
            g_w32(ctx,frame+MODE,mode);
        }
    }
    port_frame_leave(ctx,0x20);
}

/** 80286B78 PSO3_TIconList_Render (25 instructions).
 * r3 = icon list. Renders the frame, then queues the ten icon effects when visible. */
void port_TIconList_Render(CPUState* ctx){
    enum { ICONS_VISIBLE=0x54, ICONS=0xD8, ICON_STRIDE=0x14, ICON_COUNT=10 };
    u32 list=ctx->gpr[3];
    guest_call(ctx,PSO3_TCAeFrm_Render_8021DEB0);
    if(!(g_u32(ctx,list+ICONS_VISIBLE)&0xF0000000u))return;
    for(u32 i=0;i<ICON_COUNT;i++){
        u32 icon=g_u32(ctx,list+ICONS+i*ICON_STRIDE);
        if(icon)guest_call(ctx,PSO3_BattleUi_QueueFx12_80226B48,icon);
    }
}

/** 80059FA8 PSO3_TObjEZBoneRotPlayer_Update (63 instructions).
 * r3 = bone rotation player. Advances the rotation phase (+0x94) at a speed chosen by the
 * owner's action flags, clamps it, steps the frame and remembers the owner's state. */
void port_TObjEZBoneRotPlayer_Update(CPUState* ctx){
    enum { PHASE=0x94, OWNER=0x98, LAST_STATE=0x9C, OWNER_FLAGS=0x320, OWNER_STATE=0x60 };
    u32 player=ctx->gpr[3],owner=g_u32(ctx,player+OWNER);
    u32 flags=g_u32(ctx,owner+OWNER_FLAGS)&0xDF7FFu;
    u32 speed;
    /* Phase speed by the owner's action flags (reverse when idle, forward when moving). */
    if(flags&0x99003u)speed=CP_BONE_SPEED_IDLE;
    else if((flags&0x1E0u)||g_u32(ctx,player+LAST_STATE)!=g_u32(ctx,owner+OWNER_STATE))speed=CP_BONE_SPEED_BLEND;
    else if(flags&0x4661Cu)speed=CP_BONE_SPEED_MOVE;
    else speed=CP_BONE_SPEED_IDLE;
    store_f32_15(ctx,player+PHASE,(f32)(g_f32(ctx,player+PHASE)+g_f32(ctx,GUEST_R2-speed)));
    f64 phase=g_f32(ctx,player+PHASE);
    /* Clamp the phase to 0..1. */
    if(phase<g_f32(ctx,GUEST_R2-CP_BONE_PHASE_MIN))g_w32(ctx,player+PHASE,g_u32(ctx,GUEST_R2-CP_BONE_PHASE_MIN));
    else if(phase>g_f32(ctx,GUEST_R2-CP_BONE_PHASE_MAX))g_w32(ctx,player+PHASE,g_u32(ctx,GUEST_R2-CP_BONE_PHASE_MAX));
    guest_call(ctx,PSO3_TObjEZBoneRotPlayer_AdvanceFrame,player);
    g_w32(ctx,player+LAST_STATE,g_u32(ctx,g_u32(ctx,player+OWNER)+OWNER_STATE));
}

/* Shared motion-frame sound check: plays the sound when the motion crosses the frame. */
static void frame_sound15(CPUState* ctx,u32 figure,u32 frame_constant,u32 sound){
    enum { SOUND_POS=0x174 };
    u32 motion=virtual_method(ctx,figure,0x18,0xC0);
    guest_call(ctx,motion,figure,0);
    f64 mark=g_f32(ctx,GUEST_R2-frame_constant);
    if(!(ctx->fpr[1]<=mark))return;
    guest_call(ctx,virtual_method(ctx,figure,0x18,0xC0),figure,1);
    if(ctx->fpr[1]>g_f32(ctx,GUEST_R2-frame_constant))guest_call(ctx,FN15_SE_Play,sound,figure+SOUND_POS,0,0);
}

/** 80206020 PSO3_TCFigureShark_MotionTick (66 instructions).
 * r3 = shark figure. During attack states 3/4 updates the weapon trail and plays the hit
 * sound on the hit frame; then plays the step sound when its frame is crossed. */
void port_TCFigureShark_MotionTick(CPUState* ctx){
    enum { FIG_STATE=0xB8, FIG_KIND=0x540, FIG_SOUND_POS=0x174, SHARK_STATE_ATTACK_A=3, SHARK_STATE_ATTACK_B=4 };
    u32 figure=ctx->gpr[3];s32 state=g_s16(ctx,figure+FIG_STATE);
    if(state==SHARK_STATE_ATTACK_A||state==SHARK_STATE_ATTACK_B){
        guest_call(ctx,PSO3_TCFigureShark_UpdateWeaponTrail);
        set_fpr(ctx,1,g_f32(ctx,GUEST_R2-0x44E8));
        if(guest_call(ctx,PSO3_TObjMotion_FrameCrossed,figure)){
            s32 kind=(s32)g_u32(ctx,figure+FIG_KIND);
            guest_call(ctx,FN15_SE_Play,(kind==3||kind==4)?0x38F0Cu:0x38F13u,figure+FIG_SOUND_POS,0,0);
        }
    }
    frame_sound15(ctx,figure,0x44E4,0x40038F3Au);
}

/** 8020260C PSO3_TCFigureMoja_MotionTick (34 instructions).
 * r3 = moja figure: plays its step sound when the frame is crossed. No result. */
void port_TCFigureMoja_MotionTick(CPUState* ctx){frame_sound15(ctx,ctx->gpr[3],0x4574,0x40038F35u);}

/** 800B91AC PSO3_TObjCardCityDoor_UpdateState (37 instructions).
 * r3 = city door. Runs the state handler (vtable +0x3C/+0x44/+0x48/+0x40 for states 0-3). */
void port_TObjCardCityDoor_UpdateState(CPUState* ctx){
    static const u32 handlers[4]={0x3C,0x44,0x48,0x40};
    enum { DOOR_STATE=0xAC };
    u32 door=ctx->gpr[3];s32 state=(s32)g_u32(ctx,door+DOOR_STATE);
    /* Vtable offsets of the state handlers for states 0..3. */
    if(state>=0&&state<4)guest_call(ctx,virtual_method(ctx,door,0x18,handlers[state]),door);
}

/** 80071608 PSO3_TItemObject_WriteItemData (25 instructions).
 * r3 = item object, r4 = item data. Copies the grind byte for kind-2 items and updates
 * byte 5 from the item state (vtable +0x90). No result. */
void port_TItemObject_WriteItemData(CPUState* ctx){
    enum { ITEM_GRIND=0x108, DATA_GRIND=4, ITEM_KIND_WEAPON=2 };
    u32 item=ctx->gpr[3],data=ctx->gpr[4];
    if((guest_call(ctx,PSO3_TObjFieldBase_GetU8_ED)&0xFF)==ITEM_KIND_WEAPON)g_w8(ctx,data+DATA_GRIND,(u8)g_u8(ctx,item+ITEM_GRIND));
    u32 state=guest_call(ctx,virtual_method(ctx,item,0x18,0x90),item);
    guest_call(ctx,PSO3_UpdateByte5IfState,data,state&0xFF);
}

/** 8024EBEC PSO3_LayoutElem_DrawAeSprite (66 instructions).
 * r3 = layout element set, r4 = element index, r5 = AE layer. Draws the layer's timeline
 * node at its position/rotation/scale around the element's pivot. No result. */
void port_LayoutElem_DrawAeSprite(CPUState* ctx){
    u32 set=ctx->gpr[3],index=ctx->gpr[4],layer=ctx->gpr[5];
    enum { STK_DRAW_PARAMS=8, STK_ANGLE=0x68, SET_ELEMS=4, ELEM_SIZE=0x3C, ELEM_PIVOT_X=8, ELEM_PIVOT_Y=0xC,
           LAYER_X=0x18, LAYER_Y=0x1C, LAYER_ROT=0x24, LAYER_SCALE_X=0x28, LAYER_SCALE_Y=0x2C,
           LAYER_NODE=8, LAYER_RES=0x84, RES_TEXLIST=0x24 };
    u32 sp=port_frame_enter(ctx,0x80);
    /* Fetch the layer's draw parameters, then build position * rotation * pivot * scale. */
    guest_call(ctx,PSO3_TAeLayer_GetDrawParams_8024F300,layer,sp+STK_DRAW_PARAMS);
    guest_call(ctx,FN15_PushMatrix);
    set_fpr(ctx,1,g_f32(ctx,layer+LAYER_X));set_fpr(ctx,2,g_f32(ctx,layer+LAYER_Y));set_fpr(ctx,3,g_f32(ctx,GUEST_R2-CP_AE_ZERO));
    guest_call(ctx,FN15_TranslateM,0);
    /* Rotation in angle units: degrees * 65536/360. */
    f64 angle=(f32)(g_f32(ctx,GUEST_R2-CP_AE_DEG_TO_ANGLE)*g_f32(ctx,layer+LAYER_ROT));
    u64 bits=lf_f64bits(angle),converted;
    if(ppc_fctiw(ctx,angle,true,&converted))bits=converted;
    g_w32(ctx,sp+STK_ANGLE,(u32)(bits>>32));g_w32(ctx,sp+STK_ANGLE+4,(u32)bits);
    guest_call(ctx,PSO3_Nj_RotateZ_80387920,0,(u32)bits);
    u32 pivot=g_u32(ctx,set+SET_ELEMS)+index*ELEM_SIZE;
    f64 half=g_f32(ctx,GUEST_R2-CP_AE_HALF);
    set_fpr(ctx,1,(f32)(half*g_f32(ctx,pivot+ELEM_PIVOT_X)));set_fpr(ctx,2,(f32)(half*g_f32(ctx,pivot+ELEM_PIVOT_Y)));
    set_fpr(ctx,3,g_f32(ctx,GUEST_R2-CP_AE_ZERO));
    guest_call(ctx,FN15_TranslateM,0);
    set_fpr(ctx,1,g_f32(ctx,layer+LAYER_SCALE_X));set_fpr(ctx,2,g_f32(ctx,layer+LAYER_SCALE_Y));set_fpr(ctx,3,g_f32(ctx,GUEST_R2-CP_AE_ONE));
    guest_call(ctx,PSO3_Nj_Scale_803871E0,0);
    /* Translate back by the negated pivot. */
    pivot=g_u32(ctx,set+SET_ELEMS)+index*ELEM_SIZE;
    set_fpr(ctx,1,(f32)(half*-(f64)g_f32(ctx,pivot+ELEM_PIVOT_X)));set_fpr(ctx,2,(f32)(half*-(f64)g_f32(ctx,pivot+ELEM_PIVOT_Y)));
    set_fpr(ctx,3,g_f32(ctx,GUEST_R2-CP_AE_ZERO));
    guest_call(ctx,FN15_TranslateM,0);
    guest_call(ctx,FN15_SetTexList,g_u32(ctx,g_u32(ctx,layer+LAYER_RES)+RES_TEXLIST));
    guest_call(ctx,PSO3_Gx_SetupScreenQuadState_80251B98);
    guest_call(ctx,PSO3_AeTimeline_DrawNode_80250564,sp+STK_DRAW_PARAMS,(u32)(s32)(s16)g_u32(ctx,layer+LAYER_NODE));
    guest_call(ctx,FN15_PopMatrix);
    port_frame_leave(ctx,0x80);
}

/** 801C051C PSO3_TModelDrawQueue_Render (61 instructions).
 * r3 = model draw queue. Draws each queued 0x24-byte entry (position, rotation, effect
 * slot, texture list, object) with its projection texture. No result. */
void port_TModelDrawQueue_Render(CPUState* ctx){
    enum { DQE_ROT=0xC, DQE_TEXLIST=0x18, DQE_OBJECT=0x1C, DQE_FOG_ID=0x20, DQE_SLOT=0x22 };
    u32 queue=ctx->gpr[3];
    for(s32 i=0;i<(s32)g_u32(ctx,queue+DQ_COUNT);i++){
        u32 offset=(u32)i*DQ_ENTRY_SIZE;
        #define ENTRY15 (g_u32(ctx,queue+DQ_ENTRIES)+offset)
        guest_call(ctx,FN15_Thunk801960F0,g_u8(ctx,ENTRY15+DQE_SLOT));
        guest_call(ctx,0x8038B504u,g_u16(ctx,ENTRY15+DQE_FOG_ID));
        guest_call(ctx,PSO3_Gfx_ResetZState_8009EFB0);
        guest_call(ctx,PSO3_Nj_SetModel_8009EDC8,3);
        guest_call(ctx,FN15_PushMatrix);
        guest_call(ctx,PSO3_Nj_Translate_80388288,ENTRY15);
        guest_call(ctx,PSO3_Nj_RotateXYZ_80388080,ENTRY15+DQE_ROT,1);
        guest_call(ctx,PSO3_EffSlot_Dispatch_Thunk_801B3D48,g_u8(ctx,ENTRY15+DQE_SLOT),1,1);
        guest_call(ctx,PSO3_TProjectionTexture_BindTexture,queue);
        guest_call(ctx,PSO3_TProjectionTexture_BeginProjection,queue);
        guest_call(ctx,FN15_SetTexList,g_u32(ctx,ENTRY15+DQE_TEXLIST));
        guest_call(ctx,PSO3_Nj_DrawObject_80389B50,g_u32(ctx,ENTRY15+DQE_OBJECT));
        #undef ENTRY15
        guest_call(ctx,FN15_PopMatrix);
        guest_call(ctx,PSO3_Gx_DisableIndirect_801B3D00,1);
        guest_call(ctx,PSO3_TProjectionTexture_EndProjection,queue);
    }
}

/** 801C0610 PSO3_TModelDrawQueue_Update (28 instructions).
 * r3 = model draw queue. Deletes itself without entries; otherwise clears all entries. */
void port_TModelDrawQueue_Update(CPUState* ctx){
    u32 queue=ctx->gpr[3];
    /* No entry array: delete the queue. */
    if(!g_u32(ctx,queue+DQ_ENTRIES)){guest_call(ctx,FN15_MarkForDelete);return;}
    for(s32 i=0;i<(s32)g_u32(ctx,queue+DQ_COUNT);i++)guest_call(ctx,PSO3_ModelDrawEntry_Clear,g_u32(ctx,queue+DQ_ENTRIES)+(u32)i*DQ_ENTRY_SIZE);
    g_w32(ctx,queue+DQ_COUNT,0);
}

/** 801D0710 PSO3_Object_ProcessNodeAtC (29 instructions).
 * r3 = object, r4 = bits. Returns the node test (+0xC) when the object is enabled and its
 * bits match, else 0. */
void port_Object_ProcessNodeAtC(CPUState* ctx){
    enum { OBJ_NODE=0xC };
    u32 object=ctx->gpr[3],bits=ctx->gpr[4];
    if(!g_u32(ctx,object+OBJ_NODE)){ctx->gpr[3]=0;return;}
    if(!guest_call(ctx,PSO3_Object_Get4Bit0)||!guest_call(ctx,PSO3_Object_TestBits8B,object,bits)){ctx->gpr[3]=0;return;}
    guest_call(ctx,PSO3_Object_TestBits0,g_u32(ctx,object+OBJ_NODE),bits);
}

/** 800D30A8 PSO3_TObjPlayer_TryMoveWithCollision (67 instructions).
 * r3 = player. Tries to move by the velocity; returns 0 when moved, else 1-4 for the kind
 * of blocking (no floor, wall, hit spheres, flag area) after clearing the velocity. */
void port_TObjPlayer_TryMoveWithCollision(CPUState* ctx){
    enum { STK_TARGET=8, PLAYER_POS=0x38, PLAYER_VELOCITY=0x308 };
    const u32 HIT_TEST=PSO3_TObjPlayer_TestHitSphereFlags;
    u32 player=ctx->gpr[3],sp=port_frame_enter(ctx,0x20),blocked=0;
    /* Target position = position + velocity (3 floats). */
    for(u32 i=0;i<3;i++)store_f32_15(ctx,sp+STK_TARGET+i*4,(f32)(g_f32(ctx,player+PLAYER_POS+i*4)+g_f32(ctx,player+PLAYER_VELOCITY+i*4)));
    /* blocked: 1 no floor, 2 wall, 4 hit spheres, 3 flag area; 0 = moved. */
    if(!guest_call(ctx,virtual_method(ctx,player,0x18,0x48),player,sp+STK_TARGET))blocked=1;
    else if(guest_call(ctx,PSO3_TObjPlayer_MoveWithCollision,player))blocked=2;
    else if(guest_call(ctx,HIT_TEST,player,0,0x380000)&&guest_call(ctx,HIT_TEST,player,0,0x1C00000))blocked=4;
    else if(guest_call(ctx,PSO3_TObj_TestFlag334Bit1_Thunk,player,sp+STK_TARGET))blocked=3;
    if(blocked)guest_call(ctx,FN15_ClearVelocity,player);
    ctx->gpr[3]=blocked;
    port_frame_leave(ctx,0x20);
}

/** 8016BB5C PSO3_TWindowMenu_ClampScrollToView (27 instructions).
 * r3 = menu window. Clamps the scroll offset (+0x6C) to the visible range of its
 * scrollbar (narrower when a sub-object exists). No result. */
void port_TWindowMenu_ClampScrollToView(CPUState* ctx){
    enum { STK_RANGE_MIN=8, STK_RANGE_MAX=0xC, MENU_HEIGHT=0x50, MENU_SCROLL=0x6C, MENU_SCROLLBAR=0x88, MENU_SUBOBJ=0x90 };
    u32 menu=ctx->gpr[3],sp=port_frame_enter(ctx,0x10);
    if(g_u32(ctx,menu+MENU_SCROLLBAR)){
        /* Range min = 0, max = height - margin (a larger margin with a sub-object). */
        g_w32(ctx,sp+STK_RANGE_MIN,g_u32(ctx,CP_SCROLL_MIN));
        f64 limit=(f32)(g_f32(ctx,menu+MENU_HEIGHT)-g_f32(ctx,CP_SCROLL_MARGIN));
        store_f32_15(ctx,sp+STK_RANGE_MAX,limit);
        if(g_u32(ctx,menu+MENU_SUBOBJ))store_f32_15(ctx,sp+STK_RANGE_MAX,(f32)(limit-g_f32(ctx,CP_SCROLL_MARGIN_SUB)));
        guest_call(ctx,PSO3_Float_ClampGap,g_u32(ctx,menu+MENU_SCROLLBAR),menu+MENU_SCROLL,sp+STK_RANGE_MIN);
    }
    port_frame_leave(ctx,0x10);
}

/** 800D1540 PSO3_Object_CheckAndSetFlag (27 instructions).
 * r3 = status flags. When both the toggled and current flags pass the 0x18 test, sets the
 * timer to 150 and returns 1, else 0. */
void port_Object_CheckAndSetFlag(CPUState* ctx){
    u32 flags=ctx->gpr[3];
    u32 toggled=guest_call(ctx,PSO3_Object_ToggleFlag8);
    if(guest_call(ctx,PSO3_Flags_TestBits18,flags,toggled)&&guest_call(ctx,PSO3_Flags_TestBits18,flags,g_u32(ctx,flags+8))){
        guest_call(ctx,PSO3_Object_Set4F,flags,150);ctx->gpr[3]=1;
    }else ctx->gpr[3]=0;
}

/** 800D14D8 PSO3_TObjPlayer_UpdateFacingVector (26 instructions).
 * r3 = player. Recomputes the facing vector from the angle (+0x60), refreshes the action
 * palette and entity list, then the status flag. No result. */
void port_TObjPlayer_UpdateFacingVector(CPUState* ctx){
    enum { PLAYER_ANGLE=0x60, PLAYER_FACE_X=0x400, PLAYER_FACE_Y=0x404, PLAYER_FACE_Z=0x408, PLAYER_ENTITIES=0x424, PLAYER_STATUS=0x360 };
    u32 player=ctx->gpr[3];
    /* Facing vector = (sin angle, 0.0, cos angle). */
    guest_call(ctx,PSO3_Nj_Sin_80384780,g_u32(ctx,player+PLAYER_ANGLE));
    store_f32_15(ctx,player+PLAYER_FACE_X,ctx->fpr[1]);
    g_w32(ctx,player+PLAYER_FACE_Y,g_u32(ctx,GUEST_R2-0x69B8));   /* f32 0.0 */
    guest_call(ctx,PSO3_Nj_Cos_8038479C,g_u32(ctx,player+PLAYER_ANGLE));
    store_f32_15(ctx,player+PLAYER_FACE_Z,ctx->fpr[1]);
    guest_call(ctx,PSO3_TPlyPKEditor_ActionPalette_InitThunk,player);
    if(g_u32(ctx,player+PLAYER_ENTITIES))guest_call(ctx,PSO3_List_InitFourEntities,g_u32(ctx,player+PLAYER_ENTITIES));
    guest_call(ctx,PSO3_Object_CheckAndSetFlag,player+PLAYER_STATUS);
}

/** 801BA0DC PSO3_TChoiceMenu_Render (28 instructions).
 * No arguments: draws the choice line control with fog off, swapping the particle colors
 * and preserving the render flags. */
void port_TChoiceMenu_Render(CPUState* ctx){
    const u32 COLOR_A=G_GAME_RSTATE_BASE,COLOR_B=G_NJ_ENV_VALUE,COPY=PSO3_TParticleCtrl_CopyRgba_80035654;
    if(!guest_call(ctx,PSO3_TAdDrawLineCtrl_GetInstance))return;
    guest_call(ctx,PSO3_Fog_Disable_800FB938);
    guest_call(ctx,PSO3_Gx_ResetFullScreenView_8001E7A8);
    g_w32(ctx,G_GAME_SAVED_RENDER_MODE,g_u32(ctx,G_NJ_RENDER_MODE));
    guest_call(ctx,COPY,COLOR_A,COLOR_B);
    guest_call(ctx,COPY,COLOR_B,COLOR_A);
    g_w32(ctx,G_NJ_RENDER_MODE,g_u32(ctx,G_GAME_SAVED_RENDER_MODE));
    guest_call(ctx,PSO3_Gx_ApplyScreenShift_8001E674);
    guest_call(ctx,PSO3_Fog_Enable_800FB95C);
}

/** 800C3AA4 PSO3_TObjAreaWarp_CanActivate (28 instructions).
 * r3 = area warp. In the flagged mode, blocks while any player has flag 0x100; otherwise
 * defers to the map warp check. Returns 0/1. */
void port_TObjAreaWarp_CanActivate(CPUState* ctx){
    u32 warp=ctx->gpr[3];
    if(guest_call(ctx,PSO3_Mode_StubbedModeFlag)==1){
        for(u32 slot=0;slot<4;slot++)
            if(guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,slot)&&guest_call(ctx,PSO3_TObj_HasFlag334_100)){ctx->gpr[3]=0;return;}
    }
    guest_call(ctx,PSO3_TObjMapWarp_CanActivate,warp);
}
