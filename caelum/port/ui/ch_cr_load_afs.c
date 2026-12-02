/* Batch20: shared PAL menu windows, character assets, mesh collectors and battle UI. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
enum { VTABLE20=0x18, AFS_HANDLE20=0x1C, AFS_BUFFER20=0x28,
       AFS_STATE20=0x2C, AFS_VTABLE20=VTABLE_TChCrLoadAfs, MENU_VTABLE20=VTABLE_TWindowMenu };

/* Field offsets of the objects handled in this file. */
enum {
    /* TCFrameItem (a registered UI frame) */
    TCFI_OWNER=0x20, TCFI_RECT=0x24, TCFI_TABLE_KEY=0x28, TCFI_SLOT=0x2A, TCFI_REGISTERED=0x6C,
    /* TCardTexLoad (card texture loader) */
    CTEX_COMPRESSED=0x20, CTEX_STATE=0x24, CTEX_ARAM_FLAG=0x25, CTEX_GVR=0x30, CTEX_ARAM_ID=0x48, CTEX_BYTES=0x4C,
    /* TChCrLoadAfs (AFS loader): the shared names above, plus */
    AFS_ARCHIVE=0x20, AFS_ENTRY=0x24, AFS_TIMEOUT=0x34,
    /* TChCrLoadReq / TChCrLoadAfsTextureReq */
    REQ_STATE=0x60, REQ_TIMEOUT=0x64, TEXREQ_STATUS=0x28, TEXREQ_STATE=0x2C,
    /* TChCrLoadGmNjReq */
    GMNJ_CHAR=0x24, GMNJ_STATE=0x2C, GMNJ_LIST_A=0x60, GMNJ_LIST_B=0x64, GMNJ_MODEL=0x68, GMNJ_TIMEOUT=0x74,
    /* mesh node / record tree */
    MESH_RECORDS=0x04, MESH_CHILD=0x2C, MESH_SIBLING=0x30,
    /* mesh record list header */
    MLIST_ENTRIES=0x00, MLIST_ATTRS_A=0x08, MLIST_ATTRS_B=0x0C,
    /* mesh collector (IndexedMesh) */
    MC_ITEM_COUNT=0x00, MC_RECORD_COUNT=0x04, MC_RECORD_BUF=0x08, MC_INDEX_BUF=0x0C,
    /* TObjCardCityDoor */
    DOOR_STATE=0xAC, DOOR_TARGET=0xB0, DOOR_POS=0xB4, DOOR_DATA=0xB8,
    /* TCCAdGetCard (reward screen) */
    GETCARD_LAYER=0x74, GETCARD_PANEL_A=0x78, GETCARD_PANEL_B=0x84, GETCARD_PANEL_C=0x8C, GETCARD_PARENT=0x64,
    /* TIconList */
    ICONLIST_VTABLE_BASE=0x88, ICONLIST_ICONS=0xD8,
    /* TTimeOutMain */
    TIMEOUT_WINDOW=0x11C, TIMEOUT_STATE=0x124, TIMEOUT_DELAY=0x128,
    /* TWindowMenu */
    WMENU_FLAGS=0x74, WMENU_SELECTED=0x7C, WMENU_ENTRIES=0x84, WMENU_WIDGET_A=0x88, WMENU_WIDGET_B=0x90,
    /* timed sound object */
    SND_TIMER=0x1C, SND_HAS_POS=0x1E, SND_ID=0x20, SND_POS=0x24,
    /* TCCAdBattleResult_Team */
    TEAMRES_DEP=0x60, TEAMRES_STATE=0x34, TEAMRES_LAYOUT=0x70,
    /* TCFrameItem / TWindowMenu: same names as the other port files */
    FRM_PARAM=0x50, FRM_COLOR=0x54, FRM_COLOR_BASE=0x58, FRM_POS=0x5C, FRM_STEPS=0x68, FRM_OWNER=0x70, FRM_OWNER2=0x74,
    FRM_ALPHA=0x78, FRM_RISE=0x7C, FRM_RISE_VEL=0x80, FRM_RISE_ACCEL=0x84, FRM_HELPER_VT=0x88, FRM_HIGHLIGHT_OFF=0x8C, FRM_TARGET_POS=0x40,
    WIN_FILL_INDEX=0x76, WIN_CURSOR=0x78, WIN_ENTRY_COUNT=0x7A, MENU_WARMUP=0x8C, MENU_SENDER_SLOT=0x20
};
/* Guest addresses used by name below. */
#define HANDLER_TABLES        G_TABLE_SCENE_HANDLERS  /* u32[subscene]: sentinel (-1) terminated 16-byte handler records */
#define TCARDTEX_SCRATCH_KEY  G_TCARDTEX_SCRATCH_KEY  /* 3 words: the scratch-buffer key */
#define TCFRAME_VTABLE_WORD   G_TCFRAME_VTABLE_WORD  /* value stored at TCFrameItem+0x88 */
#define TCFRAME_CLASS_NAME    G_TCFRAME_CLASS_NAME  /* class-name argument of TCFrameItem_SetClassName */
#define AFS_METHODS           G_AFS_METHODS  /* TChCrLoadAfs member-function descriptors (0x30 bytes, copied after) */
#define AFS_STATE_TABLE       G_AFS_STATE_TABLE  /* TChCrLoadAfs state -> member function (12 bytes each) */
#define LOADREQ_METHODS       G_LOADREQ_METHODS  /* TChCrLoadReq descriptors (0x24 bytes) */
#define LOADREQ_STATE_TABLE   G_LOADREQ_STATE_TABLE  /* TChCrLoadReq state -> member function (12 bytes each) */
#define TEXREQ_METHODS        G_TEXREQ_METHODS  /* TChCrLoadAfsTextureReq descriptors (0x24 bytes) */
#define TEXREQ_STATE_TABLE    G_TEXREQ_STATE_TABLE  /* TChCrLoadAfsTextureReq state -> member function */
#define SOUNDOBJ_VTABLE       G_TIMER_DELETE_D_VT  /* vtable of the timed sound object */
#define ICONLIST_VTABLE       G_ICONFRM_VTABLE  /* TIconList vtable written while destroying */
#define WINDOWMENU_BASE_ARG   G_WINDOWMENU_BASE_ARG  /* second argument of TWindowAdditionEx_Ctor */
#define SE_CONFIRM            0x51424     /* sound effect: confirm */
#define SE_INVALID            0x51437     /* sound effect: invalid choice */
#define GETCARD_FLAG_FADE     0xFF333333  /* info text colour argument (ARGB) */
static u32 virtual_method(CPUState* ctx,u32 object,u32 field,u32 slot){return g_u32(ctx,g_u32(ctx,object+field)+slot);}
static void set_fpr(CPUState* ctx,double value){ctx->fpr[1]=value;ctx->ps1[1]=value;}
/* Copy each method descriptor's original words before publishing its mutable table. */
static void init_methods20(CPUState* ctx,u32 table,u32 bytes,u32 flag){
    if(!g_s8(ctx,flag)){
        u32 words[12];for(u32 i=0;i<bytes/4;i++)words[i]=g_u32(ctx,table+i*4);
        for(u32 i=0;i<bytes/4;i++)g_w32(ctx,table+bytes+i*4,words[i]);g_w8(ctx,flag,1);
    }
}

