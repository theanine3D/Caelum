/* Batch17: shared PAL figure movement, window lifecycles and stage objects. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
enum { OBJECT_PREV=8, OBJECT_NEXT=0xC, OBJECT_PARENT=0x10, OBJECT_CHILDREN=0x14,
       OBJECT_VTABLE=0x18, FIGURE_PATH=0x21C, FIGURE_PATH_COUNT=0x41C,
       PLAYER_CONTROLLER=0x40C, WINDOW_PARTS=0x24, WINDOW_FLAGS=0x30,
       /* player object (TObjPlayer) */
       PLAYER_INPUT_SUBOBJ=0x550,   /* sub-object giving stick magnitude (float @0x24) and direction (@0x1C) */
       PLAYER_MOTION_REQUEST=0x3BC, /* s16 motion id chosen from keyboard/emote input */
       PLAYER_WALK_DIRECTION=0x3EC, /* direction handed to the walk action */
       /* window object (TWindow) */
       WINDOW_PLAYER=0x20,          /* s16 owning player index */
       WINDOW_PAGE_COUNTER=0x68,    /* page-counter list drawn by the status window */
       WINDOW_DEPTH=0x58,           /* f32 draw depth / priority */
       WINDOW_DST_X=0x34, WINDOW_DST_Y=0x38, WINDOW_DST_H=0x3C, /* target rect (same names as sys/sys_init_61.c) */
       WINDOW_FRAMES_LEFT=0x54,     /* s32 frames until the target is reached */
       WINDOW_TIMER=0x22,           /* u16 open/close timer */
       /* stack slots: movement-path command record built by PushCmd */
       STK_CMD_KIND=8, STK_CMD_VALUE=0xC,
       /* stack slots: model chunk parser in RegisterModel */
       STK_CHUNK_TYPE=8, STK_CHUNK_OFFSET=0xC,
       /* stack slots: fctiw result and double-from-int conversion scratch */
       STK_DOUBLE_HI=8, STK_DOUBLE_LO=0xC };
enum {
    /* figure (TCFigureCreatureBase) */
    FIGURE_PATH_RECORD=16,       /* size of one queued movement-path record */
    FIGURE_PATH_MAX=31,          /* the queue holds at most 31 records */
    /* TCAeFrm frame item colours (same names as render/cardhud.c) */
    FRM_COLOR=0x54, FRM_COLOR_BASE=0x58,
    /* TCAeFrm card slot frame children (same names as battle/battle_event_card_client.c) */
    READYFRM_CHILD_B=0x130, READYFRM_CHILD_A=0x140,
    FIGURE_MARKER_STATE=0x4F8,   /* player-marker state sub-object */
    FIGURE_MARKER_PARTICLE=0x504,/* player-marker particle sub-object */
    PATH_CMD_WALK_A=1, PATH_CMD_WALK_B=2, /* record kinds that make the figure walk */
    FIGURE_VSLOT_ENTER_WALK=0x44,/* vtable slot called with state 4 when a walk starts */
    FIGURE_VSLOT_GET_PLAYER=0x40,/* vtable slot returning the figure's player (0 if none) */
    FIGURE_VSLOT_MARKER=0x9C,    /* vtable slot that draws the player marker */
    FIGURE_VSLOT_FOOTSTEP=0xA0,  /* vtable slot returning the footstep sound id */
    /* player controller virtual methods */
    CTRL_VSLOT_WEAPON_BATTLE=0x50, CTRL_VSLOT_WEAPON_FIELD=0x5C,
    /* stage child host (per-player object sets and card objects) */
    HOST_SET_COUNT=0x5DF4,       /* s32[player]: number of set objects */
    HOST_SET_STATE=0x5E08,       /* u32[player]: selects the descriptor list */
    HOST_SET_SLOTS=0x5E1C,       /* object pointers, 0x104 bytes per player */
    HOST_SET_SLOTS_STRIDE=0x104,
    SET_DESC_STRIDE=0x30,        /* descriptor: [0]=constructor fn, rest copied to the stack */
    SET_MAX_OBJECTS=65,
    STK_SET_RECORD=8, STK_SET_RECORD_PLAYER=0xC, /* record copied from a descriptor; +4 s16 player */
    HOST_CARD_OBJECTS=0x5910,    /* card objects: [owner 0..3][slot 0..31] */
    CARD_OWNER_STRIDE=128, CARD_SLOT_STRIDE=4, CARD_OWNERS=4, CARD_SLOTS=32,
    /* TCAeFrm and stage objects: class vtable pointer */
    CAEFRM_VTABLE=0x88,
    VSLOT_DELETE=8,              /* deleting destructor, arg = delete flag */
    /* TCAeFrm icon frame */
    ICONFRM_ICONS=0xD8, ICONFRM_ICON_STRIDE=0x14, ICONFRM_ICON_COUNT=10,
    /* TCAeLayModeTimer */
    LAYTIMER_COUNTER_A=0xD8, LAYTIMER_COUNTER_B=0xDC,
    CAEFRM_SCALE_A=0x64, CAEFRM_SCALE_B=0x48,
    /* TCAeFrm card slot frame */
    SLOTFRM_STATE=0xD8,          /* embedded card-slot state */
    /* character model request (TChCrLoad) */
    CHCR_STARTED=0x60, CHCR_AGE=0x64, CHCR_AGE_MAX=0x1512,
    /* motion object (TObjMotion) */
    MOTION_PREVIOUS=0xBC, MOTION_CURRENT=0xBA, MOTION_RATE=0xC8, MOTION_ENTRY_ID=0xF4,
    /* motion clip object (same names as ui/ae.c) */
    MOTCLIP_FRAME=0x1C, MOTCLIP_DESC=0x20, MOTDESC_START=0xC, MOTDESC_LENGTH=0x10,
    MOTION_FRAME=0xC0, MOTION_FRAME_COUNT=0xC4,
    MOTION_ENTRY_FLAGS=0xB4,     /* copy of the descriptor flags */
    MOTION_DATA_A=0xE4, MOTION_DATA_B=0xE8, MOTION_INTERP_A=0xEC, MOTION_INTERP_B=0xF0 };
