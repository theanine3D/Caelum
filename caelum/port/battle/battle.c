/* Battle3f: battle snapshots, live card slots, camera/effect construction. */
#include "port.h"
#include "leafops.h"
#include "layout.h"
#define SD3F(x) (0x80581F20u+(u32)(s32)(x))

/* ---- names for the object fields, stack slots and constants used below (offsets verified by the object file staying identical) ---- */
/* Every game object (TObject): the vtable pointer sits at +0x18. */
enum { OBJ_VTABLE = 0x18 };
/* TCardCameraDirector: picks the camera shot for each battle event. */
enum {
    CAMDIR_SEAT = 0x48,           /* seat index into the per-seat cached-shot table */
    CAMDIR_FIELD_64 = 0x64,       /* s16 compared with CAMDIR_FIELD_80 */
    CAMDIR_SHOT = 0x6C,           /* the chosen shot id */
    CAMDIR_EVENT = 0x74,          /* the battle event (0..17) */
    CAMDIR_FIELD_78 = 0x78,       /* event argument */
    CAMDIR_FIELD_80 = 0x80,       /* s16 */
    CAMDIR_HOLD_FRAMES = 0x88,    /* frames the shot is held (30 for events 4..7) */
    CAMDIR_FLAG_8C = 0x8C,        /* set to 1 by events 4..7 and 15 */
    CAMDIR_INVALIDATE = 0x90,     /* set to 1: the cached shot must be rebuilt */
    CAMDIR_FIELD_78_ACTION = 9    /* CAMDIR_FIELD_78 value that also clears the seat's cache bit */
};
#define CAMDIR_SHOT_CACHE G_CAMDIR_SHOT_CACHE /* u32[seat]: cached shot flags; bit 0 cleared to drop the cache */
#define SHOT_KEEP 99                  /* shot table entry: leave the current shot unchanged */
/* TCardEfc_KnockbackSmoke */
enum { SMOKE_FIELD_1C = 0x1C, SMOKE_OWNER = 0x20, SMOKE_SIZE = 0x24 };
/* SpawnHitEffect */
enum { STK_HIT_POSROT = 0x08, EFFHIT_SIZE = 0x74 };
#define PARTICLE_TEAM0 0xF1  /* particle id for the team-0 hit */
#define PARTICLE_TEAM1 0xF2  /* particle id for the team-1 hit */
/* Ability record (AbilityCtx_GetRecordById) */
enum { ABREC_TYPE = 0x44, ABREC_FIELD_8F = 0x8F };
/* Battle object: per-player lists, resources and the board flag table. */
enum {
    BATTLE_PLAYER_RES = 0x1C,     /* ptr[4] per player: record whose s8 +2 is the unit pool */
    BATTLE_PLAYER_CARDS = 0x2C,   /* ptr[4] per player: the player's card entry list */
    BATTLE_BOARD_FLAGS = 0xE4     /* -> board occupancy flags (see CardStatus_SetFlag10) */
};
enum { PRES_UNITS = 2 };          /* s8: units left in the player's pool */
/* A card entry of the battle's per-player list (0x10 bytes, the first one plus 8 more at +0x70). */
enum {
    BREC_SIZE = 0x10,
    BREC_FLAGS = 4,               /* u32 */
    BREC_X = 8,                   /* s8 board column */
    BREC_Y = 9,                   /* s8 board row */
    BREC_EXTRA = 0x70,            /* 8 further entries */
    BREC_FLAG_MOVED = 0x80,
    BREC_FLAG_REMOVE = 0x180      /* marks the entry for removal */
};
/* Simulation object (battle player manager). */
enum {
    SIM_PLAYER = 4,               /* s16: the active player */
    SIM_PLAYER_BLOCKS = 0x10,     /* -> per-player blocks, PLAYER_BLOCK_STRIDE apart */
    SIM_BATTLE = 0xD8             /* -> the battle object */
};
/* Per-player block (layout.h PLAYER_BLOCK_STRIDE bytes). */
enum {
    PBLK_FIELD_28 = 0x28, PBLK_SC_STATE = 0x30, PBLK_SC_REF = 0x38, PBLK_FLAGS = 0x54,
    PBLK_HAND = 0x7C,             /* 6 hand card states */
    PBLK_FIELD_CARDS = 0x244,     /* 8 field card states (CARDSTATE_ records) */
    PBLK_FIELD_CARDS_ANY = 0x250  /* 16 card states, first at +0x250 (0x244 + 0xC) */
};
enum { STK_HANDLES = 0x08 };
/* TCardRulerStat: four per-player buffer sets, the assist client and the board. */
enum {
    RSTAT_BUF0 = 0x94, RSTAT_BUF1 = 0xA4, RSTAT_BUF2 = 0xB4, RSTAT_BUF3 = 0xC4, RSTAT_BUF4 = 0xD4,
    RSTAT_BOARD = 0xE4, RSTAT_REC = 0xE8, RSTAT_ASSIST = 0xEC
};
/* OwnedTask */
enum { OWNED_VTABLE = 8, OWNED_TASK = 0x1C };
#define VTABLE_OwnedTask_8047D910 G_VTABLE_OWNED_TASK_8047_D910
/* TCAeLayDice */
enum {
    LAYDICE_VTABLE = 0x88, LAYDICE_FIELD_D8 = 0xD8, LAYDICE_FIELD_DC = 0xDC, LAYDICE_FIELD_E0 = 0xE0,
    LAYDICE_CHILD = 0xE4, LAYDICE_SIZE = 0xE8
};
#define VTABLE_LAYDICE_8047DB10 G_VTABLE_LAYDICE_8047DB10
#define LAYDICE_CLASS_NAME G_LAYDICE_CLASS_NAME
/* TBattleCamera */
enum {
    BCAM_FIELD_1C = 0x1C, BCAM_FIELD_20 = 0x20, BCAM_CONFIG = 0x24, BCAM_TARGET = 0x54,
    BCAM_VEC_70 = 0x70, BCAM_VEC_7C = 0x7C, BCAM_FIELD_94 = 0x94, BCAM_FIELD_98 = 0x98,
    BCAM_FIELD_9C = 0x9C, BCAM_FIELD_A0 = 0xA0, BCAM_FIELD_A4 = 0xA4, BCAM_FIELD_A8 = 0xA8,
    BCAM_ANGLE_AC = 0xAC, BCAM_ANGLE_B0 = 0xB0, BCAM_FIELD_B4 = 0xB4, BCAM_VEC_B8 = 0xB8,
    BCAM_CP_ZERO = 0x3DD8,        /* GUEST_R2-x: f32 0.0 */
    BCAM_CP_NEG100 = 0x3DB8,      /* GUEST_R2-x: f32 -100.0 */
    BCAM_SD_180 = 0x6C3C,         /* SD3F(-x): f32 180.0 */
    BCAM_SD_90 = 0x6C38           /* SD3F(-x): f32 90.0 */
};
#define VTABLE_TBattleCamera_8047DCC0 G_VTABLE_TBATTLE_CAMERA_8047_DCC0
#define VTABLE_TBattleCamera_8047DCE0 G_VTABLE_TBATTLE_CAMERA_8047_DCE0
#define VTABLE_TCardAssistBase_8047DEBC G_VTABLE_TCARD_ASSIST_BASE_8047_DEBC
enum { ASSIST_FIELD_70 = 0x70 };
/* TDiceFrameAnim */
enum { DICEANIM_VTABLE = 0x88, DICEANIM_CHILD = 0x1E4, DICEANIM_LIST = 0x1E8 };
#define VTABLE_TDiceFrameAnim_8047E020 G_VTABLE_TDICE_FRAME_ANIM_8047_E020
static void set_fpr_single(CPUState* c,unsigned r,f64 x){c->fpr[r]=(f64)(f32)x;c->ps1[r]=c->fpr[r];}
static void store_fpr_f32(CPUState* c,u32 a,unsigned r){g_w32(c,a,lf_f32bits((f32)c->fpr[r]));}
/** Map battle events to camera shots and invalidate a player's cached shot when required. */
/* 80254978 PSO3_TCardCameraDirector_MapEventToShot: 100 original instructions. */
void port_TCardCameraDirector_MapEventToShot(CPUState* ctx){
    u32 obj=ctx->gpr[3],event=g_u32(ctx,obj+CAMDIR_EVENT);if(event>17)return;
    static const unsigned shot[]={0,2,2,1,3,4,5,7,2,2,1,SHOT_KEEP,SHOT_KEEP,2,1,6,2,8};
    /* event -> shot id (SHOT_KEEP = no change) */
    if(shot[event]!=SHOT_KEEP)g_w32(ctx,obj+CAMDIR_SHOT,shot[event]);
    /* events 4..7: hold the shot for 30 frames and raise flag 8C */
    if(event>=4&&event<=7){g_w32(ctx,obj+CAMDIR_HOLD_FRAMES,30);g_w32(ctx,obj+CAMDIR_FLAG_8C,1);}
    if(event==15)g_w32(ctx,obj+CAMDIR_FLAG_8C,1);
    /* event 1: rebuild the shot and drop this seat's cached-shot bit */
    if(event==1){g_w32(ctx,obj+CAMDIR_INVALIDATE,1);u32 slot=g_u32(ctx,obj+CAMDIR_SEAT)*4;
        g_w32(ctx,CAMDIR_SHOT_CACHE+slot,g_u32(ctx,CAMDIR_SHOT_CACHE+slot)&~1u);ctx->gpr[3]=slot;}
    /* event 13: rebuild when the two s16 fields differ; action 9 also drops the cache bit */
    if(event==13){
        if(g_s16(ctx,obj+CAMDIR_FIELD_80)!=g_s16(ctx,obj+CAMDIR_FIELD_64))g_w32(ctx,obj+CAMDIR_INVALIDATE,1);
        if(g_u32(ctx,obj+CAMDIR_FIELD_78)==CAMDIR_FIELD_78_ACTION){u32 slot=g_u32(ctx,obj+CAMDIR_SEAT)*4;
            g_w32(ctx,CAMDIR_SHOT_CACHE+slot,g_u32(ctx,CAMDIR_SHOT_CACHE+slot)&~1u);ctx->gpr[3]=CAMDIR_SHOT_CACHE;}
    }
}
static void destroy3f(CPUState* c,u32 vt,u32 base){u32 obj=c->gpr[3],flag=c->gpr[4];
    if(obj){g_w32(c,obj+OBJ_VTABLE,vt);guest_call(c,base,obj,0);if((s16)flag>0)guest_call(c,PSO3_Heap_Free,obj);}c->gpr[3]=obj;}