/* TCFrameItem fields (named in readability round 3). */
enum {
    FRM_POS_Y = 0x60,   /* f32 y of the current position (FRM_POS vec3) */
    FRM_TARGET_POS_Y = 0x44,   /* f32 y of the target position (FRM_TARGET_POS vec3) */
    FRM_POS_Z = 0x64,   /* f32 z of the current position (FRM_POS vec3) */
    FRM_TARGET_POS_Z = 0x48,   /* f32 z of the target position (FRM_TARGET_POS vec3) */
};

/** 802131D8 PSO3_TCFrameItem_Ctor (67 instructions, including adjacent stubs).
 * r3=frame,r4=owner,r5=optional rect descriptor. Initialize frame identity, transforms
 * and registration, then register a nonzero signed slot in its owner's frame table. */
void port_TCFrameItem_Ctor(CPUState* ctx){
    /* Class identity, then clear the state words (several default to the constant-pool zero). */
    u32 frame=ctx->gpr[3],owner=ctx->gpr[4],rect=ctx->gpr[5];
    g_w32(ctx,frame+FRM_HELPER_VT,TCFRAME_VTABLE_WORD);guest_call(ctx,PSO3_TCFrameItem_SetClassName,frame,frame,TCFRAME_CLASS_NAME);
    g_w32(ctx,frame+FRM_COLOR,0);g_w32(ctx,frame+FRM_COLOR_BASE,0xFFFFFFFFu);g_w32(ctx,frame+TCFI_REGISTERED,0);
    u32 zero=g_u32(ctx,GUEST_R2-0x4364);g_w32(ctx,frame+FRM_RISE,zero);g_w32(ctx,frame+FRM_RISE_VEL,zero);
    g_w32(ctx,frame+FRM_STEPS,0);g_w32(ctx,frame+FRM_RISE_ACCEL,zero);g_w32(ctx,frame+FRM_HIGHLIGHT_OFF,0);
    g_w32(ctx,frame+FRM_OWNER,0);g_w32(ctx,frame+FRM_OWNER2,0);g_w32(ctx,frame+TCFI_OWNER,owner);
    /* Copy the rect descriptor, or zero the rect when none was given. */
    if(rect)guest_call(ctx,PSO3_Struct30_CopyMixed2,frame+TCFI_RECT,rect);else guest_call(ctx,PSO3_Mem_ZeroThunkR,frame+TCFI_RECT);
    g_w32(ctx,frame+FRM_POS,g_u32(ctx,frame+FRM_TARGET_POS));g_w32(ctx,frame+FRM_POS_Y,g_u32(ctx,frame+FRM_TARGET_POS_Y));
    g_w32(ctx,frame+FRM_POS_Z,g_u32(ctx,frame+FRM_TARGET_POS_Z));s32 slot=g_s16(ctx,frame+TCFI_SLOT);
    /* A nonzero slot registers the frame in its owner's frame table. */
    if(slot){u32 host=guest_call(ctx,PSO3_TCFrameItem_Get_20_80201DA0,frame);
        guest_call(ctx,PSO3_Object_Store6330,host,(u32)g_s16(ctx,frame+TCFI_TABLE_KEY),(u32)slot,frame);g_w32(ctx,frame+TCFI_REGISTERED,1);}
    g_w32(ctx,frame+FRM_ALPHA,g_u32(ctx,frame+FRM_PARAM));ctx->gpr[3]=frame;
}

/** 80227C04 PSO3_TCardTexLoad_DecodeAndUpload (66 instructions).
 * r3=card loader. Acquire keyed scratch, optionally cache compressed data in ARAM,
 * PRS-decode and upload its GVM, wait for pending ARAM work, then release scratch.
 * Texture/GX, allocation and file-cache effects must stay in this order. */