/* Motion descriptor flag: also set motion flag 0x80 (SetMotionFlag80). */
#define MOTION_ENTRY_FLAG_SET80 0x20000000
#define WINDOW_ENTRY_VTABLE G_WINDOW_ENTRY_VTABLE       /* TWindowEntryBase class vtable */
#define SET_DESC_TABLE G_SET_DESC_TABLE            /* per-state lists of player-set descriptors */
#define ICONFRM_VTABLE G_ICONFRM_VTABLE            /* icon frame (TCAeFrm subclass) vtable */
#define LAYTIMER_VTABLE G_LAYTIMER_VTABLE           /* TCAeLayModeTimer vtable */
#define LAYTIMER_NAME G_LAYTIMER_NAME             /* "TCAeLayModeTimer" */
#define ONELINE_VTABLE G_ONELINE_VTABLE            /* TCAeFrmOneLine vtable */
#define ONELINE_NAME G_ONELINE_NAME              /* "TCAeFrmOneLine" */
#define SLOTFRM_VTABLE G_VTABLE_READYFRM            /* card slot frame vtable */
#define CAE_COLOR_WHITE 0x00FFFFFF            /* RGB white, no alpha */
/* Angle conversion: radians * 10430.38 (= 65536 / 2pi) gives 16-bit yaw units. */
#define YAW_UNITS_PER_RADIAN G_YAW_UNITS_PER_RADIAN
/* Constants from the float pool (r2). */
#define PLAYER_WALK_THRESHOLD (GUEST_R2-0x6908)  /* f32 0.1: stick magnitude needed to start walking */
#define WINDOW_DEPTH_STEP (GUEST_R2-0x5B28)      /* f32 -0.3: depth removed when a window closes */
#define GLOBAL_WINDOW_DEPTH G_GLOBAL_WINDOW_DEPTH  /* running global window depth */
#define F32_ZERO_6274 (GUEST_R2-0x6274)          /* f32 0.0 */
#define WINDOW_DEFAULT_DEPTH (GUEST_R2-0x6268)   /* f32 -10000.0: initial draw depth */
#define F32_ZERO_6E08 (GUEST_R2-0x6E08)          /* f32 0.0 */
#define CAEFRM_TIMER_SCALE (GUEST_R2-0x3C90)     /* f32 0.999: layout-mode timer scale */
#define F32_MINUS_1 (GUEST_R2-0x4214)            /* f32 -1.0: default slot display position */
#define F32_ZERO_4260 (GUEST_R2-0x4260)          /* f32 0.0 */
/* Chunk tags: ASCII "NJCM" (model) and "NJTL" (texture list). */
#define NJCM_TAG 0x4E4A434D
#define NJTL_TAG 0x4E4A544C
static u32 virtual_method(CPUState* ctx,u32 object,u32 field,u32 slot){return g_u32(ctx,g_u32(ctx,object+field)+slot);}
static void set_fpr(CPUState* ctx,unsigned reg,double value){ctx->fpr[reg]=value;ctx->ps1[reg]=value;}
static void float_store17(CPUState* ctx,u32 at,float value){g_w32(ctx,at,lf_f32bits(value));}
static double read_f64(CPUState* ctx,u32 at){return lf_f64(((u64)g_u32(ctx,at)<<32)|g_u32(ctx,at+4));}

/** 800E8D20 PSO3_TObjPlayer_GetWeaponMotionKind (28 instructions).
 * r3=player. Return signed weapon-motion kind from the battle/field controller method. */
void port_TObjPlayer_GetWeaponMotionKind(CPUState* ctx){
    /* pick the battle or field controller method, call it, return its signed 16-bit result */
    u32 player=ctx->gpr[3];int battle=guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4)!=0;
    u32 controller=g_u32(ctx,player+PLAYER_CONTROLLER);
    ctx->gpr[3]=(u32)(s32)(s16)guest_call(ctx,virtual_method(ctx,controller,8,battle?CTRL_VSLOT_WEAPON_BATTLE:CTRL_VSLOT_WEAPON_FIELD),controller);
}

/** 800E9394 PSO3_PlayerAct_Idle_Control (74 instructions).
 * r3=player. Process action buttons/emotes, otherwise enter walking when input exceeds threshold. */
void port_PlayerAct_Idle_Control(CPUState* ctx){
    u32 player=ctx->gpr[3];guest_call(ctx,PSO3_Object_GetSubFloat24,player+PLAYER_INPUT_SUBOBJ);double magnitude=ctx->fpr[1];
    u32 direction=guest_call(ctx,PSO3_Object_GetSubField1c,player+PLAYER_INPUT_SUBOBJ);
    if(guest_call(ctx,PSO3_TObjPlayer_HandleActionButtons,player)&&guest_call(ctx,PSO3_TObjPlayer_TestFlag334_30,player))return;
    g_w16(ctx,player+PLAYER_MOTION_REQUEST,guest_call(ctx,PSO3_PlyMotionSet_HandleKeyboardInput,player));
    if(!guest_call(ctx,PSO3_TObjPlayer_IsMinusOne,(u32)g_s16(ctx,player+PLAYER_MOTION_REQUEST))){
        u32 controller=g_u32(ctx,player+PLAYER_CONTROLLER);
        u32 motion=guest_call(ctx,virtual_method(ctx,controller,8,0x10C),controller);
        int special=g_s16(ctx,player+PLAYER_MOTION_REQUEST)==(s32)motion;
        if(!special){
            controller=g_u32(ctx,player+PLAYER_CONTROLLER);
            motion=guest_call(ctx,virtual_method(ctx,controller,8,0x110),controller);
            special=g_s16(ctx,player+PLAYER_MOTION_REQUEST)==(s32)motion;
        }
        guest_call(ctx,PSO3_TObjPlayer_DoAction,player,special?0x18:0x17,5);
    }else if(magnitude>=g_f32(ctx,PLAYER_WALK_THRESHOLD)){
        u32 adjusted=guest_call(ctx,PSO3_TObjPlayer_RandomizeIfStatus10,player,direction);g_w32(ctx,player+PLAYER_WALK_DIRECTION,adjusted);
        guest_call(ctx,PSO3_TObjPlayer_DoAction,player,2,5);
    }
}

/** 802105EC PSO3_TCFigureCreatureBase_MovePath_Push (39 instructions).
 * r3=figure,r4=record. Append if count<31, start walking for the first walk record; return success. */
void port_TCFigureCreatureBase_MovePath_Push(CPUState* ctx){
    u32 figure=ctx->gpr[3],record=ctx->gpr[4],count=g_u32(ctx,figure+FIGURE_PATH_COUNT);
    /* queue full: fail */
    if((s32)count>=FIGURE_PATH_MAX){ctx->gpr[3]=0;return;}
    /* copy the record to the end of the queue and bump the count */
    guest_call(ctx,PSO3_Record_CopyWordsFloats,figure+FIGURE_PATH+count*FIGURE_PATH_RECORD,record);
    g_w32(ctx,figure+FIGURE_PATH_COUNT,g_u32(ctx,figure+FIGURE_PATH_COUNT)+1);
    /* first record in an empty queue that is a walk: tell the figure to start walking */
    if(g_u32(ctx,figure+FIGURE_PATH_COUNT)==1){
        u32 kind=g_u32(ctx,record)&0xFFFF;
        if(kind==PATH_CMD_WALK_A||kind==PATH_CMD_WALK_B)guest_call(ctx,virtual_method(ctx,figure,OBJECT_VTABLE,FIGURE_VSLOT_ENTER_WALK),figure,4);
    }
    ctx->gpr[3]=1;
}

