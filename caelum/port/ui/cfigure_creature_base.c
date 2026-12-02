/* Batch16: shared PAL figure visuals, paths, motion loading and windows. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
enum { FIGURE_VTABLE=0x18, FIGURE_EQUIP=0x1AC, FIGURE_PATH=0x21C,
       FIGURE_PATH_COUNT=0x41C, PATH_RECORD_SIZE=0x10 };
/* Pool offsets below r2 (GUEST_R2 - x); values read with tools/port_peek.py. */
enum {
    POOL_F32_0_FOG = 0x7630,        /* f32 0.0 */
    POOL_F32_128_FOG = 0x7620,      /* f32 128.0: the fog angle wraps at this turn */
    POOL_F32_1_MOTION = 0x4408,     /* f32 1.0: initial default-scale factor */
    POOL_F32_0_NODE = 0x69B8,       /* f32 0.0: origin of a node */
    POOL_GAUGE_DEPTH_NUM = 0x5A50,  /* f32 -1.0 */
    POOL_GAUGE_DEPTH_ADD = 0x5A4C,  /* f32 0.0598 */
    POOL_GAUGE_BORDER_X = 0x5A48,   /* f32 231.0 */
    POOL_GAUGE_BORDER_Y = 0x5A44,   /* f32 53.0 */
    POOL_GAUGE_UV_SCALE = 0x5A40    /* f32 0.00390625 (1/256): pixels to texture units */
};
/* Field offsets of the objects handled below. */
enum {
    FIGURE_MODEL = 0x100,           /* -> the figure's model; zero = nothing to sync */
    FIGURE_EQUIP_DIRTY = 0x1D8,     /* cleared while equipment is re-synced */
    FIGURE_PARTICLE_TABLE = 0x130,  /* -> s32[11] particle effect ids */
    FIGURE_PARTICLES = 0x134,       /* u32[11]: live particle objects per slot */
    FIGURE_POS = 0x174,             /* vec3 position */
    FIGURE_ANGLES = 0x184,          /* vec3 angles */
    FIGURE_MOTION_OFFSET = 0x120,   /* frame offset added to the motion length */
    FIGURE_MOTION_SPEED = 0x1F8,    /* f32 speed (absolute value used) */
    FIGURE_MOTION_RATE = 0x200,     /* f32 divisor of the duration */
    FIGURE_MOTION_UNITS = 0x206,    /* u16 raw duration */
    FIGURE_OWNER_SLOT = 0x538,      /* player slot that owns the humanoid figure */
    FIGURE_OWNER_OBJ = 0x14,        /* -> owning player object */
    CARDREC_FLAGS = 0x24,           /* card data: flags, bit 2 = hidden */
    WARP_WINDOW = 0xB0,             /* -> confirm window */
    WARP_PLAYER_SLOT = 0xB8,        /* u16 player slot using the warp */
    WARP_PLAYER_LOCK = 0x550,       /* player: movement-lock flags */
    PARTICLE_SLOT_COUNT = 11
};
/* Guest addresses used below (the literal spelled by the name). */
#define MENU_LIGHT_DIRECTION G_MENU_LIGHT_DIRECTION    /* f32[3] default menu light vector (zeros) */
#define MENU_LIGHT_COLOR G_MENU_LIGHT_COLOR        /* f32[3] second default light vector (0, 0, -100.0) */
#define SCENE_DEFINITION_TABLE G_TABLE_SCENE_HANDLERS  /* u32[sub mode]: -> per-sub-mode entry definitions (16 bytes each) */
/* TFogCtrl: -> fog entries (same names and values as sys/scene_55.c and render/camera.c). */
enum { FOG_ENTRIES=0x174,
       FOGENTRY_SPEED=0x18, FOGENTRY_WOBBLE1=0x20, FOGENTRY_WOBBLE2=0x28, FOGENTRY_PHASE3=0x3E, FOGENTRY_FIELD_44=0x44 };
/* TObjPlayer: state flag bits (name as in ui/se.c). */
enum { PLAYER_STATE_FLAGS=0x4AC };
/* Stack slots (sp + x) of the functions below. */
enum {
    STK_BOARD_POSE = 8, STK_BOARD_POSE_Y = 9, STK_BOARD_POSE_DIR = 0xA,   /* four-byte start pose */
    STK_SINE_HI = 8, STK_SINE_LO = 0xC, STK_SINE_AMPLITUDE = 0x10,        /* double 2^52 trick, then s32 amplitude */
    STK_GAUGE_RECT = 8,                                                   /* 8 floats: x,y,x2,y2,u,v,u2,v2 */
    STK_MOTION_SCALE = 8, STK_MOTION_UNITS_HI = 0x10, STK_MOTION_UNITS_LO = 0x14,
    STK_MOTION_FRAMES = 0x18,
    STK_NODE_ORIGIN = 8,                                                  /* vec3 zero origin */
    STK_LIGHT_COLOR = 8, STK_LIGHT_DIRECTION = 0x14                       /* vec3 each */
};
static void set_fpr(CPUState* ctx,unsigned reg,double value){ctx->fpr[reg]=value;ctx->ps1[reg]=value;}
static void float_store16(CPUState* ctx,u32 at,float value){g_w32(ctx,at,lf_f32bits(value));}
static double read_f64(CPUState* ctx,u32 at){return lf_f64(((u64)g_u32(ctx,at)<<32)|g_u32(ctx,at+4));}
static void truncate_store16(CPUState* ctx,double value,double previous,u32 at){
    u64 bits=lf_f64bits(previous);
    ppc_fctiw(ctx,value,true,&bits);
    g_w32(ctx,at,(u32)(bits>>32));g_w32(ctx,at+4,(u32)bits);
}
static u32 figure_method16(CPUState* ctx,u32 figure,u32 slot){return g_u32(ctx,g_u32(ctx,figure+FIGURE_VTABLE)+slot);}

/** 80297050 PSO3_TCAeFrmNext_Update (71 instructions).
 * r3=Next frame. Advance timers and highlight according to player actions and ready flags. */