void port_TCardTexLoad_DecodeAndUpload(CPUState* ctx){
    u32 loader=ctx->gpr[3],sp=port_frame_enter(ctx,0x30),key[3];
    for(u32 i=0;i<3;i++)key[i]=g_u32(ctx,TCARDTEX_SCRATCH_KEY+i*4);
    for(u32 i=0;i<3;i++)g_w32(ctx,sp+8+i*4,key[i]);
    /* Take the keyed scratch buffer; if none is free, release the loader instead. */
    u32 scratch=guest_call(ctx,PSO3_TmpBuf_Alloc,sp+8);
    if(scratch){
        /* Optionally cache the compressed data in ARAM first. */
        int pending=0;s32 bytes=g_s32(ctx,loader+CTEX_BYTES);
        if(g_s8(ctx,loader+CTEX_ARAM_FLAG)&&bytes>=0)
            pending=guest_call(ctx,PSO3_CardTexAram_StoreEntry_ThunkA,0,g_u32(ctx,loader+CTEX_ARAM_ID)&0xFFFF,g_u32(ctx,loader+CTEX_COMPRESSED),(u32)bytes,0)!=0;
        /* Decode the PRS data into the scratch buffer and upload it as a GVM texture. */
        guest_call(ctx,PSO3_PRS_Decompress,g_u32(ctx,loader+CTEX_COMPRESSED),scratch);
        u32 uploaded=guest_call(ctx,PSO3_Gvr_UploadToGX_8038C7E0,scratch,loader+CTEX_GVR);
        if(uploaded==1){
            g_w8(ctx,loader+CTEX_STATE,2);if(pending)guest_call(ctx,PSO3_Object_PollLoop);
            u32 compressed=g_u32(ctx,loader+CTEX_COMPRESSED);
            if(compressed){guest_call(ctx,PSO3_OperatorDelete_800A546C,compressed);g_w32(ctx,loader+CTEX_COMPRESSED,0);}
        }else if(pending)guest_call(ctx,PSO3_Object_PollLoop);
        guest_call(ctx,PSO3_TmpBuf_ReleaseByKey,sp+8);
    }else guest_call(ctx,PSO3_TCardTexLoad_Release,loader);
    port_frame_leave(ctx,0x30);
}

/** 80259308 PSO3_GridRegion_PopCount (32 instructions).
 * r3=16-row bit grid. Count the sixteen tested bits of every nonzero row in order. */
void port_GridRegion_PopCount(CPUState* ctx){
    u32 grid=ctx->gpr[3],count=0;
    for(u32 y=0;y<16;y++)if(g_u32(ctx,grid+y*4))
        for(u32 x=0;x<16;x++)if(guest_call(ctx,PSO3_GridRegion_TestBit,grid,x,y))count++;
    ctx->gpr[3]=count;
}

/** 80124FB8 PSO3_Handler_FindById (34 instructions).
 * r3=id record,r4=output. Scan the current subscene's sentinel-terminated handlers,
 * copy the matching record and return its index, otherwise return -1. */
void port_Handler_FindById(CPUState* ctx){
    u32 query=ctx->gpr[3],output=ctx->gpr[4],sub=guest_call(ctx,PSO3_Scene_GetCurrentSub_8011BAB0);
    u32 base=g_u32(ctx,HANDLER_TABLES+sub*4),entry=base,index=0;
    if(base)while(g_s16(ctx,entry)!=-1){
        if(g_s16(ctx,entry)==g_s16(ctx,query)){guest_call(ctx,PSO3_Record_CopyS16WordFloat,output,entry);ctx->gpr[3]=index;return;}
        entry+=16;index++;
    }
    ctx->gpr[3]=0xFFFFFFFFu;
}

/** 80184244 PSO3_TChCrLoadAfs_Update (54 instructions).
 * r3=AFS loader. Decrement its timeout, enter error state3 below zero, otherwise
 * initialize and dispatch its four guest member-function descriptors. */
void port_TChCrLoadAfs_Update(CPUState* ctx){
    /* Count down the deadline; running out is the error state. */
    u32 loader=ctx->gpr[3],ticks=g_u32(ctx,loader+AFS_TIMEOUT)-1;g_w32(ctx,loader+AFS_TIMEOUT,ticks);
    if((s32)ticks<0){g_w32(ctx,loader+AFS_STATE20,3);return;}
    /* Dispatch the member function for the current state. */
    init_methods20(ctx,AFS_METHODS,0x30,G_CHCR_AFS_METHODS_INIT_DONE);
    ctx->gpr[12]=AFS_STATE_TABLE+g_u32(ctx,loader+AFS_STATE20)*12;guest_call(ctx,SDK___ptmf_scall,loader);
}

/** 80185944 PSO3_TChCrLoadReq_Update (47 instructions).
 * r3=character request. Delete on timeout<=0, otherwise initialize its three member
 * descriptors and dispatch the request's current state. */
void port_TChCrLoadReq_Update(CPUState* ctx){
    u32 request=ctx->gpr[3],ticks=g_u32(ctx,request+REQ_TIMEOUT)-1;g_w32(ctx,request+REQ_TIMEOUT,ticks);
    if((s32)ticks<=0){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,request);return;}
    init_methods20(ctx,LOADREQ_METHODS,0x24,G_CHCR_LOADREQ_METHODS_INIT_FLAG);
    ctx->gpr[12]=LOADREQ_STATE_TABLE+g_u32(ctx,request+REQ_STATE)*12;guest_call(ctx,SDK___ptmf_scall,request);
}

/** 801841A8 PSO3_LoadAfsAssetNoOpen (39 instructions).
 * r3=loader. Acquire the shared load slot, open its AFS entry, allocate sector-aligned
 * storage and begin asynchronous reading. Set state1 on success, state3 on failure. */
void port_LoadAfsAssetNoOpen(CPUState* ctx){
    u32 loader=ctx->gpr[3];if(!guest_call(ctx,PSO3_Object_TryAcquireAndSet,loader))return;
    u32 file=guest_call(ctx,SDK_ADXF_OpenAfs,g_u32(ctx,loader+AFS_ARCHIVE),g_u32(ctx,loader+AFS_ENTRY));g_w32(ctx,loader+AFS_HANDLE20,file);
    if(!file){g_w32(ctx,loader+AFS_STATE20,3);return;}
    /* Size the file in 2048-byte sectors, allocate a buffer and start the async read. */
    u32 sectors=guest_call(ctx,SDK_ADXF_GetFsizeSct,g_u32(ctx,loader+AFS_HANDLE20));
    u32 buffer=guest_call(ctx,PSO3_SysAlloc2_8002C6BC,sectors<<11 /* sector size 0x800 */);g_w32(ctx,loader+AFS_BUFFER20,buffer);
    if(!buffer){g_w32(ctx,loader+AFS_STATE20,3);return;}
    guest_call(ctx,SDK_ADXF_ReadNw,g_u32(ctx,loader+AFS_HANDLE20),sectors,g_u32(ctx,loader+AFS_BUFFER20));
    g_w32(ctx,loader+AFS_STATE20,1);
}