/** 802101E8 PSO3_TCFigureCreatureBase_MovePath_PopN (57 instructions).
 * r3=figure,r4=count. Remove the prefix in order, notifying the transition into a walk command. */
void port_TCFigureCreatureBase_MovePath_PopN(CPUState* ctx){
    u32 figure=ctx->gpr[3],remove=ctx->gpr[4];
    /* nothing queued: done */
    if(!g_u32(ctx,figure+FIGURE_PATH_COUNT))return;
    g_w32(ctx,figure+0x118,0);
    /* never remove more records than are queued */
    u32 count=g_u32(ctx,figure+FIGURE_PATH_COUNT);if((s32)count<(s32)remove)remove=count;
    /* if the head was not a walk but the new head is, notify the figure */
    u32 first=g_u32(ctx,figure+FIGURE_PATH)&0xFFFF;
    if(first!=PATH_CMD_WALK_A&&first!=PATH_CMD_WALK_B){
        u32 next=g_u32(ctx,figure+FIGURE_PATH+remove*FIGURE_PATH_RECORD)&0xFFFF;
        if(next==PATH_CMD_WALK_A||next==PATH_CMD_WALK_B)guest_call(ctx,virtual_method(ctx,figure,OBJECT_VTABLE,FIGURE_VSLOT_ENTER_WALK),figure,4);
    }
    /* shift the remaining records to the front, in order */
    u32 i=0,remaining;
    while((s32)i<(s32)(remaining=g_u32(ctx,figure+FIGURE_PATH_COUNT)-remove)){
        guest_call(ctx,PSO3_Record_CopyWordsFloats,figure+FIGURE_PATH+i*FIGURE_PATH_RECORD,figure+FIGURE_PATH+(i+remove)*FIGURE_PATH_RECORD);i++;
    }
    g_w32(ctx,figure+FIGURE_PATH_COUNT,remaining);
}

/** 8020C664 PSO3_TCFigureCreatureBase_PlayFootstepSE (26 instructions).
 * r3=figure. If its player is present, obtain its footstep sound and play it at its position. */
void port_TCFigureCreatureBase_PlayFootstepSE(CPUState* ctx){
    u32 figure=ctx->gpr[3];
    if(guest_call(ctx,virtual_method(ctx,figure,OBJECT_VTABLE,FIGURE_VSLOT_GET_PLAYER),figure)){
        u32 sound=guest_call(ctx,virtual_method(ctx,figure,OBJECT_VTABLE,FIGURE_VSLOT_FOOTSTEP),figure);
        guest_call(ctx,PSO3_TCFigureCreatureBase_PlaySeAtPos,figure,sound,0);
    }
}

/** 8020C3CC PSO3_TCFigureCreatureBase_UpdatePlayerMarker (55 instructions).
 * r3=figure. Update status particles or delegate its player marker to the figure subclass. */
void port_TCFigureCreatureBase_UpdatePlayerMarker(CPUState* ctx){
    /* no player on this figure: nothing to update */
    u32 figure=ctx->gpr[3],player=guest_call(ctx,virtual_method(ctx,figure,OBJECT_VTABLE,FIGURE_VSLOT_GET_PLAYER),figure);
    if(!player)return;
    /* the marker kind picks a particle effect (1-3) or the subclass marker (0 if state set, 4) */
    s32 kind=(s32)guest_call(ctx,PSO3_TPlyOnCountOver_GetPlayerMarkerKind,figure+FIGURE_MARKER_STATE);
    switch(kind){
    case 1:guest_call(ctx,PSO3_Particle_CreateAtObjViaThunk2,figure+FIGURE_MARKER_PARTICLE);break;
    case 2:guest_call(ctx,PSO3_TObjPlayer_GetPtr24_ThunkA,figure+FIGURE_MARKER_PARTICLE);break;
    case 3:guest_call(ctx,PSO3_TObjPlayer_GetPtr24_ThunkB,figure+FIGURE_MARKER_PARTICLE);break;
    case 0:if(!guest_call(ctx,PSO3_Object_Check4NotMinus1,figure+FIGURE_MARKER_STATE))break; /* fall through */
    case 4:guest_call(ctx,virtual_method(ctx,figure,OBJECT_VTABLE,FIGURE_VSLOT_MARKER),figure,player);break;
    default:break;
    }
}

/** 802104BC PSO3_TCFigureCreatureBase_MovePath_PushCmd (25 instructions).
 * r3=figure,r4=kind,r5=value,r6=flag. Build a guest record and append it, returning success. */
void port_TCFigureCreatureBase_MovePath_PushCmd(CPUState* ctx){
    u32 figure=ctx->gpr[3],kind=ctx->gpr[4],value=ctx->gpr[5],flag=ctx->gpr[6];
    /* build the command record on the stack: [kind | flag bit 31][value] */
    u32 sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_Struct_ClearAndInitFloats2,sp+STK_CMD_KIND);
    g_w32(ctx,sp+STK_CMD_VALUE,value);g_w32(ctx,sp+STK_CMD_KIND,kind|(flag?0x80000000u:0));
    guest_call(ctx,PSO3_TCFigureCreatureBase_MovePath_Push,figure,sp+STK_CMD_KIND);port_frame_leave(ctx,0x30);
}

/** 8001C558 PSO3_Bml_RegisterModel (54 instructions).
 * r3=arena owner,r4=packed length,r5=slot,r6=source. Register NJCM/NJTL chunks; return1.
 * Parser-driven loop requires valid chunk data; do not cold-fuzz arbitrary RAM. */