void port_TCAeFrmNext_Update(CPUState* ctx){
    enum { FRAME_DELAY=0xD8, FRAME_TICKS=0xDC };
    /* Run the base frame update, count one more tick and count down the delay if one is pending. */
    u32 frame=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Update_8021DAD0,frame);
    g_w32(ctx,frame+FRAME_TICKS,g_u32(ctx,frame+FRAME_TICKS)+1);
    u32 delay=g_u32(ctx,frame+FRAME_DELAY);if(delay)g_w32(ctx,frame+FRAME_DELAY,delay-1);
    int acting=0,ready=0;
    /* Over the four players: is anyone in an action state 7..10, is anyone's ready flag (0x10) set? */
    for(u32 player=0;player<4;player++){
        u32 owner=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,frame);
        s32 action=(s32)guest_call(ctx,PSO3_Object_GetAt5e08_801E06D0,owner,player);
        if(action>=7&&action<=10)acting=1;
        owner=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,frame);
        if(guest_call(ctx,PSO3_GetU32At5de4Indexed_8021AE48,owner,player)&0x10)ready=1;
    }
    /* Highlight rule depends on the rect's s16 at +4: when it is >= 4 the frame lights unless acting and ready
     * are both set, otherwise it follows 'acting' alone. */
    u32 rect=guest_call(ctx,PSO3_TCAeFrm_GetRectPtr_802132E4,frame);
    guest_call(ctx,PSO3_TCAeFrm_SetHighlight,frame,g_s16(ctx,rect+4)>=4?!(acting&&ready):acting,0);
}

/** 8020BAA4 PSO3_TCFigureCreatureBase_SyncEquipVisuals (65 instructions).
 * r3=figure,r4=new equipment. Rebuild changed slots in order and cache their IDs/variants. */
void port_TCFigureCreatureBase_SyncEquipVisuals(CPUState* ctx){
    u32 figure=ctx->gpr[3],equipment=ctx->gpr[4];
    /* Nothing to do without a model. */
    if(!g_u32(ctx,figure+FIGURE_MODEL))return;
    g_w32(ctx,figure+FIGURE_EQUIP_DIRTY,0);
    /* Compare each of the five slots (id, then variant) with the cached copy; skip unchanged ones. */
    for(u32 slot=0;slot<5;slot++){
        u32 id=guest_call(ctx,PSO3_Object_GetAtIndex0,equipment,slot);
        if(guest_call(ctx,PSO3_Object_GetAtIndex0,figure+FIGURE_EQUIP,slot)==id){
            u32 variant=guest_call(ctx,PSO3_Object_GetAt14,equipment,slot);
            if(guest_call(ctx,PSO3_Object_GetAt14,figure+FIGURE_EQUIP,slot)==variant)continue;
        }
        u32 variant=guest_call(ctx,PSO3_Object_GetAt14,equipment,slot);
        id=guest_call(ctx,PSO3_Object_GetAtIndex0,equipment,slot);
        guest_call(ctx,figure_method16(ctx,figure,0x84),figure,slot,id,variant);
        variant=guest_call(ctx,PSO3_Object_GetAt14,equipment,slot);
        id=guest_call(ctx,PSO3_Object_GetAtIndex0,equipment,slot);
        guest_call(ctx,PSO3_TCFigureCreatureBase_EquipVisual_SetSlot,figure+FIGURE_EQUIP,slot,id,variant);
    }
}

/** 8020B9B8 PSO3_TCFigureCreatureBase_CallVf88ForEquipSlots (59 instructions).
 * r3=figure,r4=query,r5=extra record,r6=include hidden. Query base/slots7..14 and optional extra.
 * Return the last virtual result when extra exists, otherwise zero. */
void port_TCFigureCreatureBase_CallVf88ForEquipSlots(CPUState* ctx){
    u32 figure=ctx->gpr[3],query=ctx->gpr[4],extra=ctx->gpr[5],include_hidden=ctx->gpr[6];
    for(u32 index=0;index<9;index++){
        u32 slot=index?index+6:0;
        u32 card=guest_call(ctx,PSO3_TCFigureCreatureBase_GetSlotCardData,figure,slot);
        if(card&&(include_hidden||(g_u32(ctx,card+CARDREC_FLAGS)&2)==0))
            guest_call(ctx,figure_method16(ctx,figure,0x88),figure,query,card);
    }
    ctx->gpr[3]=extra?guest_call(ctx,figure_method16(ctx,figure,0x88),figure,query,extra):0;
}

/** 802102F0 PSO3_TCFigureCreatureBase_MovePath_GetLastWalk (45 instructions).
 * r3=figure,r4=optional output. Return whether the path starts with a walk; copy its
 * last contiguous walk record. Original keeps index0 if the entire path is walks. */
void port_TCFigureCreatureBase_MovePath_GetLastWalk(CPUState* ctx){
    u32 figure=ctx->gpr[3],output=ctx->gpr[4],count=g_u32(ctx,figure+FIGURE_PATH_COUNT);
    u32 kind=g_u32(ctx,figure+FIGURE_PATH)&0xFFFF;
    if(!count||(kind!=1&&kind!=2)){ctx->gpr[3]=0;return;}
    if(output){
        u32 last=0;
        for(s32 i=0;i<(s32)count;i++){
            kind=g_u32(ctx,figure+FIGURE_PATH+(u32)i*PATH_RECORD_SIZE)&0xFFFF;
            if(kind!=1&&kind!=2){last=(u32)i-1;break;}
        }
        guest_call(ctx,PSO3_Record_CopyWordsFloats,output,figure+FIGURE_PATH+last*PATH_RECORD_SIZE);
    }
    ctx->gpr[3]=1;
}

/** 80165930 PSO3_TWindowKeyBoardBase_Render (32 instructions).
 * r3=keyboard window. Render the visible panel and input line; drawing has GX side effects. */