/* Battle fields (named in readability round 3). */
enum {
    BATTLE_PLAYER_CARDS = 0x2C,   /* ptr[4] per player: the player's card entry list */
    BATTLE_PLAYER_RES = 0x1C,   /* ptr[4] per player: record whose s8 +2 is the unit pool */
    PLAYER_RES_CARD_IDS = 0x2A,   /* s16[16] short card ids copied from the first word of the card records */
};

/** 80257AC8 PSO3_RecordList_CompactSlot (36 instructions).
 * r3=card manager,r4=signed player slot. Compact six hand and eight field records,
 * then copy sixteen leading card identifiers into the player's short-id array. */
void port_RecordList_CompactSlot(CPUState* ctx){
    u32 manager=ctx->gpr[3];s32 slot=(s16)ctx->gpr[4];if(slot<0||slot>=4)return;
    u32 player=manager+(u32)slot*4,records=g_u32(ctx,player+BATTLE_PLAYER_CARDS);
    guest_call(ctx,PSO3_RecordList_CompactNonNull,manager,records+0x10,6);guest_call(ctx,PSO3_RecordList_CompactNonNull,manager,records+0x70,8);
    u32 output=g_u32(ctx,player+BATTLE_PLAYER_RES)+PLAYER_RES_CARD_IDS;records=g_u32(ctx,player+BATTLE_PLAYER_CARDS);
    for(u32 i=0;i<16;i++)g_w16(ctx,output+i*2,(u32)g_s16(ctx,records+i*16));
}

/** 80155A0C PSO3_ShortCut_GetWidgetPos (43 instructions).
 * r3=signed byte button index,r4=shortcut entry index. Choose the counter widget,
 * or normal/submenu shortcut widget, and return its position pointer; zero if missing. */
void port_ShortCut_GetWidgetPos(CPUState* ctx){
    s32 button=(s8)ctx->gpr[3];u32 index=ctx->gpr[4];
    u32 player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,G_GAME_HUD_SEAT));
    if(player&&guest_call(ctx,PSO3_Lobby_IsCounterFree,player)){guest_call(ctx,PSO3_UiLayout_GetWidgetPos,(u32)(button+0x53) /* counter widget base 0x53 */);return;}
    u32 entry=guest_call(ctx,PSO3_ShortCut_GetEntry,index);if(!entry){ctx->gpr[3]=0;return;}
    u32 widget=0x44;if(guest_call(ctx,PSO3_Object_QuerySub24B,entry))widget=0x4E;
    else if(guest_call(ctx,PSO3_Object_QuerySub24,entry))widget=0x49;
    guest_call(ctx,PSO3_UiLayout_GetWidgetPos,widget+(u32)button);
}

/** 80184894 PSO3_TChCrLoadAfsTextureReq_Update (54 instructions).
 * r3=texture request. Ignore completed/timed-out requests, initialize three member
 * descriptors, delete invalid states, otherwise dispatch the current load state. */
void port_TChCrLoadAfsTextureReq_Update(CPUState* ctx){
    u32 request=ctx->gpr[3];if(g_s32(ctx,request+TEXREQ_STATUS)==1)return;
    u32 ticks=g_u32(ctx,request+REQ_TIMEOUT)-1;g_w32(ctx,request+REQ_TIMEOUT,ticks);if((s32)ticks<=0)return;
    init_methods20(ctx,TEXREQ_METHODS,0x24,G_CHCR_TEXREQ_METHODS_INIT_DONE);
    u32 state=g_u32(ctx,request+TEXREQ_STATE);if((s32)state<0||state>=3){guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,request);return;}
    ctx->gpr[12]=TEXREQ_STATE_TABLE+state*12;guest_call(ctx,SDK___ptmf_scall,request);
}

/** 801B36F0 PSO3_List_SumCountsIfMatch (50 instructions).
 * r3=counts,r4=mesh record list,r5=short match value. If either attribute list matches,
 * count type5/6 records and their unsigned-short item counts until sentinel0xFF. */
void port_List_SumCountsIfMatch(CPUState* ctx){
    u32 counts=ctx->gpr[3],list=ctx->gpr[4],value=ctx->gpr[5]&0xFFFF;int match=0;
    u32 attributes=g_u32(ctx,list+MLIST_ATTRS_A);if(attributes&&guest_call(ctx,PSO3_List_TestType8Value,attributes,value)==1)match=1;
    attributes=g_u32(ctx,list+MLIST_ATTRS_B);if(attributes&&guest_call(ctx,PSO3_List_TestType8Value,attributes,value)==1)match=1;
    if(match)for(u32 entry=g_u32(ctx,list+MLIST_ENTRIES);entry;entry+=16){
        u32 kind=g_u8(ctx,entry);if(kind==255)break;
        if(kind==5||kind==6){u32 count=g_u32(ctx,counts+MC_RECORD_COUNT),items=g_u16(ctx,entry+2);
            g_w32(ctx,counts+MC_RECORD_COUNT,count+1);g_w32(ctx,counts+MC_ITEM_COUNT,g_u32(ctx,counts+MC_ITEM_COUNT)+items);}
    }
}

/** 801B3684 PSO3_Tree_SumCountsIfMatch (27 instructions).
 * r3=counts,r4=mesh node,r5=match value. Visit node records, child subtree, then sibling
 * in that order. Requires a valid acyclic tree and nonnull initial node. */