void port_Bml_RegisterModel(CPUState* ctx){
    enum { MODEL_TABLE=0x430, SLOT_STRIDE=16, SLOT_MODEL=8, SLOT_TEXTURES=0xC };
    u32 owner=ctx->gpr[3],length=ctx->gpr[4],slot=ctx->gpr[5]*SLOT_STRIDE,source=ctx->gpr[6];
    u32 sp=port_frame_enter(ctx,0x30);
    g_w32(ctx,g_u32(ctx,owner+MODEL_TABLE)+slot+SLOT_MODEL,0);
    g_w32(ctx,g_u32(ctx,owner+MODEL_TABLE)+slot+SLOT_TEXTURES,0);g_w32(ctx,sp+STK_CHUNK_OFFSET,0);
    while(g_u32(ctx,sp+STK_CHUNK_OFFSET)<length){
        u32 chunk=guest_call(ctx,PSO3_TBinModel_ParseChunkInArena,owner,source,sp+STK_CHUNK_OFFSET,sp+STK_CHUNK_TYPE),type=g_u32(ctx,sp+STK_CHUNK_TYPE);
        if(type==NJCM_TAG)g_w32(ctx,g_u32(ctx,owner+MODEL_TABLE)+slot+SLOT_MODEL,chunk);
        else if(type==NJTL_TAG)g_w32(ctx,g_u32(ctx,owner+MODEL_TABLE)+slot+SLOT_TEXTURES,chunk);
        else{
            if((s32)type<(s32)NJTL_TAG)ctx->gpr[5]=0x4E4A0000;
            ctx->cr&=~(1u<<25);guest_call(ctx,PSO3_Nop,G_STR_LOAD_BIN_MODEL_SUB_ILLEGAL_FORMAT_PC,type);
        }
    }
    ctx->gpr[3]=1;port_frame_leave(ctx,0x30);
}

/** 80212654 PSO3_TCFigureMotion_CheckEventFrames (25 instructions).
 * r3=motion,f1/f2=event frames. Return1 for first crossing,2 for second,0 for neither. */
void port_TCFigureMotion_CheckEventFrames(CPUState* ctx){
    u32 motion=ctx->gpr[3];double second=ctx->fpr[2];
    if(guest_call(ctx,PSO3_TObjMotion_FrameCrossed,motion)){ctx->gpr[3]=1;return;}
    set_fpr(ctx,1,second);ctx->gpr[3]=guest_call(ctx,PSO3_TObjMotion_FrameCrossed,motion)?2:0;
}

/** 8017CFE0 PSO3_TWindowSubStatusDisp_Render (28 instructions).
 * r3=status window. If a player context exists, draw panel, child parts and page counter. */
void port_TWindowSubStatusDisp_Render(CPUState* ctx){
    u32 window=ctx->gpr[3];if(!guest_call(ctx,PSO3_PlayerBattleCtx_GetIfNotInBattle,(u32)g_s16(ctx,window+WINDOW_PLAYER)))return;
    u32 params=guest_call(ctx,PSO3_TWindow_BuildDrawParams_Thunk,window);guest_call(ctx,PSO3_TWindow_DispatchByFlag80000,window,params);
    guest_call(ctx,PSO3_WinParts_UpdateAll,window,window+WINDOW_PARTS,params);
    guest_call(ctx,PSO3_TWindowList_DrawPageCounter,g_u32(ctx,window+WINDOW_PAGE_COUNTER),params);
}

/** 80172E90 PSO3_Object_TickListTimers (34 instructions).
 * r3=window. Remove its depth increment from the global value and earlier sibling depths. */
void port_Object_TickListTimers(CPUState* ctx){
    u32 window=ctx->gpr[3];if(!g_u32(ctx,window+OBJECT_PARENT)||!guest_call(ctx,PSO3_Global_Test4fb4))return;
    guest_call(ctx,PSO3_Object_GetFloat1c,window);float step=g_f32(ctx,WINDOW_DEPTH_STEP);
    float_store17(ctx,GLOBAL_WINDOW_DEPTH,(float)(g_f32(ctx,GLOBAL_WINDOW_DEPTH)-step));
    float reference=g_f32(ctx,window+WINDOW_DEPTH);
    for(u32 node=g_u32(ctx,g_u32(ctx,window+OBJECT_PARENT)+OBJECT_CHILDREN);node;node=g_u32(ctx,node+OBJECT_NEXT)){
        float depth=g_f32(ctx,node+WINDOW_DEPTH);
        if(!(reference<=depth))float_store17(ctx,node+WINDOW_DEPTH,(float)(depth-step));
    }
}

/** 800E8480 PSO3_Scene_IsInBattleStage_Thunk2 (30 instructions).
 * r3=player. Return signed battle/field action kind from its controller. */
void port_Scene_IsInBattleStage_Thunk2(CPUState* ctx){
    u32 player=ctx->gpr[3];int battle=guest_call(ctx,PSO3_Scene_IsInBattleStage_8022CDD4)!=0;
    u32 controller=g_u32(ctx,player+PLAYER_CONTROLLER);
    ctx->gpr[3]=(u32)(s32)(s16)guest_call(ctx,virtual_method(ctx,controller,8,battle?0x3C:0x58),controller);
}

/** 8013459C PSO3_TObject_SetParent (58 instructions).
 * r3=object,r4=new parent. Detach from its old sibling list and append to the new one.
 * The head's prev link stores the tail; a detached/single object points prev to itself. */
void port_TObject_SetParent(CPUState* ctx){
    u32 object=ctx->gpr[3],parent=ctx->gpr[4],old=g_u32(ctx,object+OBJECT_PARENT);
    if(old){
        u32 prev=g_u32(ctx,object+OBJECT_PREV);
        if(prev==object)g_w32(ctx,old+OBJECT_CHILDREN,0);
        else if(g_u32(ctx,old+OBJECT_CHILDREN)==object){
            g_w32(ctx,old+OBJECT_CHILDREN,g_u32(ctx,object+OBJECT_NEXT));
            g_w32(ctx,g_u32(ctx,object+OBJECT_PREV)+OBJECT_NEXT,0);
            u32 next=g_u32(ctx,object+OBJECT_NEXT);
            if(next)g_w32(ctx,next+OBJECT_PREV,g_u32(ctx,object+OBJECT_PREV));
        }else{
            g_w32(ctx,prev+OBJECT_NEXT,g_u32(ctx,object+OBJECT_NEXT));
            u32 next=g_u32(ctx,object+OBJECT_NEXT);
            if(next)g_w32(ctx,next+OBJECT_PREV,g_u32(ctx,object+OBJECT_PREV));
            else{
                u32 head=g_u32(ctx,g_u32(ctx,object+OBJECT_PARENT)+OBJECT_CHILDREN);
                g_w32(ctx,head+OBJECT_PREV,g_u32(ctx,object+OBJECT_PREV));
            }
        }
    }
    g_w32(ctx,object+OBJECT_PARENT,parent);
    if(!parent){g_w32(ctx,object+OBJECT_PREV,object);g_w32(ctx,object+OBJECT_NEXT,0);return;}
    u32 head=g_u32(ctx,parent+OBJECT_CHILDREN);
    if(head){
        g_w32(ctx,object+OBJECT_PREV,g_u32(ctx,head+OBJECT_PREV));g_w32(ctx,object+OBJECT_NEXT,0);
        g_w32(ctx,g_u32(ctx,head+OBJECT_PREV)+OBJECT_NEXT,object);g_w32(ctx,head+OBJECT_PREV,object);
    }else{
        g_w32(ctx,object+OBJECT_PREV,object);g_w32(ctx,parent+OBJECT_CHILDREN,object);g_w32(ctx,object+OBJECT_NEXT,0);
    }
}