void port_TWindowKeyBoardBase_Render(CPUState* ctx){
    enum { KEYBOARD_FLAGS=0x66, KEYBOARD_FLAG_PANEL=2 };   /* u16 window flags; bit 1 = draw the panel */
    /* Skip when flag 8 is set, or when the window is neither visible nor showing its panel. */
    u32 window=ctx->gpr[3];if(guest_call(ctx,PSO3_TWindowKeyBoardBase_GetFlag8,window))return;
    if(!guest_call(ctx,PSO3_Object_CheckFields,window)&&!(g_u16(ctx,window+KEYBOARD_FLAGS)&KEYBOARD_FLAG_PANEL))return;
    /* Build the draw parameters, draw the panel if enabled, then always the input line. */
    u32 params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,window);
    if(g_u16(ctx,window+KEYBOARD_FLAGS)&KEYBOARD_FLAG_PANEL)guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,window,params);
    guest_call(ctx,PSO3_TWindowKeyBoardBase_DrawInputLine,window,params);
}

/** 80125518 PSO3_Scene_GetSubModeDerived (64 instructions).
 * r3=scene. Activate nearby tracked scene entries, linking their spawned objects.
 * Entry count is reread after callbacks; no result. */
void port_Scene_GetSubModeDerived(CPUState* ctx){
    enum { TRACK_FLAGS=2, TRACK_OBJECT=0x40, TRACK_STRIDE=0x44,
           TRACK_ID_A=4, TRACK_ID_B=8, TRACK_VALUE=0xC, TRACK_POS=0x10,   /* entry fields */
           TRACK_FLAG_ACTIVE=2, TRACK_FLAG_FAILED=8,                      /* flag bits (0xA = either: skip) */
           DEF_STRIDE=16, DEF_RADIUS=8,                                   /* definition record: f32 radius at +8 */
           OBJ_TRACK_VALUE=0x28, OBJ_TRACK_ENTRY=0x80 };                  /* spawned object back-links */
    u32 scene=ctx->gpr[3],sub=guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);
    u32 definitions=g_u32(ctx,SCENE_DEFINITION_TABLE+sub*4);if(!definitions)return;
    /* Entry array base and count live in small-data globals (r13-0x5244 / r13-0x5240). */
    u32 entry=g_u32(ctx,G_SD_DOORREC_BUFFER);
    for(s32 i=0;i<g_s32(ctx,G_SD_DOORREC_COUNT);i++,entry+=TRACK_STRIDE){
        /* Skip unused entries (id -1) and ones already active or failed. */
        s32 id=g_s16(ctx,entry);u32 flags=(u32)g_s16(ctx,entry+TRACK_FLAGS);
        if(id==-1||(flags&0xA))continue;
        /* Is a tracked player within the definition's radius (passed in f1) of the entry position? */
        set_fpr(ctx,1,g_f32(ctx,definitions+(u32)id*DEF_STRIDE+DEF_RADIUS));
        if(guest_call(ctx,PSO3_Field_FindNearestTrackedPlayer,scene,entry+TRACK_POS)!=1)continue;
        /* Activate: clear both ids, spawn the object; link both ways on success, mark failed otherwise. */
        g_w16(ctx,entry+TRACK_ID_B,0xFFFF);g_w16(ctx,entry+TRACK_ID_A,0xFFFF);
        u32 object=guest_call(ctx,PSO3_Scene_GetCurrentSub_Thunk9,scene,entry);
        if(object){
            g_w32(ctx,entry+TRACK_OBJECT,object);g_w16(ctx,object+OBJ_TRACK_VALUE,g_s16(ctx,entry+TRACK_VALUE));
            g_w32(ctx,object+OBJ_TRACK_ENTRY,entry);g_w16(ctx,entry+TRACK_FLAGS,g_s16(ctx,entry+TRACK_FLAGS)|TRACK_FLAG_ACTIVE);
        }else{
            g_w32(ctx,entry+TRACK_OBJECT,0);g_w16(ctx,entry+TRACK_FLAGS,g_s16(ctx,entry+TRACK_FLAGS)|TRACK_FLAG_FAILED);
        }
    }
}

/** 8004ED70 PSO3_TFogCtrl_IsEntryAnimated (57 instructions).
 * r3=fog controller,r4=entry. Test active animation and advance/wrap its angle if enabled.
 * The two original rounding calls are retained even though their results are unused. */
void port_TFogCtrl_IsEntryAnimated(CPUState* ctx){
    u32 entry=g_u32(ctx,ctx->gpr[3]+FOG_ENTRIES+ctx->gpr[4]*4),flags=g_u32(ctx,entry);
    float zero=g_f32(ctx,GUEST_R2-POOL_F32_0_FOG);
    if(flags&2){ctx->gpr[3]=g_f32(ctx,entry+FOGENTRY_WOBBLE1)!=zero||g_f32(ctx,entry+FOGENTRY_WOBBLE2)!=zero||g_u8(ctx,entry+FOGENTRY_PHASE3)!=0;return;}
    if(!(flags&4)){ctx->gpr[3]=0;return;}
    float angle=g_f32(ctx,entry+FOGENTRY_FIELD_44);set_fpr(ctx,1,angle);guest_call(ctx,PSO3_Float_Round3);
    angle=(float)(angle+g_f32(ctx,entry+FOGENTRY_SPEED));set_fpr(ctx,1,angle);guest_call(ctx,PSO3_Float_Round3);
    float turn=g_f32(ctx,GUEST_R2-POOL_F32_128_FOG);
    /* bge after unordered compare also takes the branch for NaN. */
    if(angle<zero)angle=(float)(angle+turn);else if(angle>=turn)angle=(float)(angle-turn);
    float_store16(ctx,entry+FOGENTRY_FIELD_44,angle);ctx->gpr[3]=1;
}

/** 80272BC0 PSO3_Board_GetPlayerStartPose (70 instructions).
 * r3=board,r4=player,r5=optional four-byte pose,r6=optional edge extent. Return success.
 * Preserve the fourth pose byte, which the original leaves untouched in its guest frame. */