void port_Tree_SumCountsIfMatch(CPUState* ctx){
    u32 counts=ctx->gpr[3],node=ctx->gpr[4],value=ctx->gpr[5];
    do{u32 records=g_u32(ctx,node+MESH_RECORDS);if(records)guest_call(ctx,PSO3_List_SumCountsIfMatch,counts,records,value);
        u32 child=g_u32(ctx,node+MESH_CHILD);if(child)guest_call(ctx,PSO3_Tree_SumCountsIfMatch,counts,child,value);
        node=g_u32(ctx,node+MESH_SIBLING);
    }while(node);
}

/** 801B34FC PSO3_IndexedMesh_WalkAndCollect (27 instructions).
 * r3=mesh collector,r4=node,r5=match value. Append matching node records, recurse
 * into children, then visit siblings, preserving original traversal order. */
void port_IndexedMesh_WalkAndCollect(CPUState* ctx){
    u32 collector=ctx->gpr[3],node=ctx->gpr[4],value=ctx->gpr[5];
    do{u32 records=g_u32(ctx,node+MESH_RECORDS);if(records)guest_call(ctx,PSO3_IndexedMesh_AppendRecord,collector,records,value);
        u32 child=g_u32(ctx,node+MESH_CHILD);if(child)guest_call(ctx,PSO3_IndexedMesh_WalkAndCollect,collector,child,value);
        node=g_u32(ctx,node+MESH_SIBLING);
    }while(node);
}

/** 801B3944 PSO3_IndexedMesh_Ctor (41 instructions).
 * r3=collector,r4=tree,r5=match value. Count matching records, allocate record/index
 * buffers, publish their write cursors, collect the tree, and clear output short state. */
void port_IndexedMesh_Ctor(CPUState* ctx){
    u32 collector=ctx->gpr[3],tree=ctx->gpr[4],value=ctx->gpr[5];
    /* Count the matching records and items. */
    g_w32(ctx,collector+MC_RECORD_COUNT,0);g_w32(ctx,collector+MC_ITEM_COUNT,0);guest_call(ctx,PSO3_Tree_SumCountsIfMatch,collector,tree,value);
    g_w32(ctx,collector+MC_RECORD_BUF,0);g_w32(ctx,collector+MC_INDEX_BUF,0);
    /* With any records: allocate 8-byte record and 4-byte index storage, publish the write cursors, collect. */
    if(g_s32(ctx,collector+MC_RECORD_COUNT)>0){
        g_w32(ctx,collector+MC_RECORD_BUF,guest_call(ctx,PSO3_OperatorNew_800A5494,g_u32(ctx,collector+MC_RECORD_COUNT)*8));
        g_w32(ctx,collector+MC_INDEX_BUF,guest_call(ctx,PSO3_OperatorNew_800A5494,g_u32(ctx,collector+MC_ITEM_COUNT)*4));
        g_w32(ctx,G_INDEXED_MESH_RECORD_WRITE_CURSOR,g_u32(ctx,collector+MC_RECORD_BUF));g_w32(ctx,G_INDEXED_MESH_INDEX_WRITE_CURSOR,g_u32(ctx,collector+MC_INDEX_BUF));
        guest_call(ctx,PSO3_IndexedMesh_WalkAndCollect,collector,tree,value);
    }
    g_w16(ctx,collector+0x10,0);g_w16(ctx,collector+0x12,0);ctx->gpr[3]=collector;
}

/** 801B38D0 PSO3_TwoBufferObj_Dtor (29 instructions).
 * r3=collector,r4=delete flag. Free index then record storage, optionally free the
 * object for a positive signed short flag; return its original address. */
void port_TwoBufferObj_Dtor(CPUState* ctx){
    u32 collector=ctx->gpr[3],flag=ctx->gpr[4];if(collector){
        u32 buffer=g_u32(ctx,collector+MC_INDEX_BUF);if(buffer){guest_call(ctx,PSO3_OperatorDelete_800A546C,buffer);g_w32(ctx,collector+MC_INDEX_BUF,0);}
        buffer=g_u32(ctx,collector+MC_RECORD_BUF);if(buffer){guest_call(ctx,PSO3_OperatorDelete_800A546C,buffer);g_w32(ctx,collector+MC_RECORD_BUF,0);}
        if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,collector);}
    ctx->gpr[3]=collector;
}

/** 80184E30 PSO3_TChCrLoadGmNjReq_StartLoad (39 instructions).
 * r3=model request. Acquire shared resources, allocate a model and its character-part
 * arena, construct its lists, then start state1 with a 300-tick timeout on success. */
void port_TChCrLoadGmNjReq_StartLoad(CPUState* ctx){
    u32 request=ctx->gpr[3];if(!guest_call(ctx,PSO3_GetGlobal5DDC_8001B7E0)||!guest_call(ctx,PSO3_Object_TrySetFlag6c,request))return;
    u32 model=guest_call(ctx,PSO3_SysAlloc_8002C654,0x444);
    if(model){u32 arena=guest_call(ctx,PSO3_ChrPartArena_Alloc_Thunk,g_u32(ctx,request+GMNJ_CHAR));
        model=guest_call(ctx,PSO3_TBinModel_CtorLoadLists,model,6,request+GMNJ_LIST_A,request+GMNJ_LIST_B,0,0,arena);}
    g_w32(ctx,request+GMNJ_MODEL,model);if(model){g_w32(ctx,request+GMNJ_TIMEOUT,300);g_w32(ctx,request+GMNJ_STATE,1);}
}

/** 800B93C0 PSO3_TObjCardCityDoor_StateOpening (39 instructions).
 * r3=door. Reverse to closing if out of range, otherwise advance its single-precision
 * opening position, clamp to its target, and enter open state2 when reached. */