/** 80151138 PSO3_TWindowEntryBase_Ctor (27 instructions).
 * r3=window,r4=descriptor,r5=player,r6=position. Construct under its player's window root. */
void port_TWindowEntryBase_Ctor(CPUState* ctx){
    u32 window=ctx->gpr[3],descriptor=ctx->gpr[4],player=ctx->gpr[5],position=ctx->gpr[6];
    /* parent = the player's window root; base object ctor, class vtable, then window base ctor */
    u32 parent=guest_call(ctx,PSO3_ChatLog_GetFirstField_Thunk,(u32)(s32)(s16)player);guest_call(ctx,PSO3_TObject_Ctor,window,parent);
    g_w32(ctx,window+OBJECT_VTABLE,WINDOW_ENTRY_VTABLE);guest_call(ctx,PSO3_TWindowBase_Ctor,window,descriptor,position,player);
    ctx->gpr[3]=window;
}

/** 801510CC PSO3_TWindowEntryBase_Dtor (27 instructions).
 * r3=window,r4=delete flag(s16). Release entries/list depth/object and optionally its allocation. */
void port_TWindowEntryBase_Dtor(CPUState* ctx){
    u32 window=ctx->gpr[3],free_flag=ctx->gpr[4];
    if(window){
        g_w32(ctx,window+OBJECT_VTABLE,WINDOW_ENTRY_VTABLE);guest_call(ctx,PSO3_WEntryArray_Free,window+WINDOW_PARTS);
        guest_call(ctx,PSO3_Object_TickListTimers,window);guest_call(ctx,PSO3_TObject_Dtor,window,0);
        if((s16)free_flag>0)guest_call(ctx,PSO3_Heap_Free,window);
    }
    ctx->gpr[3]=window;
}

/* WindowDescriptor fields (named in readability round 3). */
enum {
    WINDESC_FLAGS = 0x10,   /* u32 window flags copied to the window +0x30 */
    WINDESC_ENTRIES = 0xC,   /* -> entry description handed to WinEntries_BuildFromDesc */
};

/* TWindowBase fields (named in readability round 3). */
enum {
    WIN_REVEAL = 0x60,   /* s32 text reveal counter, 0x01000000 = restart */
};

/** 8014EFA8 PSO3_TWindowBase_Ctor (74 instructions).
 * r3=window,r4=descriptor,r5=optional position,r6=player. Initialize geometry, priority,
 * entries and flags, retaining the opening sound and aspect-scale query. No result. */
void port_TWindowBase_Ctor(CPUState* ctx){
    u32 window=ctx->gpr[3],descriptor=ctx->gpr[4],position=ctx->gpr[5],player=ctx->gpr[6];
    g_w32(ctx,window,g_u32(ctx,G_TWINDOWBASE_CLASS_NAME_PTR));
    if(position)guest_call(ctx,PSO3_Vec2_Copy_8002AE98,window+WINDOW_DST_X,position);
    else{float zero=g_f32(ctx,F32_ZERO_6274);float_store17(ctx,window+WINDOW_DST_X,zero);float_store17(ctx,window+WINDOW_DST_Y,zero);}
    guest_call(ctx,PSO3_Vec2_Copy_8002AE98,window+WINDOW_DST_H,descriptor);guest_call(ctx,PSO3_TWindow_SyncRectFromTarget_8014E8F0,window);
    float_store17(ctx,window+0x1C,g_f32(ctx,descriptor+8));float_store17(ctx,window+WINDOW_DEPTH,g_f32(ctx,WINDOW_DEFAULT_DEPTH));
    g_w32(ctx,window+WINDOW_FLAGS,g_u32(ctx,descriptor+WINDESC_FLAGS));guest_call(ctx,PSO3_TWindowBase_ReinsertByPriority,window);
    g_w32(ctx,window+WINDOW_FRAMES_LEFT,0);g_w16(ctx,window+WINDOW_PLAYER,player);
    guest_call(ctx,PSO3_WinEntries_BuildFromDesc,window+WINDOW_PARTS,g_u32(ctx,descriptor+WINDESC_ENTRIES),(u32)g_s16(ctx,window+WINDOW_PLAYER));
    g_w32(ctx,window+WIN_REVEAL,0);g_w16(ctx,window+WINDOW_TIMER,0);
    if(!(g_u32(ctx,window+WINDOW_FLAGS)&3))guest_call(ctx,PSO3_UIObject_SetFlag0x10_80018538,window);
    u32 flags=g_u32(ctx,window+WINDOW_FLAGS);
    if((flags&3)==3&&!(flags&0x20))guest_call(ctx,PSO3_SE_Play_80130608,0x5142C,0,0,0);
    guest_call(ctx,PSO3_Video_GetAspectScale,(u32)g_s16(ctx,window+WINDOW_PLAYER));
    if(ctx->fpr[1]<=g_f32(ctx,F32_ZERO_6274))g_w32(ctx,window+WIN_REVEAL,0x01000000);
}

/** 8021CF00 PSO3_StageComp_ChildHost_SpawnPlayerSetObjects (71 instructions).
 * r3=host,r4=player. Destroy old per-player objects and build up to65 from sentinel descriptors. */