void port_Board_GetPlayerStartPose(CPUState* ctx){
    enum { BOARD_MAP=0x6C,                                      /* board: -> map data, zero = none */
           MAP_WIDTH=0, MAP_HEIGHT=2, MAP_START_DIRS=0x116 };   /* map: s16 sizes, u16 four 4-bit start directions */
    u32 board=ctx->gpr[3],player=ctx->gpr[4],output=ctx->gpr[5],extent_out=ctx->gpr[6];
    /* Fail when there is no map or the player index is outside 0..3. */
    u32 map=g_u32(ctx,board+BOARD_MAP);if(!map||(s32)player<0||(s32)player>=4){ctx->gpr[3]=0;return;}
    /* The player's start direction is its nibble of the map's direction word. */
    u32 sp=port_frame_enter(ctx,0x20),direction=(g_u16(ctx,map+MAP_START_DIRS)>>(player*4))&15;
    s32 extent;g_w8(ctx,sp+STK_BOARD_POSE_DIR,direction);
    /* Pose = (x,y) start cell on the matching map edge; extent = that edge's length minus 3. */
    switch(direction){
    case 0:g_w8(ctx,sp+STK_BOARD_POSE,1);g_w8(ctx,sp+STK_BOARD_POSE_Y,0);extent=g_s16(ctx,map+MAP_WIDTH)-3;break;
    case 2:g_w8(ctx,sp+STK_BOARD_POSE_Y,0);g_w8(ctx,sp+STK_BOARD_POSE,g_s16(ctx,map+MAP_WIDTH)-2);extent=g_s16(ctx,map+MAP_WIDTH)-3;break;
    case 3:g_w8(ctx,sp+STK_BOARD_POSE,0);g_w8(ctx,sp+STK_BOARD_POSE_Y,g_s16(ctx,map+MAP_HEIGHT)-2);extent=g_s16(ctx,map+MAP_HEIGHT)-3;break;
    default:g_w8(ctx,sp+STK_BOARD_POSE,0);g_w8(ctx,sp+STK_BOARD_POSE_Y,1);extent=g_s16(ctx,g_u32(ctx,board+BOARD_MAP)+MAP_HEIGHT)-3;break;
    }
    /* Hand the pose and extent back through the optional outputs. */
    if(output)guest_call(ctx,PSO3_Copy4Bytes_8022F170,output,sp+STK_BOARD_POSE);
    if(extent_out)g_w32(ctx,extent_out,(u32)extent);
    ctx->gpr[3]=1;port_frame_leave(ctx,0x20);
}

/** 8021AB40 PSO3_StageComp_ChildHost_RenderPass2 (27 instructions).
 * r3=stage host. Draw child layers in original order, subject to the global hide flag. */
void port_StageComp_ChildHost_RenderPass2(CPUState* ctx){
    enum { HOST_BASE_LAYER=0x66D0 };   /* first child; the six others are listed in 'layers' */
    /* The base layer always draws; the rest only while the global hide flag (r13-0x44B0) is zero. */
    u32 host=ctx->gpr[3];guest_call(ctx,PSO3_TObject_RenderChildrenPass2_801346F0,g_u32(ctx,host+HOST_BASE_LAYER));
    if(g_u32(ctx,G_HOST_HIDE_CHILDREN))return;
    const u32 layers[]={0x66D4,0x66E4,0x66E8,0x66D8,0x66DC,0x66E0};
    for(unsigned i=0;i<6;i++)guest_call(ctx,PSO3_TObject_RenderChildrenPass2_801346F0,g_u32(ctx,host+layers[i]));
}

/** 8005A330 PSO3_Obj_UpdateSineMotionAlt3_Thunk (33 instructions).
 * r3=motion object,r4=phase. Reset its sequence pointers and derive the integer amplitude. */
void port_Obj_UpdateSineMotionAlt3_Thunk(CPUState* ctx){
    enum { SINE_STEP=0x88, SINE_SEQ_CURSOR=0x8C, SINE_SEQ_END=0x90, SINE_AMPLITUDE=0x94,   /* f32 amplitude factor */
           SINE_SEQUENCE=0x20,   /* -> sequence record: s32 scale at +0, pointer at +0x10 */
           SINE_TARGET=0x1C, SINE_INLINE_DATA=0x24,
           SEQ_CURSOR_START=0x10 };   /* sequence record: -> first key (the cursor start) */
    u32 object=ctx->gpr[3],phase=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    /* Reset the step counter and point the cursor/end at the sequence data. */
    g_w32(ctx,object+SINE_STEP,0);g_w32(ctx,sp+STK_SINE_HI,0x43300000);
    g_w32(ctx,object+SINE_SEQ_CURSOR,g_u32(ctx,g_u32(ctx,object+SINE_SEQUENCE)+SEQ_CURSOR_START));g_w32(ctx,object+SINE_SEQ_END,object+SINE_INLINE_DATA);
    /* int->float via the 2^52 bias trick (G_GAME_MAGIC_S32_J), then scale it by the amplitude factor. */
    s32 scale=g_s32(ctx,g_u32(ctx,object+SINE_SEQUENCE));g_w32(ctx,sp+STK_SINE_LO,(u32)scale^0x80000000);
    float scalar=(float)(read_f64(ctx,sp+STK_SINE_HI)-read_f64(ctx,G_GAME_MAGIC_S32_J));
    float amplitude=(float)(scalar*g_f32(ctx,object+SINE_AMPLITUDE));
    /* Truncate to an integer in the stack slot (low word at +0x14) and pass it to the real update. */
    truncate_store16(ctx,amplitude,amplitude,sp+STK_SINE_AMPLITUDE);
    guest_call(ctx,PSO3_Obj_UpdateSineMotionAlt3,object,g_u32(ctx,object+SINE_TARGET),phase,g_u32(ctx,sp+STK_SINE_AMPLITUDE+4));
    port_frame_leave(ctx,0x20);
}

/** 802530A0 PSO3_Figure_QueryFlagByState (53 instructions).
 * r3=figure. Return the selected live record's flag (bit1 at +B4), or zero. */
void port_Figure_QueryFlagByState(CPUState* ctx){
    u32 figure=ctx->gpr[3],state=g_u32(ctx,figure+0x20),record=0;
    if(state==1)record=g_u32(ctx,figure+0xA4);else if(state==2||state==3)record=g_u32(ctx,figure+0xB4);
    ctx->gpr[3]=record&&guest_call(ctx,PSO3_Object_GetB4Bit0,record)!=0;
}

/** 80209E64 PSO3_CFigure_GetSpeechSubject (32 instructions).
 * r3=figure,r4=optional player output. Return 2 for owner,1 for teammate,0 if none. */