void port_TObjCardCityDoor_StateOpening(CPUState* ctx){
    /* Out of range: reverse to the closing state (3). */
    u32 door=ctx->gpr[3],data=g_u32(ctx,door+DOOR_DATA);set_fpr(ctx,g_f32(ctx,data+8));
    if(!guest_call(ctx,virtual_method(ctx,door,VTABLE20,0x38),door,data)){
        g_w32(ctx,door+DOOR_STATE,3);guest_call(ctx,virtual_method(ctx,door,VTABLE20,0x4C),door);
    }else{
        /* Step the position, clamp to the target, and finish in the open state (2). */
        data=g_u32(ctx,door+DOOR_DATA);float position=(float)(g_f32(ctx,door+DOOR_POS)+g_f32(ctx,data));
        g_w32(ctx,door+DOOR_POS,lf_f32bits(position));float target=g_f32(ctx,door+DOOR_TARGET);
        if(g_f32(ctx,door+DOOR_POS)>=target){g_w32(ctx,door+DOOR_POS,lf_f32bits(target));g_w32(ctx,door+DOOR_STATE,2);}
    }
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_EMBEDDED = 0x1C,   /* embedded flags/element block passed to AeFlags4_Clear161 */
};

/** 802C4754 PSO3_TCCAdGetCard_StateIntro (47 instructions).
 * r3=reward screen. On state entry reveal its panels, create the intro layer and text;
 * switch to state1 for a missing layer or state5 when the intro layer finishes. */
void port_TCCAdGetCard_StateIntro(CPUState* ctx){
    u32 screen=ctx->gpr[3];if(guest_call(ctx,PSO3_TCCMenuSeqBase_IsStateJustChanged,screen)){
        guest_call(ctx,PSO3_AeFlags4_Clear161,g_u32(ctx,screen+GETCARD_PANEL_A)+AELAYER_EMBEDDED);
        guest_call(ctx,PSO3_AeFlags4_Clear161,g_u32(ctx,screen+GETCARD_PANEL_B)+AELAYER_EMBEDDED);
        guest_call(ctx,PSO3_AeFlags4_Clear161,g_u32(ctx,screen+GETCARD_PANEL_C)+AELAYER_EMBEDDED);
        g_w32(ctx,screen+GETCARD_LAYER,guest_call(ctx,PSO3_TAeLayer_Create,g_u32(ctx,screen+GETCARD_PARENT),0xFB,0x10));
        guest_call(ctx,PSO3_TCCAdGetCard_SetInfoText,screen,3,0,GETCARD_FLAG_FADE);
    }
    u32 layer=g_u32(ctx,screen+GETCARD_LAYER);
    if(!layer)guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,screen,1);
    else if(guest_call(ctx,PSO3_CardObjFlags_Test80,layer+AELAYER_EMBEDDED))guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,screen,5);
}

/** 80286BDC PSO3_TIconList_Dtor (39 instructions).
 * r3=icon list,r4=delete flag. Delete each of ten icon children, destroy its frame
 * base, optionally free for a positive signed short flag; return the list address. */
void port_TIconList_Dtor(CPUState* ctx){
    u32 list=ctx->gpr[3],flag=ctx->gpr[4];if(list){
        g_w32(ctx,list+ICONLIST_VTABLE_BASE,ICONLIST_VTABLE);
        /* Delete the ten icon children through their vtable (slot 8). */
        for(u32 i=0;i<10;i++){u32 icon=g_u32(ctx,list+ICONLIST_ICONS+i*0x14);if(icon)guest_call(ctx,virtual_method(ctx,icon,0,8),icon,1);}
        guest_call(ctx,PSO3_TCAeFrm_Dtor,list,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,list);
    }
    ctx->gpr[3]=list;
}

/** 802FC190 PSO3_TTimeOutMain_Update (67 instructions).
 * r3=timeout dialog. Delay activation, accept A/B, play confirmation and close its
 * window; once closed, delete the window and request title scene9. */
void port_TTimeOutMain_Update(CPUState* ctx){
    u32 dialog=ctx->gpr[3];switch(g_s32(ctx,dialog+TIMEOUT_STATE)){
        /* 0: wait out the activation delay. */
        case 0:{u32 ticks=g_u32(ctx,dialog+TIMEOUT_DELAY)-1;g_w32(ctx,dialog+TIMEOUT_DELAY,ticks);
            if((s32)ticks<0)g_w32(ctx,dialog+TIMEOUT_STATE,1);break;}
        /* 1: A or B confirms, play the sound and close the window. */
        case 1:
            if(guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,8)||guest_call(ctx,PSO3_Pad_IsPressed,G_PAD_STATE,4)){
                guest_call(ctx,PSO3_SE_Play_80130608,SE_CONFIRM,0,0,0);guest_call(ctx,PSO3_Window_BeginClose,g_u32(ctx,dialog+TIMEOUT_WINDOW));
                g_w32(ctx,dialog+TIMEOUT_STATE,2);}
            break;
        /* 2: once closed, delete the window and request title scene 9. */
        case 2:
            if(guest_call(ctx,PSO3_Object_CheckBit0Of30Clear,g_u32(ctx,dialog+TIMEOUT_WINDOW))){
                guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,g_u32(ctx,dialog+TIMEOUT_WINDOW));g_w32(ctx,dialog+TIMEOUT_WINDOW,0);
                guest_call(ctx,PSO3_Scene_Request_8000EA98,9);g_w32(ctx,dialog+TIMEOUT_STATE,3);}
            break;
    }
}

/** 8021C4AC PSO3_StageComp_ChildHost_SpawnFromTemplateList (49 instructions).
 * r3=host,r4=template list,r5=kind,r6=key,r7=default slot. Copy the first matching
 * descriptor to guest scratch (otherwise use the list's first descriptor), supply a
 * default negative slot, and invoke its factory. Return the factory result. */
void port_StageComp_ChildHost_SpawnFromTemplateList(CPUState* ctx){
    u32 host=ctx->gpr[3],list=ctx->gpr[4],kind=ctx->gpr[5],key=ctx->gpr[6],slot=ctx->gpr[7];
    u32 sp=port_frame_enter(ctx,0x80),entry=list,local=sp+8;
    while(g_u32(ctx,entry)){
        if(g_u32(ctx,entry+0x14)==key&&g_u32(ctx,entry+0xC)==kind){local=sp+0x38;break;}entry+=0x30;
    }
    if(local==sp+8)entry=list;guest_call(ctx,PSO3_Struct30_CopyMixed2,local,entry);
    if(g_s16(ctx,local+4)<0)g_w16(ctx,local+4,slot);
    guest_call(ctx,g_u32(ctx,entry),host,local);port_frame_leave(ctx,0x80);
}