void port_StageComp_ChildHost_SpawnPlayerSetObjects(CPUState* ctx){
    u32 host=ctx->gpr[3],player=ctx->gpr[4],count_at=host+HOST_SET_COUNT+player*4,slots=host+player*HOST_SET_SLOTS_STRIDE+HOST_SET_SLOTS;
    u32 sp=port_frame_enter(ctx,0x60);
    /* destroy the player's existing set objects and clear their slots */
    for(s32 i=0;i<g_s32(ctx,count_at);i++){
        u32 at=slots+(u32)i*4,object=g_u32(ctx,at);
        if(object)guest_call(ctx,virtual_method(ctx,object,CAEFRM_VTABLE,VSLOT_DELETE),object,1);g_w32(ctx,at,0);
    }
    g_w32(ctx,count_at,0);
    /* walk the descriptor list for the player's state until the sentinel (or 65 objects) */
    u32 state=g_u32(ctx,host+player*4+HOST_SET_STATE),descriptor=g_u32(ctx,SET_DESC_TABLE+state*4);
    if(descriptor)while(g_u32(ctx,descriptor)&&g_s32(ctx,count_at)<SET_MAX_OBJECTS){
        /* copy the descriptor to the stack, default its player, call its constructor, store the object */
        guest_call(ctx,PSO3_Struct30_CopyMixed2,sp+STK_SET_RECORD,descriptor);
        if(g_s16(ctx,sp+STK_SET_RECORD_PLAYER)<0)g_w16(ctx,sp+STK_SET_RECORD_PLAYER,player);
        u32 object=guest_call(ctx,g_u32(ctx,descriptor),host,sp+STK_SET_RECORD);
        g_w32(ctx,slots+g_u32(ctx,count_at)*4,object);descriptor+=SET_DESC_STRIDE;
        g_w32(ctx,count_at,g_u32(ctx,count_at)+1);
    }
    port_frame_leave(ctx,0x60);
}

/** 8004E5FC PSO3_FogEntry_Copy (26 instructions).
 * r3=destination,r4=source. Copy the0x40-byte fog record with original scalar/pair read ordering. */
void port_FogEntry_Copy(CPUState* ctx){
    u32 destination=ctx->gpr[3],source=ctx->gpr[4];
    /* two words, then three floats (+8..+0x10), one word (+0x14) */
    for(u32 off=0;off<8;off+=4)g_w32(ctx,destination+off,g_u32(ctx,source+off));
    for(u32 off=8;off<=0x10;off+=4)float_store17(ctx,destination+off,g_f32(ctx,source+off));
    g_w32(ctx,destination+0x14,g_u32(ctx,source+0x14));
    /* the rest (+0x18..+0x3F) as word pairs, both read before both are written */
    for(u32 off=0x18;off<=0x38;off+=8){
        u32 first=g_u32(ctx,source+off),second=g_u32(ctx,source+off+4);
        g_w32(ctx,destination+off,first);g_w32(ctx,destination+off+4,second);
    }
}

/* TObjPlayer fields (named in readability round 3). */
enum {
    PLAYER_STATUS_STRUCT = 0x7CC,   /* status struct (variant half at +0x12 read here) */
};

/** 800EF0D0 PSO3_TObjPlayer_GetControllerOrFlags (25 instructions).
 * r3=player. Query controller/class variant and flags, then return the base stat in f1. */
void port_TObjPlayer_GetControllerOrFlags(CPUState* ctx){
    u32 player=ctx->gpr[3],flags=guest_call(ctx,PSO3_TObjPlayer_GetFlags890,player);
    u32 variant=guest_call(ctx,PSO3_Object_GetSignedHalf12,player+PLAYER_STATUS_STRUCT);
    u32 sub=(u32)(s32)(s16)guest_call(ctx,PSO3_Object_ProcessSub7cc,player);
    u32 kind=(u32)(s32)(s16)guest_call(ctx,PSO3_TObjPlayer_Controller_GetValue,player);
    guest_call(ctx,PSO3_ClassStat_GetBase,kind,sub,variant,flags);
}

/** 8020C2C0 PSO3_TCFigureCreatureBase_GetPosAndYaw (49 instructions).
 * r3=figure,r4=target,r5/r6=optional X/Z deltas. Return integer yaw toward target. */
void port_TCFigureCreatureBase_GetPosAndYaw(CPUState* ctx){
    u32 figure=ctx->gpr[3],target=ctx->gpr[4],out_x=ctx->gpr[5],out_z=ctx->gpr[6],sp=port_frame_enter(ctx,0x60);
    guest_call(ctx,PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC,target,sp+8,0);guest_call(ctx,PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC,figure,sp+0x14,0);
    float dx=(float)(g_f32(ctx,sp+8)-g_f32(ctx,sp+0x14)),dz=(float)(g_f32(ctx,sp+0x10)-g_f32(ctx,sp+0x1C));
    set_fpr(ctx,1,dx);set_fpr(ctx,2,dz);guest_call(ctx,PSO3_atan2f_8001594C);
    double angle=read_f64(ctx,YAW_UNITS_PER_RADIAN)*ctx->fpr[1];u64 bits=lf_f64bits(angle);
    ppc_fctiw(ctx,angle,true,&bits);g_w32(ctx,sp+0x20,(u32)(bits>>32));g_w32(ctx,sp+0x24,(u32)bits); /* low word = integer yaw */
    ctx->gpr[3]=g_u32(ctx,sp+0x24);
    if(out_x)float_store17(ctx,out_x,dx);if(out_z)float_store17(ctx,out_z,dz);
    port_frame_leave(ctx,0x60);
}

/* CineFigure fields (named in readability round 3). */
enum {
    MOTCLIP_MOTION = 0x24,   /* -> motion data of the clip (0 = none), drawn via DrawMotionShadow */
};

/** 802CF498 PSO3_CineFigure_GetMotionFrameCounter (50 instructions).
 * No arguments. Evaluate current cinematic motion into a temporary matrix and return its first record, or0. */
void port_CineFigure_GetMotionFrameCounter(CPUState* ctx){
    u32 cinematic=g_u32(ctx,G_GAME_MOTION_CLIP);if(!cinematic){ctx->gpr[3]=0;return;}
    u32 timing=g_u32(ctx,cinematic+MOTCLIP_DESC);
    s32 frame=(s32)(g_u32(ctx,cinematic+MOTCLIP_FRAME)-g_u32(ctx,timing+MOTDESC_START)-g_u32(ctx,G_GAME_MOTION_CLIP_OFFSET));
    if(frame<0||frame>=g_s32(ctx,timing+MOTDESC_LENGTH)||!g_u32(ctx,cinematic+MOTCLIP_MOTION)){ctx->gpr[3]=0;return;}
    u32 sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_Nj_PushMatrix_803881B4);guest_call(ctx,PSO3_Nj_UnitMatrix_80387358,0);
    /* int->double trick: 0x43300000 : (frame ^ 0x80000000) minus the bias constant */
    g_w32(ctx,sp+STK_DOUBLE_LO,(u32)frame^0x80000000);g_w32(ctx,sp+STK_DOUBLE_HI,0x43300000);
    set_fpr(ctx,1,(float)(read_f64(ctx,sp+STK_DOUBLE_HI)-read_f64(ctx,G_BIAS_80422708)));
    u32 motion=g_u32(ctx,g_u32(ctx,G_GAME_MOTION_CLIP)+MOTCLIP_MOTION);
    int valid=guest_call(ctx,PSO3_TCFigureCreatureBase_DrawMotionShadow,motion)!=0;guest_call(ctx,PSO3_Nj_PopMatrix_80388200);
    if(valid)guest_call(ctx,PSO3_Global_GetRecord30,g_u32(ctx,g_u32(ctx,G_GAME_MOTION_CLIP)+MOTCLIP_MOTION),0);
    else ctx->gpr[3]=0;
    port_frame_leave(ctx,0x20);
}