void port_CFigure_GetSpeechSubject(CPUState* ctx){
    u32 figure=ctx->gpr[3],out=ctx->gpr[4],kind=0;u32 subject;
    if(guest_call(ctx,PSO3_CFigure_IsOwnPlayerEligible,figure)){
        subject=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,figure,0xFFFFFFFF);subject=guest_call(ctx,PSO3_CardSlot_GetSubD8_80144FA0,subject);
        subject=(u32)g_s8(ctx,subject);kind=2;
    }else{subject=guest_call(ctx,PSO3_CFigure_FindEligibleTeammate,figure);if((s32)subject>=0)kind=1;}
    if(out)g_w32(ctx,out,subject);ctx->gpr[3]=kind;
}

/** 802F98C8 PSO3_LayoutElem_SetDrawCallback_Thunk13 (36 instructions).
 * r3=layout,r4=element,r5=data,r6=kind. Install the matching tactical draw callback. */
void port_LayoutElem_SetDrawCallback_Thunk13(CPUState* ctx){
    u32 layout=ctx->gpr[3],element=ctx->gpr[4],data=ctx->gpr[5],kind=ctx->gpr[6];
    u32 callback=kind==1?PSO3_CardInfo_DrawAbilityScrollList_ThunkC:kind==2?PSO3_CardInfo_DrawAbilityScrollList_ThunkB:kind==3?PSO3_CardInfo_DrawAbilityScrollList_ThunkA:PSO3_CardInfo_DrawAbilityScrollList_ThunkD;
    guest_call(ctx,PSO3_LayoutElem_SetDrawCallback_8024EF14,layout,element,callback,data);
}

/** 8001E938 PSO3_TObjPlayer_GetLocalPlayerSaveSlot (30 instructions).
 * No arguments. Return the active local player's save/matrix slot for single/split-screen modes. */
void port_TObjPlayer_GetLocalPlayerSaveSlot(CPUState* ctx){
    if(!guest_call(ctx,PSO3_SplitScreen_IsActive_800C64F0)){ctx->gpr[3]=G_GAME_VIEW_MATRIX;return;}
    u32 flags=guest_call(ctx,PSO3_Obj_Get1C_8001E930,G_GAME_SPECIALCAM_OBJ),index;
    if(flags&1)index=guest_call(ctx,PSO3_GetGlobal7A98)-1;else index=guest_call(ctx,PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);
    ctx->gpr[3]=G_GAME_PLAYER_VIEWS+index*0x30;
}

/** 8020D63C PSO3_TCFigureCreatureBase_GetMotionFrameCount (48 instructions).
 * r3=figure. Return converted motion duration plus its frame offset and one. */
void port_TCFigureCreatureBase_GetMotionFrameCount(CPUState* ctx){
    u32 figure=ctx->gpr[3],sp=port_frame_enter(ctx,0x40);
    /* Raw duration units -> float through the 2^52 bias trick (G_GAME_MAGIC_U32_F). */
    g_w32(ctx,sp+STK_MOTION_UNITS_LO,g_u16(ctx,figure+FIGURE_MOTION_UNITS));g_w32(ctx,sp+STK_MOTION_UNITS_HI,0x43300000);
    float count=(float)(read_f64(ctx,sp+STK_MOTION_UNITS_HI)-read_f64(ctx,G_GAME_MAGIC_U32_F));
    /* Start the scale at 1.0 and let GetDefaultScale overwrite it from the owning card slot. */
    float_store16(ctx,sp+STK_MOTION_SCALE,g_f32(ctx,GUEST_R2-POOL_F32_1_MOTION));
    u32 slot=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,figure,0xFFFFFFFF);guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,slot);
    guest_call(ctx,PSO3_TCFigureCreatureBase_GetDefaultScale,sp+STK_MOTION_SCALE);
    /* duration = scale * |speed| / rate; frames = units + duration, truncated (low word at +0x1C), plus offset and 1. */
    set_fpr(ctx,1,g_f32(ctx,figure+FIGURE_MOTION_SPEED));guest_call(ctx,PSO3_fabsf_80013FE8);
    float duration=(float)(g_f32(ctx,sp+STK_MOTION_SCALE)*(float)ctx->fpr[1]);
    duration=(float)(duration/g_f32(ctx,figure+FIGURE_MOTION_RATE));
    count=(float)(count+duration);truncate_store16(ctx,count,duration,sp+STK_MOTION_FRAMES);
    ctx->gpr[3]=g_u32(ctx,sp+STK_MOTION_FRAMES+4)+g_u32(ctx,figure+FIGURE_MOTION_OFFSET)+1;port_frame_leave(ctx,0x40);
}

/** 80209FA4 PSO3_CFigure_FindEligibleTeammate (52 instructions).
 * r3=figure. Search four player slots in order; return participating teammate index or -1. */
void port_CFigure_FindEligibleTeammate(CPUState* ctx){
    u32 slot=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,ctx->gpr[3],0xFFFFFFFF);slot=guest_call(ctx,PSO3_CardSlot_GetSubD8_80144FA0,slot);
    s32 owner=g_s8(ctx,slot);u32 own=guest_call(ctx,PSO3_Battle_GetPlayerObj_801EC080,(u32)owner);
    if(own)for(u32 i=0;i<4;i++){
        u32 other=guest_call(ctx,PSO3_Battle_GetPlayerObj_801EC080,i);
        if(!guest_call(ctx,PSO3_Battle_IsPlayerActive_801EB9E4,i)||!other||(s32)i==owner)continue;
        u32 team=guest_call(ctx,PSO3_Battle_GetPlayerTeam_801EF394,own,0xFFFFFFFF);
        if(guest_call(ctx,PSO3_Battle_GetPlayerTeam_801EF394,other,0xFFFFFFFF)!=team)continue;
        if(guest_call(ctx,PSO3_Battle_IsPlayerParticipating_801EB3B0,other)){ctx->gpr[3]=i;return;}
    }
    ctx->gpr[3]=0xFFFFFFFF;
}

/** 800D6C10 PSO3_TObjPlayer_GetNodeWorldPos (33 instructions).
 * r3=player,r4=node,r5=output vector. Transform node origin by node and local-player matrices. */