/* 80255798 PSO3_TCardEfc_KnockbackSmoke_Dtor: 22 original instructions. */
void port_TCardEfc_KnockbackSmoke_Dtor(CPUState* ctx){destroy3f(ctx,VTABLE_TCardEfc_KnockbackSmoke,PSO3_TObject_Dtor);}
/* 802557F0 PSO3_TCardEfc_KnockbackSmoke_Spawn: 16 original instructions. */
void port_TCardEfc_KnockbackSmoke_Spawn(CPUState* ctx){
    u32 owner=ctx->gpr[3],obj=guest_call(ctx,PSO3_Heap_Alloc_80134514,SMOKE_SIZE);if(obj)guest_call(ctx,PSO3_TCardEfc_KnockbackSmoke_Ctor,obj,owner);
}
/* 802558BC PSO3_TCardEfc_KnockbackSmoke_Ctor: 22 original instructions. */
void port_TCardEfc_KnockbackSmoke_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3],owner=ctx->gpr[4];guest_call(ctx,PSO3_TObject_Ctor_80134A60,obj,g_u32(ctx,SD3F(-0x504C)));
    g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TCardEfc_KnockbackSmoke);g_w32(ctx,obj,g_u32(ctx,SD3F(-0x6C98)));
    g_w32(ctx,obj+SMOKE_FIELD_1C,0);g_w32(ctx,obj+SMOKE_OWNER,owner);ctx->gpr[3]=obj;
}
/** Spawn a hit object, team-specific particles and deferred knockback smoke. */
/* 80255940 PSO3_TCFigureCreatureBase_SpawnHitEffect: 47 original instructions. */
void port_TCFigureCreatureBase_SpawnHitEffect(CPUState* ctx){
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);guest_call(ctx,PSO3_TCFigureCreatureBase_GetPosAndRot_Thunk,obj,sp+STK_HIT_POSROT);
    /* allocate and construct the hit object at the position buffer */
    u32 effect=guest_call(ctx,PSO3_Heap_Alloc_80134514,EFFHIT_SIZE);if(effect)guest_call(ctx,PSO3_TEffHit_Ctor,effect,sp+STK_HIT_POSROT);
    /* find the card's seat and that player's team */
    u32 card=guest_call(ctx,PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC,obj,0xFFFFFFFF),handle=guest_call(ctx,PSO3_Object_GetSignedHalfE0,card);
    u32 seat=(u32)(s16)guest_call(ctx,PSO3_CardHandle_GetSlotOwner_801E9B7C,handle),team=guest_call(ctx,PSO3_Object_Get20D,g_u32(ctx,G_PLAYER_TABLE+seat*4));
    /* three particles (two fixed, one by team), then the deferred knockback smoke */
    guest_call(ctx,PSO3_Particle_Create_800348C4,sp+STK_HIT_POSROT,4);guest_call(ctx,PSO3_Particle_Create_800348C4,sp+STK_HIT_POSROT,13);
    guest_call(ctx,PSO3_Particle_Create_800348C4,sp+STK_HIT_POSROT,team?PARTICLE_TEAM1:PARTICLE_TEAM0);guest_call(ctx,PSO3_TCardEfc_KnockbackSmoke_Spawn,obj);port_frame_leave(ctx,0x20);
}
/* 802571E8 PSO3_AbilityCtx_GetRecordById_Thunk4: 19 original instructions. */
void port_AbilityCtx_GetRecordById_Thunk4(CPUState* ctx){
    u32 rec=guest_call(ctx,PSO3_AbilityCtx_GetRecordById);ctx->gpr[3]=rec&&g_u8(ctx,rec+ABREC_TYPE)==4&&g_u8(ctx,rec+ABREC_FIELD_8F)!=0;
}
/** Mark live entries for removal, clear their secondary slots and compact the player's list. */
/* 80257354 PSO3_Battle_FindLivePlayerCardEntry: 66 original instructions. */
void port_Battle_FindLivePlayerCardEntry(CPUState* ctx){
    u32 battle=ctx->gpr[3],ids=ctx->gpr[4],count=ctx->gpr[5];if((s32)count<=0){ctx->gpr[3]=0;return;}
    u32 player=guest_call(ctx,PSO3_CardHandle_GetPlayerIndex_80230910,(u32)g_s16(ctx,ids));
    if(!guest_call(ctx,PSO3_Battle_IsPlayerSlotLive,battle,player)){ctx->gpr[3]=0;return;}
    /* find the entry for the first handle; mark it and the primary entry for removal */
    u32 base=g_u32(ctx,battle+BATTLE_PLAYER_CARDS+(u32)(s16)player*4),entry=0;
    if(g_s16(ctx,base)!=g_s16(ctx,ids))entry=guest_call(ctx,PSO3_BattleCtx_FindCardEntry,battle,(u32)g_s16(ctx,ids));
    if(entry)g_w32(ctx,entry+BREC_FLAGS,g_u32(ctx,entry+BREC_FLAGS)|BREC_FLAG_REMOVE);
    if(!entry||!guest_call(ctx,PSO3_Battle_IsPlayerSlotLive_ThunkC,battle,player))g_w32(ctx,base+BREC_FLAGS,g_u32(ctx,base+BREC_FLAGS)|BREC_FLAG_REMOVE);
    /* remove the remaining handles, then compact the player's list */
    for(u32 i=1;i<count;i++)guest_call(ctx,PSO3_CardHandle_IsPlayerSlotLive,battle,(u32)g_s16(ctx,ids+i*2));
    guest_call(ctx,PSO3_RecordList_CompactSlot,battle,player);ctx->gpr[3]=1;
}
/** Move a live card to a validated board square and update both occupancy flags. */
/* 8025745C PSO3_CardHandle_GetLivePlayerIndex: 74 original instructions. */
void port_CardHandle_GetLivePlayerIndex(CPUState* ctx){
    u32 battle=ctx->gpr[3],handle=ctx->gpr[4],x=ctx->gpr[5],y=ctx->gpr[6];
    /* reject squares that are off the board */
    if(!guest_call(ctx,PSO3_Board_IsValidSquare_Thunk,battle,x,y)){ctx->gpr[3]=0;return;}
    u32 player=guest_call(ctx,PSO3_CardHandle_GetPlayerIndex_80230910,handle);if(!guest_call(ctx,PSO3_Battle_IsPlayerSlotLive,battle,player)){ctx->gpr[3]=0;return;}
    u32 base=g_u32(ctx,battle+BATTLE_PLAYER_CARDS+(u32)(s16)player*4),entry=0;
    if(g_s16(ctx,base)==(s16)handle)entry=base;
    else for(unsigned i=0;i<8;i++){u32 rec=base+BREC_EXTRA+i*BREC_SIZE;if(g_s16(ctx,rec)==(s16)handle){entry=rec;break;}}
    if(!entry){ctx->gpr[3]=0;return;}
    /* free the old square, occupy the new one and flag the entry as moved */
    guest_call(ctx,PSO3_CardStatus_ClearFlagBits,g_u32(ctx,battle+BATTLE_BOARD_FLAGS),(u32)(s8)g_u8(ctx,entry+BREC_X),(u32)(s8)g_u8(ctx,entry+BREC_Y));
    guest_call(ctx,PSO3_CardStatus_SetFlag10,g_u32(ctx,battle+BATTLE_BOARD_FLAGS),x,y);g_w8(ctx,entry+BREC_X,x);g_w8(ctx,entry+BREC_Y,y);
    g_w32(ctx,entry+BREC_FLAGS,g_u32(ctx,entry+BREC_FLAGS)|BREC_FLAG_MOVED);ctx->gpr[3]=1;
}
/** Subtract from a live player's signed byte resource if sufficient units remain. */
/* 802577C8 PSO3_Battle_IsPlayerSlotLive_ThunkA: 29 original instructions. */
void port_Battle_IsPlayerSlotLive_ThunkA(CPUState* ctx){
    u32 battle=ctx->gpr[3],player=ctx->gpr[4],cost=ctx->gpr[5];
    if(!guest_call(ctx,PSO3_Battle_IsPlayerSlotLive,battle,player)){ctx->gpr[3]=0;return;}
    u32 rec=g_u32(ctx,battle+BATTLE_PLAYER_RES+(u32)(s16)player*4),left=(u32)(s8)g_u8(ctx,rec+PRES_UNITS)-cost;
    if((s32)left<0){ctx->gpr[3]=0;return;}g_w8(ctx,rec+PRES_UNITS,left);ctx->gpr[3]=1;
}
/** Remove the handle's slot and clear its board occupancy if the square is valid. */
/* 8025783C PSO3_CardHandle_IsPlayerSlotLive: 53 original instructions. */
void port_CardHandle_IsPlayerSlotLive(CPUState* ctx){
    u32 battle=ctx->gpr[3],handle=ctx->gpr[4],player=guest_call(ctx,PSO3_CardHandle_GetPlayerIndex_80230910,handle);
    if(!guest_call(ctx,PSO3_Battle_IsPlayerSlotLive,battle,player)){ctx->gpr[3]=0;return;}
    u32 base=g_u32(ctx,battle+BATTLE_PLAYER_CARDS+(u32)(s16)player*4);
    /* scan the 16 entries for the handle */
    for(unsigned i=0;i<16;i++){u32 rec=base+i*BREC_SIZE;if(g_s16(ctx,rec)!=(s16)handle)continue;
        if(guest_call(ctx,PSO3_Board_IsValidSquare_Thunk,battle,(u32)(s8)g_u8(ctx,rec+BREC_X),(u32)(s8)g_u8(ctx,rec+BREC_Y)))
            guest_call(ctx,PSO3_CardStatus_ClearFlagBits,g_u32(ctx,battle+BATTLE_BOARD_FLAGS),(u32)(s8)g_u8(ctx,rec+BREC_X),(u32)(s8)g_u8(ctx,rec+BREC_Y));
        guest_call(ctx,PSO3_Record_InitSentinels_8022EEF8,rec);ctx->gpr[3]=1;return;
    }ctx->gpr[3]=0;
}
/* 80257A08 PSO3_Battle_IsPlayerSlotLiveAndEntryLive: 22 original instructions. */
void port_Battle_IsPlayerSlotLiveAndEntryLive(CPUState* ctx){
    u32 battle=ctx->gpr[3],player=ctx->gpr[4];if(guest_call(ctx,PSO3_Battle_IsPlayerSlotLive,battle,player))
        guest_call(ctx,PSO3_AbilityCtx_IsEntryLive,battle,g_u32(ctx,battle+BATTLE_PLAYER_CARDS+(u32)(s16)player*4));else ctx->gpr[3]=0;
}
/** Release the snapshot's per-player allocations and common buffers in their original order. */
/* 80257D20 PSO3_TCardRulerStat_Dtor: 47 original instructions. */
void port_TCardRulerStat_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TCardRulerStat);
    /* free the four per-player buffer sets */
        for(unsigned off=0;off<16;off+=4){guest_call(ctx,PSO3_SysFree_8002C634,g_u32(ctx,obj+RSTAT_BUF0+off));
            u32 array=g_u32(ctx,obj+RSTAT_BUF1+off);if(array)guest_call(ctx,PSO3_OperatorDelete_800A546C,array-0x10);
            guest_call(ctx,PSO3_SysFree_8002C634,g_u32(ctx,obj+RSTAT_BUF2+off));guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,obj+RSTAT_BUF3+off));
            guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,obj+RSTAT_BUF4+off));}
        guest_call(ctx,PSO3_SysFree_8002C634,g_u32(ctx,obj+RSTAT_BOARD));guest_call(ctx,PSO3_SysFree_8002C634,g_u32(ctx,obj+RSTAT_REC));
        guest_call(ctx,PSO3_TCardRulerClient_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,obj);
    }ctx->gpr[3]=obj;
}
/** Construct the simulation snapshot and wire five buffers per player into its assist client. */
/* 80257DDC PSO3_TCardRulerStat_Ctor: 108 original instructions. */
void port_TCardRulerStat_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCardRulerClient_Ctor);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TCardRulerStat);g_w32(ctx,obj,g_u32(ctx,SD3F(-0x6C88)));
    /* allocate the board table, the record and the assist client */
    g_w32(ctx,obj+RSTAT_BOARD,guest_call(ctx,PSO3_SysAlloc_8002C654,0x138));u32 rec=guest_call(ctx,PSO3_SysAlloc_8002C654,0x18);
    if(rec)rec=guest_call(ctx,PSO3_Stub_Nop_X,rec);g_w32(ctx,obj+RSTAT_REC,rec);
    u32 assist=guest_call(ctx,PSO3_Heap_Alloc_80134514,0xC4);if(assist)assist=guest_call(ctx,PSO3_TCardAssistClient_Ctor,assist,obj);g_w32(ctx,obj+RSTAT_ASSIST,assist);
    /* per player: allocate five buffers, register them, mirror them into the assist client */
    for(unsigned i=0;i<4;i++){u32 off=i*4;
        rec=guest_call(ctx,PSO3_SysAlloc_8002C654,0x54);if(rec)rec=guest_call(ctx,PSO3_Stub_Nop_Y,rec);g_w32(ctx,obj+RSTAT_BUF0+off,rec);
        rec=guest_call(ctx,PSO3_OperatorNew_800A5494,0x110);g_w32(ctx,obj+RSTAT_BUF1+off,guest_call(ctx,SDK___construct_new_array,rec,PSO3_Object_ClearByteF_8022F2D0,0,0x10,0x10));
        g_w32(ctx,obj+RSTAT_BUF2+off,guest_call(ctx,PSO3_SysAlloc_8002C654,0x58));g_w32(ctx,obj+RSTAT_BUF3+off,guest_call(ctx,PSO3_OperatorNew_800A5494,0x900));
        g_w32(ctx,obj+RSTAT_BUF4+off,guest_call(ctx,PSO3_OperatorNew_800A5494,0x414));
        guest_call(ctx,PSO3_Table_SetFiveFields,obj,i,g_u32(ctx,obj+RSTAT_BUF0+off),g_u32(ctx,obj+RSTAT_BUF1+off),g_u32(ctx,obj+RSTAT_BUF2+off),g_u32(ctx,obj+RSTAT_BUF3+off),g_u32(ctx,obj+RSTAT_BUF4+off));
        const unsigned source[]={0x94,0xA4,0xB4,0xC4,0xD4},target[]={0x74,0x84,0x94,0xA4,0xB4};
        for(unsigned k=0;k<5;k++)g_w32(ctx,g_u32(ctx,obj+RSTAT_ASSIST)+target[k]+off,g_u32(ctx,obj+source[k]+off));
    }
    /* publish board, record and assist client to the object */
    guest_call(ctx,PSO3_Object_StoreTriple6cB,obj,g_u32(ctx,obj+RSTAT_BOARD),g_u32(ctx,obj+RSTAT_REC),g_u32(ctx,obj+RSTAT_ASSIST));ctx->gpr[3]=obj;
}
/** Search all live players' sixteen original card slots for a handle. */
/* 8025A0E8 PSO3_Battle_FindCardSlotAnyPlayer: 50 original instructions. */
void port_Battle_FindCardSlotAnyPlayer(CPUState* ctx){
    u32 handle=ctx->gpr[3];if((s16)handle==-1){ctx->gpr[3]=0;return;}
    for(unsigned i=0;i<4;i++){u32 player=g_u32(ctx,G_PLAYER_TABLE+i*4);
        if(!player||(s32)guest_call(ctx,PSO3_Object_Get20D,player)==-1)continue;
        player=guest_call(ctx,PSO3_Battle_GetPlayerObj_801EC080,i);if(!player)continue;
        for(unsigned k=0;k<16;k++){u32 rec=player+i*PLAYER_BLOCK_STRIDE+PBLK_FIELD_CARDS_ANY+k*CARDSTATE_SIZE;
            if(g_s16(ctx,rec+CARDSTATE_CARD_REF)!=-1&&g_s16(ctx,rec+CARDSTATE_CARD_REF)==(s16)handle){ctx->gpr[3]=rec;return;}}
    }ctx->gpr[3]=0;
}
/** Mark the primary slot for removal, clear additional slots and rebuild its class ranges. */
/* 8025A20C PSO3_Battle_FindOrInitPlayerCardSlot: 58 original instructions. */
void port_Battle_FindOrInitPlayerCardSlot(CPUState* ctx){
    u32 obj=ctx->gpr[3],slots=ctx->gpr[4],count=ctx->gpr[5],sp=port_frame_enter(ctx,0x40);
    /* gather the card handles into a stack array for FindLivePlayerCardEntry */
    for(s32 i=0;i<(s32)count;i++)g_w16(ctx,sp+STK_HANDLES+(u32)i*2,g_u16(ctx,g_u32(ctx,slots+(u32)i*4)+CARDSTATE_CARD_REF));
    guest_call(ctx,PSO3_Battle_FindLivePlayerCardEntry,g_u32(ctx,obj+SIM_BATTLE),sp+STK_HANDLES,count);u32 first=g_u32(ctx,slots);
    /* mark the primary slot for removal; clear the other slots and rebuild class ranges */
    g_w32(ctx,first+CARDSTATE_FLAGS,g_u32(ctx,first+CARDSTATE_FLAGS)|BREC_FLAG_REMOVE);s32 player=(s8)g_u8(ctx,first);
    if(player!=-1){u32 block=g_u32(ctx,obj+SIM_PLAYER_BLOCKS)+(u32)player*PLAYER_BLOCK_STRIDE;
        if(!g_u32(ctx,block+PBLK_FIELD_28))g_w32(ctx,block+PBLK_FLAGS,g_u32(ctx,block+PBLK_FLAGS)|BREC_FLAG_REMOVE);
        for(s32 i=1;i<(s32)count;i++)guest_call(ctx,PSO3_CardSlotState_Init_801DEAC0,g_u32(ctx,slots+(u32)i*4));
        guest_call(ctx,PSO3_CardSlotState_CopyAndInit2,obj,(u32)(s8)g_u8(ctx,g_u32(ctx,slots)));
    }port_frame_leave(ctx,0x40);
}
/* 8025A52C PSO3_CardSlotState_CopyAndInit2: 23 original instructions. */
void port_CardSlotState_CopyAndInit2(CPUState* ctx){
    u32 obj=ctx->gpr[3],base=g_u32(ctx,obj+SIM_PLAYER_BLOCKS)+(u32)(s16)ctx->gpr[4]*PLAYER_BLOCK_STRIDE+PBLK_SC_STATE;
    guest_call(ctx,PSO3_CardSlotState_CopyAndInit,obj,base,1,6);guest_call(ctx,PSO3_CardSlotState_CopyAndInit,obj,base,7,8);
}
/** Collect the SC and eight field cards whose movement rules permit movement. */
/* 8025A588 PSO3_Card_CanMove_Thunk: 45 original instructions. */
void port_Card_CanMove_Thunk(CPUState* ctx){
    u32 obj=ctx->gpr[3],out=ctx->gpr[4],player=(u32)(s16)g_u32(ctx,obj+SIM_PLAYER);
    u32 base=g_u32(ctx,obj+SIM_PLAYER_BLOCKS)+player*PLAYER_BLOCK_STRIDE,count=0;
    /* the Story Character first, then the eight field cards */
    if(guest_call(ctx,PSO3_Card_CanMove_80273CE8,g_u32(ctx,obj+SIM_BATTLE),player,(u32)g_s16(ctx,base+PBLK_SC_REF),0))g_w32(ctx,out+4*count++,base+PBLK_SC_STATE);
    for(unsigned i=0;i<8;i++){u32 rec=base+PBLK_FIELD_CARDS+i*CARDSTATE_SIZE;
        if(guest_call(ctx,PSO3_Card_CanMove_80273CE8,g_u32(ctx,obj+SIM_BATTLE),player,(u32)g_s16(ctx,rec+CARDSTATE_CARD_REF),0))g_w32(ctx,out+4*count++,rec);}
    ctx->gpr[3]=count;
}
/** Collect playable hand slots for the active player. */
/* 8025A63C PSO3_Card_ValidateSet_Thunk: 36 original instructions. */
void port_Card_ValidateSet_Thunk(CPUState* ctx){
    u32 obj=ctx->gpr[3],out=ctx->gpr[4],player=(u32)(s16)g_u32(ctx,obj+SIM_PLAYER),base=g_u32(ctx,obj+SIM_PLAYER_BLOCKS)+player*PLAYER_BLOCK_STRIDE+PBLK_HAND,count=0;
    for(unsigned i=0;i<6;i++){u32 rec=base+i*CARDSTATE_SIZE;
        if(!guest_call(ctx,PSO3_Card_ValidateSet,g_u32(ctx,obj+SIM_BATTLE),player,(u32)g_s16(ctx,rec+CARDSTATE_CARD_REF),0,0xFFFFFFFF))g_w32(ctx,out+4*count++,rec);}
    ctx->gpr[3]=count;
}
/* 8025AD98 PSO3_TCardAI_TickCountdown60_s7: 9 original instructions. */
void port_TCardAI_TickCountdown60_s7(CPUState* ctx){guest_call(ctx,PSO3_TCardAI_TickCountdown,ctx->gpr[3],60);}
/** Attach a newly initialized owned task to the active player's AI task slot. */
/* 8025B3B4 PSO3_OwnedTask_CreateForActiveAction: 26 original instructions. */
void port_OwnedTask_CreateForActiveAction(CPUState* ctx){
    u32 obj=ctx->gpr[3],owner=ctx->gpr[4];guest_call(ctx,PSO3_OwnedTask_Create);g_w32(ctx,obj+OWNED_VTABLE,VTABLE_OwnedTask_8047D910);
    u32 active=guest_call(ctx,PSO3_ActionList_FindActive,owner),seat=guest_call(ctx,PSO3_Card_GetSeatIndex_801DD2DC,active),task=guest_call(ctx,PSO3_Table_GetSlot1cB,seat);
    g_w32(ctx,obj+OWNED_TASK,task);if(task)guest_call(ctx,PSO3_Object_Set38,task,obj);ctx->gpr[3]=obj;
}
/* 8026377C PSO3_TCAeLayDice_Create: 20 original instructions. */
void port_TCAeLayDice_Create(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],obj=guest_call(ctx,PSO3_SysAlloc_8002C654,LAYDICE_SIZE);if(obj)obj=guest_call(ctx,PSO3_TCAeLayDice_Ctor,obj,a,b);ctx->gpr[3]=obj;
}
/* 802639F8 PSO3_TCAeLayDice_Dtor: 34 original instructions. */
void port_TCAeLayDice_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+LAYDICE_VTABLE,VTABLE_LAYDICE_8047DB10);u32 child=g_u32(ctx,obj+LAYDICE_CHILD);
        if(child){guest_call(ctx,g_u32(ctx,g_u32(ctx,child)+8),child,1);g_w32(ctx,obj+LAYDICE_CHILD,0);}
        guest_call(ctx,PSO3_TCAeFrm_Dtor,obj,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}ctx->gpr[3]=obj;
}
/* 80263A80 PSO3_TCAeLayDice_Ctor: 32 original instructions. */
void port_TCAeLayDice_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TCAeFrm_Ctor);g_w32(ctx,obj+LAYDICE_VTABLE,VTABLE_LAYDICE_8047DB10);guest_call(ctx,PSO3_TCFrameItem_SetClassName,obj,obj,LAYDICE_CLASS_NAME);
    g_w32(ctx,obj+LAYDICE_FIELD_D8,0);g_w32(ctx,obj+LAYDICE_FIELD_DC,0);g_w32(ctx,obj+LAYDICE_FIELD_E0,0);guest_call(ctx,PSO3_TCAeFrm_SetHighlight,obj,0,0);g_w32(ctx,obj+LAYDICE_CHILD,0);ctx->gpr[3]=obj;
}
/* 802683AC PSO3_TBattleCamera_Dtor: 22 original instructions. */
void port_TBattleCamera_Dtor(CPUState* ctx){destroy3f(ctx,VTABLE_TBattleCamera_8047DCC0,PSO3_TObject_Dtor);}
/** Construct an orbit camera from the supplied configuration and initial projection constants. */
/* 80268404 PSO3_TBattleCamera_Create: 47 original instructions. */
void port_TBattleCamera_Create(CPUState* ctx){
    u32 obj=ctx->gpr[3],target=ctx->gpr[5],config=ctx->gpr[6];guest_call(ctx,PSO3_TObject_Ctor_80134A60);
    g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TBattleCamera_8047DCC0);guest_call(ctx,PSO3_Struct30_CopyMixed3,obj+BCAM_CONFIG,config);g_w32(ctx,obj+BCAM_TARGET,target);
    g_w32(ctx,obj+BCAM_FIELD_94,0);g_w32(ctx,obj+BCAM_FIELD_98,0);g_w32(ctx,obj+BCAM_FIELD_A8,0);g_w32(ctx,obj+BCAM_FIELD_B4,0);
    set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-BCAM_CP_ZERO));store_fpr_f32(ctx,obj+BCAM_FIELD_9C,0);store_fpr_f32(ctx,obj+BCAM_FIELD_A0,0);store_fpr_f32(ctx,obj+BCAM_FIELD_A4,0);
    guest_call(ctx,SDK_memset,obj+BCAM_VEC_70,0,12);guest_call(ctx,SDK_memset,obj+BCAM_VEC_7C,0,12);
    set_fpr_single(ctx,1,g_f32(ctx,SD3F(-BCAM_SD_180)));set_fpr_single(ctx,0,g_f32(ctx,GUEST_R2-BCAM_CP_NEG100));store_fpr_f32(ctx,obj+BCAM_ANGLE_AC,1);
    set_fpr_single(ctx,1,g_f32(ctx,SD3F(-BCAM_SD_90)));store_fpr_f32(ctx,obj+BCAM_ANGLE_B0,1);store_fpr_f32(ctx,obj+BCAM_FIELD_1C,0);store_fpr_f32(ctx,obj+BCAM_FIELD_20,0);
    guest_call(ctx,PSO3_TBattleCamera_UpdateOrbitCamera,obj);ctx->gpr[3]=obj;
}
/* 80268738 PSO3_TBattleCamera_CreateWithVec3: 19 original instructions. */
void port_TBattleCamera_CreateWithVec3(CPUState* ctx){
    u32 obj=ctx->gpr[3],config=ctx->gpr[6];guest_call(ctx,PSO3_TBattleCamera_Create);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TBattleCamera_8047DCE0);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,obj+BCAM_VEC_B8,config+BCAM_CONFIG);ctx->gpr[3]=obj;
}
/* 802697AC PSO3_TCardAssistBase_Dtor: 22 original instructions. */
void port_TCardAssistBase_Dtor(CPUState* ctx){destroy3f(ctx,VTABLE_TCardAssistBase_8047DEBC,PSO3_TObject_Dtor);}
/** Initialize all nine assist-client pointer arrays without disturbing the gaps between them. */
/* 80269804 PSO3_TCardAssistBase_Ctor: 41 original instructions. */
void port_TCardAssistBase_Ctor(CPUState* ctx){
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60);g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TCardAssistBase_8047DEBC);
    const unsigned arrays[]={0x74,0x84,0x94,0xA4,0xB4,0x1C,0x2C,0x50,0x60};
    for(unsigned i=0;i<4;i++)for(unsigned j=0;j<9;j++)g_w32(ctx,obj+arrays[j]+i*4,0);
    g_w32(ctx,obj+ASSIST_FIELD_70,0);ctx->gpr[3]=obj;
}
/* 8026B6C0 PSO3_TDiceFrameAnim_Dtor: 32 original instructions. */
void port_TDiceFrameAnim_Dtor(CPUState* ctx){
    u32 obj=ctx->gpr[3],flag=ctx->gpr[4];if(obj){g_w32(ctx,obj+DICEANIM_VTABLE,VTABLE_TDiceFrameAnim_8047E020);u32 child=g_u32(ctx,obj+DICEANIM_CHILD);
        if(child){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,child);g_w32(ctx,obj+DICEANIM_CHILD,0);}
        guest_call(ctx,PSO3_SysFree_Thunk23_80214764,obj+DICEANIM_LIST,0xFFFFFFFF);guest_call(ctx,PSO3_TCAeFrm_Dtor,obj,0);
        if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,obj);}ctx->gpr[3]=obj;
}
/* 8026B7E4 PSO3_TCardAssistClient_Dtor: 22 original instructions. */
void port_TCardAssistClient_Dtor(CPUState* ctx){destroy3f(ctx,VTABLE_TCardAssistClient,PSO3_TCardAssistBase_Dtor);}