/** 8016B8D0 PSO3_TWindowMenu_OnConfirm (44 instructions).
 * r3=menu. Ignore blocked input, play invalid/confirm sounds unless muted, and mark
 * a valid selection confirmed before refreshing its optional widget. */
void port_TWindowMenu_OnConfirm(CPUState* ctx){
    u32 menu=ctx->gpr[3];if(guest_call(ctx,PSO3_TWindowBase_GetFlag2,menu))return;
    u32 flags=g_u32(ctx,g_u32(ctx,menu+WMENU_ENTRIES)+(u32)g_s16(ctx,menu+WMENU_SELECTED)*8);
    /* Entry flag 0x10: disabled (invalid sound); 0x20: silent. */
    if(flags&0x10){if(!(flags&0x20))guest_call(ctx,PSO3_SE_Play_80130608,SE_INVALID,0,0,0);return;}
    if(!(flags&0x20))guest_call(ctx,PSO3_SE_Play_80130608,SE_CONFIRM,0,0,0);
    g_w16(ctx,menu+WMENU_FLAGS,g_u16(ctx,menu+WMENU_FLAGS)|2);u32 widget=g_u32(ctx,menu+WMENU_WIDGET_B);
    if(widget)guest_call(ctx,PSO3_Widget_SetByte18AndRefresh,widget,2);
}

/** 802D1628 PSO3_Object_CreateWithVec3 (34 instructions).
 * r3=sound object,r4=parent,r5=sound id,r6=timer,r7=optional position.
 * Construct its base and timed sound state, copying a position or using zero. */
void port_Object_CreateWithVec3(CPUState* ctx){
    u32 object=ctx->gpr[3],parent=ctx->gpr[4],sound=ctx->gpr[5],timer=ctx->gpr[6],position=ctx->gpr[7];
    guest_call(ctx,PSO3_TObject_Ctor_80134A60,object,parent);g_w32(ctx,object+VTABLE20,SOUNDOBJ_VTABLE);
    g_w32(ctx,object+SND_ID,sound);g_w16(ctx,object+SND_TIMER,timer);
    if(position){guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+SND_POS,position);g_w16(ctx,object+SND_HAS_POS,1);}
    else{u32 zero=g_u32(ctx,GUEST_R2-0x3558);g_w32(ctx,object+SND_POS+8,zero);g_w32(ctx,object+SND_POS+4,zero);g_w32(ctx,object+SND_POS,zero);g_w16(ctx,object+SND_HAS_POS,0);}
    ctx->gpr[3]=object;
}

/** 802F1CD4 PSO3_Table_ApplyBaseOffsets (28 instructions).
 * r3=packed table. Unless its relocation bit is set, add the shared base to each
 * row's variable-length pointer array. Preserve the original unchanged flag. */
void port_Table_ApplyBaseOffsets(CPUState* ctx){
    u32 table=ctx->gpr[3];if(g_u32(ctx,table+4)&1)return;
    u32 base=table+g_u32(ctx,table+8),row=table+12;
    for(u32 i=0;(s32)i<g_s32(ctx,table);i++){
        u32 pointers=row+12;for(u32 j=0;(s32)j<g_s32(ctx,row+8);j++){
            u32 at=pointers+j*4;g_w32(ctx,at,g_u32(ctx,at)+base);}
        row=pointers+g_u32(ctx,row+8)*4;
    }
}

/** 801843C8 PSO3_TChCrLoadAfs_Ctor (28 instructions).
 * r3=AFS loader,r4=parent,r5=archive,r6=entry. Initialize identity, handles, state,
 * acquisition status and a 900-tick deadline. Return the loader. */
void port_TChCrLoadAfs_Ctor(CPUState* ctx){
    u32 loader=ctx->gpr[3],parent=ctx->gpr[4],archive=ctx->gpr[5],entry=ctx->gpr[6];
    guest_call(ctx,PSO3_TObject_Ctor_80134A60,loader,parent);g_w32(ctx,loader+VTABLE20,AFS_VTABLE20);g_w32(ctx,loader,g_u32(ctx,G_TCHCRLOADAFS_CLASS_NAME_PTR));
    g_w32(ctx,loader+AFS_HANDLE20,0);g_w32(ctx,loader+AFS_ARCHIVE,archive);g_w32(ctx,loader+AFS_ENTRY,entry);
    g_w32(ctx,loader+AFS_BUFFER20,0);g_w32(ctx,loader+AFS_STATE20,0);g_w32(ctx,loader+0x30,0);g_w32(ctx,loader+AFS_TIMEOUT,900);ctx->gpr[3]=loader;
}

/** 8018431C PSO3_TChCrLoadAfs_Dtor (43 instructions).
 * r3=AFS loader,r4=delete flag. Stop an active read, close its file, free the buffer,
 * release its load slot and base, optionally free for a positive signed short flag. */
void port_TChCrLoadAfs_Dtor(CPUState* ctx){
    u32 loader=ctx->gpr[3],flag=ctx->gpr[4];if(loader){
        g_w32(ctx,loader+VTABLE20,AFS_VTABLE20);u32 file=g_u32(ctx,loader+AFS_HANDLE20);
        if(file){if(guest_call(ctx,SDK_ADXF_GetStat,file)==2)guest_call(ctx,SDK_ADXF_Stop,g_u32(ctx,loader+AFS_HANDLE20));
            guest_call(ctx,SDK_ADXF_Close,g_u32(ctx,loader+AFS_HANDLE20));g_w32(ctx,loader+AFS_HANDLE20,0);}
        u32 buffer=g_u32(ctx,loader+AFS_BUFFER20);if(buffer){guest_call(ctx,PSO3_SysFreeIfNotNull_8002C674,buffer);g_w32(ctx,loader+AFS_BUFFER20,0);}
        guest_call(ctx,PSO3_TChCrLoadAfs_PollLoadDone,loader);guest_call(ctx,PSO3_TObject_Dtor,loader,0);
        if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,loader);
    }
    ctx->gpr[3]=loader;
}