void port_TObjPlayer_GetNodeWorldPos(CPUState* ctx){
    u32 player=ctx->gpr[3],node=ctx->gpr[4],out=ctx->gpr[5],sp=port_frame_enter(ctx,0x30);
    float zero=g_f32(ctx,GUEST_R2-POOL_F32_0_NODE);
    /* Zero origin vec3 on the stack; push a matrix, load the node's, pre-multiply by the local player's, transform, pop. */
    float_store16(ctx,sp+STK_NODE_ORIGIN+8,zero);float_store16(ctx,sp+STK_NODE_ORIGIN+4,zero);float_store16(ctx,sp+STK_NODE_ORIGIN,zero);
    guest_call(ctx,PSO3_Nj_PushMatrixFrom_80387E78,0);u32 matrix=guest_call(ctx,PSO3_TObjPlayer_GetEntry30_8005A6E8,player,node);
    guest_call(ctx,PSO3_Nj_SetMatrix_803879A8,0,matrix);matrix=guest_call(ctx,PSO3_TObjPlayer_GetLocalPlayerSaveSlot_8001E938);
    guest_call(ctx,PSO3_Nj_MultiMatrixPre_80387DF0,0,matrix);guest_call(ctx,PSO3_Nj_CalcPoint_80386F90,0,sp+STK_NODE_ORIGIN,out);guest_call(ctx,PSO3_Nj_PopMatrix_80388200);
    port_frame_leave(ctx,0x30);
}

/** 8020BE84 PSO3_TCFigureCreatureBase_SetTevSwapForPlayer (31 instructions).
 * r4=player (-1 selects red channel). Configure TEV table1 and stage0; GX side effects. */
void port_TCFigureCreatureBase_SetTevSwapForPlayer(CPUState* ctx){
    if(ctx->gpr[4]!=0xFFFFFFFF)guest_call(ctx,SDK_GXSetTevSwapModeTable,1,3,1,2,3);
    else guest_call(ctx,SDK_GXSetTevSwapModeTable,1,0,0,0,3);
    guest_call(ctx,SDK_GXSetTevSwapMode,0,1,1);
}

/** 801B08F0 PSO3_TObjPlayer_GetBySlot_Thunk (35 instructions).
 * r3=player records. Return first mapped player with ready bit4, or 0xFFFF. */
void port_TObjPlayer_GetBySlot_Thunk(CPUState* ctx){
    u32 records=ctx->gpr[3];s32 count=(s32)guest_call(ctx,PSO3_Global_Return4C);
    for(s32 i=0;i<count;i++){
        u32 record=guest_call(ctx,PSO3_Object_GetRecord18,records,(u32)i);
        u32 index=guest_call(ctx,PSO3_Object_GetHalf0B,record)&0xFFFF;
        u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,index);
        if(player&&guest_call(ctx,PSO3_Bits32_Test_Thunk6,player+PLAYER_STATE_FLAGS)){
            guest_call(ctx,PSO3_Object_GetHalf0B,record);return;
        }
    }
    ctx->gpr[3]=0xFFFF;
}

/** 8020BD6C PSO3_TCFigureCreatureBase_StartParticleSlot (62 instructions).
 * r3=figure,r4=slot,r5/r6=optional position/angles. Move existing particle or create/parent it. */
void port_TCFigureCreatureBase_StartParticleSlot(CPUState* ctx){
    u32 figure=ctx->gpr[3],slot=ctx->gpr[4],pos=ctx->gpr[5],angles=ctx->gpr[6];
    if((s32)slot<0||(s32)slot>=PARTICLE_SLOT_COUNT)return;
    u32 table=g_u32(ctx,figure+FIGURE_PARTICLE_TABLE);if(!table||g_s32(ctx,table+slot*4)<0)return;
    u32 sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+0x14,figure+FIGURE_POS);
    for(u32 i=0;i<3;i++)g_w32(ctx,sp+8+i*4,g_u32(ctx,figure+FIGURE_ANGLES+i*4));
    if(pos)guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,sp+0x14,pos);
    if(angles)guest_call(ctx,PSO3_Copy12Bytes,sp+8,angles);
    /* Reuse the slot's live particle (move it) or create one and parent it to the figure. */
    u32 particle=g_u32(ctx,figure+FIGURE_PARTICLES+slot*4);
    if(particle)guest_call(ctx,PSO3_TObj_SetPos70,particle,sp+0x14);
    else{
        particle=guest_call(ctx,PSO3_ParticleCtrl_Create,sp+0x14,sp+8,g_u32(ctx,g_u32(ctx,figure+FIGURE_PARTICLE_TABLE)+slot*4),0);
        g_w32(ctx,figure+FIGURE_PARTICLES+slot*4,particle);
        particle=g_u32(ctx,figure+FIGURE_PARTICLES+slot*4);if(particle)guest_call(ctx,PSO3_TObject_SetParent,particle,figure);
    }
    port_frame_leave(ctx,0x30);
}

/** 800D086C PSO3_TObjMotion_FrameCrossed_Thunk (25 instructions).
 * r3=motion,f1/f2=event frames. Return1 for first event,2 for second,0 for neither. */
void port_TObjMotion_FrameCrossed_Thunk(CPUState* ctx){
    u32 motion=ctx->gpr[3];double second=ctx->fpr[2];
    if(guest_call(ctx,PSO3_TObjMotion_FrameCrossed,motion)){ctx->gpr[3]=1;return;}
    set_fpr(ctx,1,second);ctx->gpr[3]=guest_call(ctx,PSO3_TObjMotion_FrameCrossed,motion)?2:0;
}

/** 800C45A8 PSO3_TObjWarpBase_CloseConfirmWindow (26 instructions).
 * r3=warp. Close its prompt, release the player's movement lock, clear owner index. */
void port_TObjWarpBase_CloseConfirmWindow(CPUState* ctx){
    u32 warp=ctx->gpr[3],window=g_u32(ctx,warp+WARP_WINDOW);if(!window)return;
    guest_call(ctx,PSO3_Window_Close,window);g_w32(ctx,warp+WARP_WINDOW,0);
    u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u16(ctx,warp+WARP_PLAYER_SLOT));
    if(player)guest_call(ctx,PSO3_TObjMapWarp_SetFlags8,player+WARP_PLAYER_LOCK,4);
    g_w16(ctx,warp+WARP_PLAYER_SLOT,0xFFFF);
}