/** 800D3690 PSO3_TObjPlayer_RecalcStats (26 instructions).
 * r3=player. Recalculate from race HP/TP scales, then clamp current HP and TP. */
void port_TObjPlayer_RecalcStats(CPUState* ctx){
    u32 player=ctx->gpr[3];guest_call(ctx,PSO3_TObjPlayer_GetRaceHpScale,player);double hp=ctx->fpr[1];
    guest_call(ctx,PSO3_TObjPlayer_GetRaceTpScale,player);set_fpr(ctx,2,hp);
    guest_call(ctx,PSO3_TObjPlayer_RecalcStatsFromLevel,player,0,0,0);guest_call(ctx,PSO3_TObjEnemyBase_ClampHP,player);guest_call(ctx,PSO3_ClampField32eToMax2ba,player);
}

/* TObjMotion fields (named in readability round 3). */
enum {
    MOTION_DESC_FLAGS = 0xC,   /* u32 flags of a 0x10-byte motion entry */
};

/** 800A0ACC PSO3_TObjMotion_SetMotionImmediate (52 instructions).
 * r3=motion,r4=index. Reset playback/interpolation fields using the selected motion descriptor. */
void port_TObjMotion_SetMotionImmediate(CPUState* ctx){
    enum { MOTION_FLAGS=0xB0, MOTION_ID=0xB8, MOTION_DATA=0xF8 };
    u32 motion=ctx->gpr[3],index=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    /* remember the requested motion, cache its data pointer and fetch its descriptor */
    g_w16(ctx,motion+MOTION_ID,index);g_w16(ctx,motion+MOTION_CURRENT,g_s16(ctx,motion+MOTION_ID));
    guest_call(ctx,PSO3_TObjMotion_CacheMotionPtr_800A021C,motion,(u32)g_s16(ctx,motion+MOTION_ID));
    u32 entry=guest_call(ctx,PSO3_TObjMotion_GetMotionEntry,motion,(u32)g_s16(ctx,motion+MOTION_ID));
    /* copy descriptor fields; frame count = unsigned int at data+4 via the 2^52 double trick */
    float_store17(ctx,motion+MOTION_RATE,g_f32(ctx,entry+8));g_w32(ctx,sp+STK_DOUBLE_HI,0x43300000);
    g_w16(ctx,motion+MOTION_ENTRY_ID,g_s16(ctx,entry));g_w32(ctx,sp+STK_DOUBLE_LO,g_u32(ctx,g_u32(ctx,motion+MOTION_DATA)+4));
    float_store17(ctx,motion+MOTION_FRAME_COUNT,(float)(read_f64(ctx,sp+STK_DOUBLE_HI)-read_f64(ctx,G_GAME_MAGIC_U32_H)));
    /* restart playback: frame 0, clear the 4 flag, take the descriptor flags */
    float zero=g_f32(ctx,F32_ZERO_6E08);float_store17(ctx,motion+MOTION_FRAME,zero);
    g_w32(ctx,motion+MOTION_FLAGS,g_u32(ctx,motion+MOTION_FLAGS)&~4u);g_w32(ctx,motion+MOTION_ENTRY_FLAGS,g_u32(ctx,entry+MOTION_DESC_FLAGS));
    /* reset both interpolation endpoints to the motion data start with zero blend */
    g_w32(ctx,motion+MOTION_DATA_A,g_u32(ctx,motion+MOTION_DATA));float_store17(ctx,motion+MOTION_INTERP_A,zero);
    g_w32(ctx,motion+MOTION_DATA_B,g_u32(ctx,motion+MOTION_DATA));float_store17(ctx,motion+MOTION_INTERP_B,zero);
    g_w16(ctx,motion+MOTION_PREVIOUS,g_s16(ctx,motion+MOTION_ID));
    if(g_u32(ctx,motion+MOTION_ENTRY_FLAGS)&MOTION_ENTRY_FLAG_SET80)guest_call(ctx,PSO3_TObjMotion_SetMotionFlag80_800A0A54,motion);
    port_frame_leave(ctx,0x20);
}

/** 80296F84 PSO3_TCAeFrmNext_Create (28 instructions).
 * r3/r4=owner/configuration. Allocate and construct the Next frame; return object or0. */
void port_TCAeFrmNext_Create(CPUState* ctx){
    u32 owner=ctx->gpr[3],config=ctx->gpr[4],object=guest_call(ctx,PSO3_SysAlloc,0xE0);
    ctx->gpr[3]=object?guest_call(ctx,PSO3_TCAeFrmNext_Ctor,object,owner,config):0;
}

/* TIconList fields (named in readability round 3). */
enum {
    ICONLIST_TICK = 0x1A0,   /* tick counter */
};

/** 80286C78 PSO3_TCAeFrm_CreateThunk (30 instructions).
 * r3=frame,r4/r5=base constructor arguments. Initialize ten icon records; return frame. */
void port_TCAeFrm_CreateThunk(CPUState* ctx){
    /* base ctor, then the icon-frame vtable, ten cleared icon records and white colours */
    u32 frame=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor,frame,ctx->gpr[4],ctx->gpr[5]);
    g_w32(ctx,frame+CAEFRM_VTABLE,ICONFRM_VTABLE);
    for(u32 i=0;i<ICONFRM_ICON_COUNT;i++)guest_call(ctx,PSO3_Struct1c_ClearFloatsC,frame+ICONFRM_ICONS+i*ICONFRM_ICON_STRIDE);
    g_w32(ctx,frame+ICONLIST_TICK,0);g_w32(ctx,frame+FRM_COLOR,CAE_COLOR_WHITE);g_w32(ctx,frame+FRM_COLOR_BASE,CAE_COLOR_WHITE);
    ctx->gpr[3]=frame;
}

/** 802799B4 PSO3_TCAeLayModeTimer_Ctor (26 instructions).
 * r3=timer frame,r4/r5=base arguments. Set class name, reset counters and set scale; return frame. */