/** 80184128 PSO3_TChCrLoadAfs_PollAndClose (32 instructions).
 * r3=AFS loader. Wait in ADXF state2; state3 closes and releases the load slot before
 * advancing to loader state2. Other ADXF states enter loader error state3. */
void port_TChCrLoadAfs_PollAndClose(CPUState* ctx){
    u32 loader=ctx->gpr[3];s32 status=(s32)guest_call(ctx,SDK_ADXF_GetStat,g_u32(ctx,loader+AFS_HANDLE20));
    if(status==2)return;
    if(status==3){guest_call(ctx,SDK_ADXF_Close,g_u32(ctx,loader+AFS_HANDLE20));g_w32(ctx,loader+AFS_HANDLE20,0);
        guest_call(ctx,PSO3_TChCrLoadAfs_PollLoadDone,loader);g_w32(ctx,loader+AFS_STATE20,2);}
    else g_w32(ctx,loader+AFS_STATE20,3);
}

/* TWindowMenu fields (named in readability round 3). */
enum {
    MENU_HIDDEN = 0x94,   /* u32 nonzero = menu is not drawn (Render skips it) */
};

/** 8016CEC4 PSO3_TWindowMenu_Ctor (49 instructions).
 * r3=menu,r4=item count,r5=style,r6=base-constructor argument. Initialize its base,
 * cursor/selection fields, allocate zeroed eight-byte entries and clear child widgets. */
void port_TWindowMenu_Ctor(CPUState* ctx){
    u32 menu=ctx->gpr[3],count=ctx->gpr[4],style=ctx->gpr[5],arg=ctx->gpr[6];
    guest_call(ctx,PSO3_TWindowAdditionEx_Ctor,menu,WINDOWMENU_BASE_ARG,(u32)(s32)(s16)style,arg);g_w32(ctx,menu+VTABLE20,MENU_VTABLE20);
    g_w32(ctx,menu,g_u32(ctx,G_TWINDOWMENU_CLASS_NAME_PTR));g_w16(ctx,menu+WIN_FILL_INDEX,0);g_w16(ctx,menu+WIN_CURSOR,0);
    g_w16(ctx,menu+WIN_ENTRY_COUNT,count);g_w16(ctx,menu+WMENU_SELECTED,0);g_w16(ctx,menu+WMENU_FLAGS,0);g_w16(ctx,menu+MENU_WARMUP,0);g_w16(ctx,menu+MENU_SENDER_SLOT,style);
    guest_call(ctx,PSO3_TWindowMenu_ClearSecondaryCursor,menu);g_w32(ctx,menu+WMENU_ENTRIES,guest_call(ctx,PSO3_OperatorNew_800A5494,count*8));
    u32 entries=g_u32(ctx,menu+WMENU_ENTRIES);for(u32 i=0;i<count;i++){g_w32(ctx,entries+i*8,0);g_w32(ctx,entries+i*8+4,0);}
    g_w32(ctx,menu+WMENU_WIDGET_B,0);g_w32(ctx,menu+WMENU_WIDGET_A,0);g_w32(ctx,menu+MENU_HIDDEN,0);ctx->gpr[3]=menu;
}

/** 8016CE48 PSO3_TWindowMenu_Dtor (31 instructions).
 * r3=menu,r4=delete flag. Release both widgets and entries, destroy its base, then
 * optionally free for a positive signed short flag. Return the menu. */
void port_TWindowMenu_Dtor(CPUState* ctx){
    u32 menu=ctx->gpr[3],flag=ctx->gpr[4];if(menu){
        g_w32(ctx,menu+VTABLE20,MENU_VTABLE20);guest_call(ctx,PSO3_SysFree_Thunk30,g_u32(ctx,menu+WMENU_WIDGET_A),1);
        guest_call(ctx,PSO3_SysFreeAndFree3,g_u32(ctx,menu+WMENU_WIDGET_B),1);guest_call(ctx,PSO3_OperatorDelete_800A546C,g_u32(ctx,menu+WMENU_ENTRIES));
        guest_call(ctx,PSO3_TChatBalloonBase_Dtor,menu,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,menu);
    }
    ctx->gpr[3]=menu;
}

/* TCCAdBattleResult fields (named in readability round 3). */
enum {
    LAYER_ELEMS = 0x1C,   /* element list inside a layout layer */
};

/** 802A3D78 PSO3_TCCAdBattleResult_Team_UpdateStates (49 instructions).
 * r3=team result screen. Force fade-out when its dependency is missing, dispatch its
 * four states, then refresh the optional layout's element0x77 with localized text. */
void port_TCCAdBattleResult_Team_UpdateStates(CPUState* ctx){
    u32 screen=ctx->gpr[3];if(!g_u32(ctx,screen+TEAMRES_DEP))guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,screen,2);
    /* Dispatch the four states by index. */
    static const u32 states[]={PSO3_TCCAdBattleResult_Team_StateIntro,PSO3_TCCAdBattleResult_Team_StateBrowse,PSO3_TCCAdBattleResult_Team_StateFadeOut,PSO3_TCCMenuSeqBase_RequestClose};
    u32 state=g_u32(ctx,screen+TEAMRES_STATE);if(state<4)guest_call(ctx,states[state],screen);
    u32 layout=g_u32(ctx,screen+TEAMRES_LAYOUT);if(layout){u32 text=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x29,0x16);
        guest_call(ctx,PSO3_LayoutElem_SetDrawCallback_Thunk9,layout+LAYER_ELEMS,0x77,text);}
}