/** 8014A24C PSO3_MenuScene_SetCameraAndLight (28 instructions).
 * No arguments. Select menu camera9 and apply the default light direction/color. */
void port_MenuScene_SetCameraAndLight(CPUState* ctx){
    u32 sp=port_frame_enter(ctx,0x20),direction[3],color[3];
    /* Copy the two default vec3 blocks out of the data section, then stage them in the stack frame. */
    for(u32 i=0;i<3;i++)direction[i]=g_u32(ctx,MENU_LIGHT_DIRECTION+i*4);
    for(u32 i=0;i<3;i++)color[i]=g_u32(ctx,MENU_LIGHT_COLOR+i*4);
    for(u32 i=0;i<3;i++)g_w32(ctx,sp+STK_LIGHT_DIRECTION+i*4,direction[i]);
    for(u32 i=0;i<3;i++)g_w32(ctx,sp+STK_LIGHT_COLOR+i*4,color[i]);
    /* Camera mode 9, then apply the light. */
    guest_call(ctx,PSO3_TCameraCtrl_RequestMode,9);guest_call(ctx,PSO3_Light_SetDirAndColor,sp+STK_LIGHT_DIRECTION,sp+STK_LIGHT_COLOR);port_frame_leave(ctx,0x20);
}

/* TWindowStatus fields (named in readability round 3). */
enum {
    GAUGE_PARAMS_COLOR = 0x34,   /* u32 sprite colour passed to Nj_SetSpriteTexAndColor */
    GAUGE_PARAMS_RANGE_START = 0x10,   /* f32 start of the open interval the gauge strip shows in */
    GAUGE_PARAMS_RANGE_SIZE = 0x18,   /* f32 length of the open interval the gauge strip shows in */
};

/** 80174A3C PSO3_TWindowStatus_DrawGauge (71 instructions).
 * r3=status window,r4=draw parameters,r5=gauge size. Build/scale sprite and optional gauge strip. */
void port_TWindowStatus_DrawGauge(CPUState* ctx){
    enum { GAUGE_SCALE=0x58 };   /* window: f32 scale added into the depth divisor */
    u32 window=ctx->gpr[3],params=ctx->gpr[4],size=ctx->gpr[5],sp=port_frame_enter(ctx,0x50);
    /* 2D sprite pass with the window-icon texture list; colour comes from params+0x34. */
    guest_call(ctx,PSO3_Nj_Begin2D_8038D610,1);guest_call(ctx,PSO3_Nj_SetTexList_80388E20,g_u32(ctx,G_GAME_WINICON_TEXLIST));
    guest_call(ctx,PSO3_Nj_SetSpriteTexAndColor_8038D904,3,g_u32(ctx,params+GAUGE_PARAMS_COLOR));
    /* Depth for the sprite quad = -1.0 / (0.0598 + window scale). */
    float depth=(float)(g_f32(ctx,GUEST_R2-POOL_GAUGE_DEPTH_NUM)/(float)(g_f32(ctx,GUEST_R2-POOL_GAUGE_DEPTH_ADD)+g_f32(ctx,window+GAUGE_SCALE)));
    /* Sprite rect (sp+8): position, border-offset corner, then size and corner in texture units. */
    float x=g_f32(ctx,params),y=g_f32(ctx,params+4),width=g_f32(ctx,size),height=g_f32(ctx,size+4);
    float border_x=g_f32(ctx,GUEST_R2-POOL_GAUGE_BORDER_X),border_y=g_f32(ctx,GUEST_R2-POOL_GAUGE_BORDER_Y),uv_scale=g_f32(ctx,GUEST_R2-POOL_GAUGE_UV_SCALE);
    float_store16(ctx,sp+STK_GAUGE_RECT,x);float_store16(ctx,sp+STK_GAUGE_RECT+4,y);
    float_store16(ctx,sp+STK_GAUGE_RECT+8,(float)(border_x+x));float_store16(ctx,sp+STK_GAUGE_RECT+0xC,(float)(border_y+y));
    float_store16(ctx,sp+STK_GAUGE_RECT+0x10,(float)(width*uv_scale));float_store16(ctx,sp+STK_GAUGE_RECT+0x14,(float)(height*uv_scale));
    float_store16(ctx,sp+STK_GAUGE_RECT+0x18,(float)((float)(border_x+width)*uv_scale));
    float_store16(ctx,sp+STK_GAUGE_RECT+0x1C,(float)((float)(border_y+height)*uv_scale));
    guest_call(ctx,PSO3_Window_ScaleRect_801585A0,params,sp+STK_GAUGE_RECT);set_fpr(ctx,1,depth);guest_call(ctx,PSO3_Nj_DrawSpriteQuad_8038D670,sp+STK_GAUGE_RECT);
    guest_call(ctx,PSO3_Nj_End2D_8038D650);
    /* Optional gauge strip over the sprite, drawn with blend/TEV state set up and restored around it. */
    if(guest_call(ctx,PSO3_Float_TestAgainstGlobal,params,params+GAUGE_PARAMS_RANGE_START,params+GAUGE_PARAMS_RANGE_SIZE)){
        guest_call(ctx,PSO3_Nj_SetupBlendTevAndTexture,3);guest_call(ctx,PSO3_TWindowStatus_DrawGaugeStrip,sp+STK_GAUGE_RECT,params);guest_call(ctx,PSO3_Gx_SetBlendAndTevSwap,3);
    }
    port_frame_leave(ctx,0x50);
}

/* TWindowMenu fields (named in readability round 3). */
enum {
    MENU_SECONDARY_CURSOR = 0x7E,   /* s16 secondary cursor entry index (-1 = none) */
};

/** 8016C898 PSO3_TWindowMenu_DrawSecondaryCursor (25 instructions).
 * r3=menu,r4=draw parameters. Draw the secondary cursor if enabled and selectable. */