void port_TCAeLayModeTimer_Ctor(CPUState* ctx){
    u32 frame=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor,frame,ctx->gpr[4],ctx->gpr[5]);
    /* timer vtable and class name, zero both counters, set the 0.999 scale in both slots */
    g_w32(ctx,frame+CAEFRM_VTABLE,LAYTIMER_VTABLE);guest_call(ctx,PSO3_TCFrameItem_SetClassName,frame,frame,LAYTIMER_NAME);
    g_w32(ctx,frame+LAYTIMER_COUNTER_A,0);g_w32(ctx,frame+LAYTIMER_COUNTER_B,0);float scale=g_f32(ctx,CAEFRM_TIMER_SCALE);
    float_store17(ctx,frame+CAEFRM_SCALE_A,scale);float_store17(ctx,frame+CAEFRM_SCALE_B,scale);ctx->gpr[3]=frame;
}

/** 8021549C PSO3_TCAeFrmOneLine_Ctor (27 instructions; historical name).
 * This is the deleting destructor: r3=frame,r4=delete flag(s16). Reset class, destroy base,
 * optionally free the object, and return its original address. */
void port_TCAeFrmOneLine_Ctor(CPUState* ctx){
    u32 frame=ctx->gpr[3],free_flag=ctx->gpr[4];
    if(frame){
        g_w32(ctx,frame+CAEFRM_VTABLE,ONELINE_VTABLE);guest_call(ctx,PSO3_TCFrameItem_SetClassName,frame,frame,ONELINE_NAME);
        guest_call(ctx,PSO3_TCAeFrm_Dtor,frame,0);if((s16)free_flag>0)guest_call(ctx,PSO3_SysFree,frame);
    }
    ctx->gpr[3]=frame;
}

/** 801858D4 PSO3_TChCrLoad_RequestModelWithCostume (28 instructions).
 * r3=character request. Clamp retry age, acquire request capacity, queue model/costume and mark started. */
void port_TChCrLoad_RequestModelWithCostume(CPUState* ctx){
    u32 request=ctx->gpr[3];
    /* age over the limit: bail out if the check says so, else clamp it */
    if(g_s32(ctx,request+CHCR_AGE)>CHCR_AGE_MAX){
        if(guest_call(ctx,PSO3_Object_Check1,request))return;g_w32(ctx,request+CHCR_AGE,CHCR_AGE_MAX);
    }
    /* got capacity: queue the model, then the costume, and mark the request started */
    if(guest_call(ctx,PSO3_Object_TryAcquire,request)){
        guest_call(ctx,PSO3_TChCrLoad_RequestModel,request);guest_call(ctx,PSO3_CharVisual_GetCostumeThunk,request);g_w32(ctx,request+CHCR_STARTED,1);
    }
}

/** 8020BC3C PSO3_TCFigureCreatureBase_GetSlotSubD8 (28 instructions).
 * r3=figure. Return1 for the designated special creature card IDs, otherwise0. */
void port_TCFigureCreatureBase_GetSlotSubD8(CPUState* ctx){
    u32 slot=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,ctx->gpr[3],0xFFFFFFFF);slot=guest_call(ctx,PSO3_CardSlot_GetSubD8_80144FA0,slot);
    s32 id=g_s16(ctx,slot+6);ctx->gpr[3]=id==0x5D||id==0x1CC||id==0x1F2||id==0x200||id==0x201;
}

/* TCardReadyFrame fields (named in readability round 3). */
enum {
    READY_SCALE_X = 0x124,   /* f32 scale x (init -1.0) */
    READY_SCALE_Y = 0x128,   /* f32 scale y (init -1.0) */
    READY_GLOW = 0x12C,   /* f32 glow level */
    READY_GREY = 0x134,   /* s16 frames greyed */
    READY_HOLD_A = 0x136,   /* u8 hold counter */
    READY_HOLD_B = 0x137,   /* u8 hold counter */
    READY_TIMER = 0x13C,   /* s32 ready timer, counts down (init -1) */
};

/** 80221268 PSO3_TCAeFrm_CreateAndInitSlot (33 instructions).
 * r3=frame,r4/r5=base arguments. Construct its card-slot state and default display fields; return frame. */
void port_TCAeFrm_CreateAndInitSlot(CPUState* ctx){
    u32 frame=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor,frame,ctx->gpr[4],ctx->gpr[5]);
    /* slot-frame vtable, init the embedded card-slot state, then default display fields */
    g_w32(ctx,frame+CAEFRM_VTABLE,SLOTFRM_VTABLE);guest_call(ctx,PSO3_CardSlotState_Init_801DEAC0,frame+SLOTFRM_STATE);
    g_w32(ctx,frame+READYFRM_CHILD_A,0);float minus_one=g_f32(ctx,F32_MINUS_1);
    float_store17(ctx,frame+READY_SCALE_X,minus_one);float_store17(ctx,frame+READY_SCALE_Y,minus_one);float_store17(ctx,frame+READY_GLOW,g_f32(ctx,F32_ZERO_4260));
    g_w32(ctx,frame+READYFRM_CHILD_B,0);g_w16(ctx,frame+READY_GREY,0);g_w8(ctx,frame+READY_HOLD_A,0);g_w8(ctx,frame+READY_HOLD_B,0);
    g_w32(ctx,frame+READY_TIMER,0xFFFFFFFF);g_w32(ctx,frame+0x138,0);ctx->gpr[3]=frame;
}

/** 8021C570 PSO3_StageComp_ChildHost_StoreCardObject (51 instructions).
 * r3=host,r4=card handle,r5=new object. Validate owner/slot, destroy old entry, store replacement; return success. */
void port_StageComp_ChildHost_StoreCardObject(CPUState* ctx){
    u32 host=ctx->gpr[3],handle=ctx->gpr[4],object=ctx->gpr[5];
    /* invalid handle: fail */
    if((s16)handle==-1){ctx->gpr[3]=0;return;}
    s32 owner=(s16)guest_call(ctx,PSO3_CardHandle_GetSlotOwner_801E9B7C,handle),slot=(s32)guest_call(ctx,PSO3_Card_DecodeId_801E9B54,handle);
    /* owner or slot out of range: fail */
    if(owner<0||owner>=CARD_OWNERS||slot<0||slot>=CARD_SLOTS){ctx->gpr[3]=0;return;}
    /* destroy the previous object in that slot, then store the new one */
    u32 at=host+HOST_CARD_OBJECTS+(u32)owner*CARD_OWNER_STRIDE+(u32)slot*CARD_SLOT_STRIDE,old=g_u32(ctx,at);
    if(old){guest_call(ctx,virtual_method(ctx,old,CAEFRM_VTABLE,VSLOT_DELETE),old,1);g_w32(ctx,at,0);}
    g_w32(ctx,at,object);ctx->gpr[3]=1;
}