void port_TWindowMenu_DrawSecondaryCursor(CPUState* ctx){
    u32 menu=ctx->gpr[3],params=ctx->gpr[4];if(g_u32(ctx,G_GAME_FIGURE_TICK)&0x10)return;
    s32 index=g_s16(ctx,menu+MENU_SECONDARY_CURSOR);if(index<0)return;
    u32 entry=guest_call(ctx,PSO3_TWindowBase_GetEntry,menu,(u32)index);
    if(guest_call(ctx,PSO3_TWindowMenu_Entry_IsSelectable,entry))guest_call(ctx,PSO3_TWindowMenu_DrawCursorBar,params,entry,1);
}

/** 802103F4 PSO3_TCFigureCreatureBase_MovePath_GetFirstWalk (25 instructions).
 * r3=figure,r4=optional output. Return whether path starts with a walk and copy it. */
void port_TCFigureCreatureBase_MovePath_GetFirstWalk(CPUState* ctx){
    u32 figure=ctx->gpr[3],out=ctx->gpr[4],kind=g_u32(ctx,figure+FIGURE_PATH)&0xFFFF;
    if(!g_u32(ctx,figure+FIGURE_PATH_COUNT)||(kind!=1&&kind!=2)){ctx->gpr[3]=0;return;}
    if(out)guest_call(ctx,PSO3_Record_CopyWordsFloats,out,figure+FIGURE_PATH);ctx->gpr[3]=1;
}

/** 80195B48 PSO3_PlyMotionData_GetChunk (29 instructions).
 * r3=motion index,r4=output descriptor. Resolve packed data offset/size through original endian readers. */
void port_PlyMotionData_GetChunk(CPUState* ctx){
    u32 index=ctx->gpr[3],out=ctx->gpr[4];
    /* Header base is r13-0x4DFC: its big-endian word gives the table offset; entries are 8 bytes (offset, size). */
    u32 offset=guest_call(ctx,PSO3_ReadBE32_b_Thunk,g_u32(ctx,G_PLYMOTIONDATA_DIR_BUF));
    u32 entry=g_u32(ctx,G_PLYMOTIONDATA_DIR_BUF)+offset+index*8;
    /* Output: data pointer = data base (r13-0x4DF4) + entry offset, then the entry's size. */
    offset=guest_call(ctx,PSO3_ReadBE32_ThunkA,entry);
    guest_call(ctx,PSO3_Object_Set0,out,g_u32(ctx,G_PLYMOTIONDATA_DATA_BASE)+offset);
    u32 size=guest_call(ctx,PSO3_ReadBE32_ThunkB,entry);guest_call(ctx,PSO3_Object_Set4C,out,size);
}

/** 8019578C PSO3_PlyMotionSet_LoadOneMotion (44 instructions).
 * r3=motion set,r4/r5=destination selectors,r6=packed size,r7=ARAM chunk.
 * Allocate aligned temporary data, read/decrypt/decompress it, free it and return decoded size. */
void port_PlyMotionSet_LoadOneMotion(CPUState* ctx){
    enum { MOTIONSET_VTABLE=8, VTABLE_GET_DESTINATION=8, DECOMPRESS_LIMIT=0x4000 };
    u32 set=ctx->gpr[3],selector=ctx->gpr[4],sub=ctx->gpr[5],size=ctx->gpr[6],chunk=ctx->gpr[7];
    /* Temporary buffer rounded up to 32 bytes; fail with 0 when allocation fails. */
    u32 aligned=(size+31)&~31u,buffer=guest_call(ctx,PSO3_OperatorNew_800A5494,aligned);
    if(!buffer){ctx->gpr[3]=0;return;}
    /* Read the ARAM chunk, ask the set's virtual method (vtable slot 8) where the motion goes, decode into it. */
    guest_call(ctx,PSO3_PlyMotionData_ReadChunk,chunk,buffer,aligned);
    u32 destination=guest_call(ctx,g_u32(ctx,g_u32(ctx,set+MOTIONSET_VTABLE)+VTABLE_GET_DESTINATION),set,selector,sub);
    u32 result=guest_call(ctx,PSO3_Blob_DecryptDecompress,buffer,size,destination,DECOMPRESS_LIMIT);
    guest_call(ctx,PSO3_OperatorDelete_800A546C,buffer);ctx->gpr[3]=result;
}

/** 80228060 PSO3_Audio_StopAndDeleteObject (25 instructions).
 * r3=audio object. Begin stopping a streaming handle or mark the ordinary object for deletion. */
void port_Audio_StopAndDeleteObject(CPUState* ctx){
    enum { AUDIO_STOPPING=0x1C, AUDIO_KIND=0x24, AUDIO_KIND_STREAM=1, AUDIO_ADXF_HANDLE=0x2C };
    /* Already stopping: nothing to do. Streams stop their ADXF handle, flag it and bump a global counter (r13-0x446C). */
    u32 object=ctx->gpr[3];if(g_u32(ctx,object+AUDIO_STOPPING))return;
    if(g_u8(ctx,object+AUDIO_KIND)==AUDIO_KIND_STREAM){
        guest_call(ctx,SDK_ADXF_StopNw,g_u32(ctx,object+AUDIO_ADXF_HANDLE));g_w32(ctx,object+AUDIO_STOPPING,1);
        g_w32(ctx,SMALL_DATA(-0x446C),g_u32(ctx,SMALL_DATA(-0x446C))+1);
    /* Any other kind is simply queued for deletion. */
    }else guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,object);
}

/** 80200038 PSO3_TCFigureHumor_CheckEventFrames (31 instructions).
 * r3=humanoid figure,f1/f2=event frames. Check owner player motion when it owns this figure,
 * otherwise check the figure motion. Return the event code from the chosen checker. */
void port_TCFigureHumor_CheckEventFrames(CPUState* ctx){
    u32 figure=ctx->gpr[3];double first=ctx->fpr[1],second=ctx->fpr[2];
    u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,figure+FIGURE_OWNER_SLOT));
    set_fpr(ctx,1,first);set_fpr(ctx,2,second);
    if(player&&g_u32(ctx,figure+FIGURE_OWNER_OBJ)==player)guest_call(ctx,PSO3_TObjMotion_FrameCrossed_Thunk,player);
    else guest_call(ctx,PSO3_TCFigureMotion_CheckEventFrames,figure);
}
