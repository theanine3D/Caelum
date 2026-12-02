/* Batch22: shared PAL motion/render assets, battle data, item lists and file loading. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
/* ---- Names used by the functions in this file (values are guest offsets / addresses). ---- */
/* TItem object fields (layout: TObjFieldBase followed by item data). */
enum {
    ITEM_VTABLE        = 0x18,   /* vtable pointer */
    ITEM_SLOT_INDEX    = 0x2C,   /* s16: index into the card-event slot table (scene 15) */
    ITEM_ID            = 0xD8,   /* s32 item id, -1 = not assigned yet; the id registry is sorted by it */
    ITEM_FLAGS         = 0xDC,   /* flag word */
    ITEM_TEXT_VALUE    = 0xE8,   /* s16 combined text value */
    ITEM_FLAG_HAS_TEXT = 0x100,  /* ITEM_FLAGS bit: record carries text metadata */
    ITEM_FLAG_WRAPPED  = 0x400,  /* ITEM_FLAGS bit: item is wrapped */
};
/* Item id registry (globals at r13+off): sorted array of TItem pointers. */
#define ITEM_ID_COUNT          -0x5B58   /* number of entries */
#define ITEM_ID_TABLE          -0x5B54   /* pointer to the TItem* array */
#define ITEM_ID_ALLOC_PENDING  -0x5AF8   /* set to 1 when an id was (re)assigned / invalid or duplicate */
/* Mag record temporary on the guest stack (20 bytes at sp+8) and the mag stats it is built from. */
enum {
    MAGTMP_BASE        = 8,      /* start of the temporary; first two bytes copied from the item record */
    MAGTMP_LEVEL       = 10,     /* u8 mag level from TItemMag_Stats_GetLevel */
    MAGTMP_BYTE13      = 11,     /* u8 copy of stats byte 13 */
    MAGTMP_COMPONENT0  = 12,     /* u16 x4: component levels (masked), 12/14/16/18 */
    MAGTMP_COMPONENT1  = 14,
    MAGTMP_COMPONENT2  = 16,
    MAGTMP_COMPONENT3  = 18,
    MAGTMP_RECORD_WORD = 20,     /* u32 copied from record+12 */
    MAGTMP_FIELD2      = 24,     /* u8 low byte of stats field 2 */
    MAGTMP_FIELD0      = 25,     /* u8 low byte of stats field 0 */
    MAGTMP_BYTE12      = 26,     /* u8 copy of stats byte 12 */
    MAGTMP_BYTE14      = 27,     /* u8 copy of stats byte 14 */
    MAGSTATS_FIELD0    = 0,      /* s16 */
    MAGSTATS_FIELD2    = 2,      /* s16 */
    MAGSTATS_COMPONENTS = 4,     /* s16 x4 */
    MAGSTATS_BYTE12    = 12,
    MAGSTATS_BYTE13    = 13,
    MAGSTATS_BYTE14    = 14,
    MAG_COMPONENT_MASK = 0x7FFE, /* component levels keep bits 1..14 */
    MAGREC_WORD        = 12,     /* item record word copied into the temporary */
};
/* ARAM / file loading. */
#define ARAM_READ_BUSY        -0x5E20    /* r13 global: 1 while an ARAM read is pending, cleared by its callback */
#define FILE_CACHE            -0x3CA0    /* r13 global: pointer to the file cache object (0 = none) */
#define ADX_LOAD_OWNER        -0x5AB0    /* r13 global: 1 while one loader owns the shared read buffer */
#define ADX_SHARED_BUFFER     -0x5AB4    /* r13 global: shared compressed-data buffer */
#define ARAM_ALIGN            31u        /* ARAM transfers are rounded up to 32 bytes */
#define AFS_SECTOR_SHIFT      11         /* 2048-byte sectors */
/* Board / list geometry. */
enum {
    BOARD_ROW_STRIDE   = 16,     /* bytes per board row */
    BOARD_DATA         = 8,      /* offset of the cell bytes in a board */
    RANGE_PATTERN_SIZE = 9,      /* range patterns are 9x9 bytes */
    LIST_COUNT         = 0x240,  /* count field of the sorted record list */
    LIST_RECORD_SIZE   = 16,
    LIST_KEY           = 8,      /* signed word sort key inside a record */
    KEYTRACK_BASE      = 0,      /* key array pointer */
    KEYTRACK_STRIDE    = 4,      /* stride multiplier */
    KEYTRACK_START     = 12,     /* f32 first key time */
    KEYTRACK_END       = 16,     /* f32 last key time */
    KEYTRACK_STEP      = 20,     /* f32 time between keys */
    KEY_SIZE           = 12,     /* bytes per key */
};
/* Constant-pool floats (GUEST_R2 + off); values read from the DOL. */
#define F32_KEYTRACK_BIAS     (GUEST_R2-0x7900)   /* f32 0.01: added before rounding the key index */
#define F32_RAND_SCALE        (GUEST_R2-0x2C08)   /* f32 2^-15 (3.0517578125e-05): scales the rand() draw */
#define F32_PERCENT           (GUEST_R2-0x2C04)   /* f32 100.0: probability percent scale (applied twice) */
#define F64_U32_BIAS          G_F64_U32_BIAS         /* f64 magic constant for the unsigned-int to double trick */
#define F32_MIN_X_SCALE       (GUEST_R2-0x6B00)   /* f32 0.0: lower clamp of the player set X scale */
/* Per-player cached positions (3 floats each) and their flag words, in guest data. */
#define PLAYER_POS_CACHE G_PLAYER_POS_CACHE
#define PLAYER_POS_FLAGS G_CAMDIR_SHOT_CACHE
#define POSFLAG_MOVED    1u   /* bit0: cached vector was updated */
#define RANGE_TYPE_INTERIOR 2   /* pattern type byte 2: stamp the 14x14 interior */
#define BOARD_MAX           16  /* inclusive clip bound of board coordinates */
#define VTABLE_TAnonVt0847d910 G_VTABLE_OWNED_TASK_8047_D910  /* vtable the request object is reset to while it is destroyed */
#define VTABLE_TFollowCamera_Dtor G_CAMVT_FOLLOW  /* vtable the camera is reset to while it is destroyed */
#define SCENE_CARD_EVENT 15   /* scene id whose item ids come from online card events */
#define FLYER_FLAG_FLYING 0x40000000u   /* flyer flag word (object+0x30) bit set by the constructor */
/* ---- Round 2 names: same spelling / value as the other port files use for the same class and field. ---- */
/* Object base shared by field objects (TObjFieldBase and subclasses). */
enum { OBJ_VTABLE = 0x18, OBJ_FLAGS = 0x30 };
/* TFollowCamera, TObjFlyerBase, TObjMotion, TObjPathObj fields. */
enum {
    FOLLOWCAM_TARGET     = 0x1C,   /* the followed player object */
    FOLLOWCAM_LOCK_ON    = 0x100,  /* non-zero: the narrow angle, no reset button */
    FLYER_FRAME          = 0xB0,   /* frame float (first word) */
    FLYER_MOTION         = 0xBC,   /* motion data */
    FLYER_CULL_DIST      = 0xC0,   /* cull distance */
    FLYER_CULL_RADIUS    = 0xC4,   /* cull radius */
    MOTION_ENTRIES       = 0xD8,   /* table of 0x10-byte entries */
    MOTION_DATA_LIST     = 0xDC,
    MOTION_MTX_BUF       = 0xE0,   /* matrix buffer filled while drawing */
    MOTION_DATA          = 0xF8,
    PATHOBJ_VTABLE       = 0x18,
    PATHOBJ_SPEED_A      = 0x90,
    PATHOBJ_SPEED_B      = 0x94,
};
/* TCardRequestBase (request object) fields. */
enum { REQ_VTABLE = 0x8, REQ_LINK = 0x1C /* linked object, cleared on destruction */ };
/* TNumberWidget fields. */
enum { NUMW_VTABLE = 0x8, NUMW_FLAGS = 0x2, NUMW_X = 0xC, NUMW_Y = 0x10, NUMW_Z = 0x1C, NUMW_COLOR = 0x20, NUMW_VALUE = 0x24 };
/* TItemEquipBase: the stat blocks an equipped item adds (cleared by the constructor). */
enum {
    EQUIP_STAT_DELTA = 0x100,  /* s16[7] ATP MST EVP HP DFP ATA LCK deltas */
    EQUIP_STAT_REC   = 0x124,  /* stat additions applied to the owner's stat object */
    EQUIP_BONUS_REC  = 0x154,  /* s16[6] added to the owner's totals */
    EQUIP_VITAL_A    = 0x174,  /* s16 clamped into the owner */
};
/* TAdxFileHandle (file handle object) and its AFS loader subclass fields. */
enum {
    ADXH_FILE     = 4,     /* ADXF file handle (0 = none) */
    ADXH_ARCHIVE  = 8,     /* AFS archive */
    ADXH_SECTORS  = 12,    /* cached file size in sectors */
    ADXH_STATE    = 0x10,  /* 1 = ready to open a file */
    ADXL_STATE    = 0x18,  /* loader state: 0 idle, 2 reading */
    ADXL_BITS     = 0x1C,  /* Bits32 set: bit 2 complete, bit 4 owns the shared buffer */
    ADXL_ENTRY    = 0x20,  /* AFS entry id */
};
/* Character-create asset loader fields. */
enum {
    CHRLOAD_STATE   = 0x2C,   /* 2 = reading */
    CHRLOAD_BUFFERS = 0x38,   /* word[] one read buffer per asset slot */
    CHRLOAD_SLOT    = 0x5C,   /* current asset slot */
    CHRLOAD_FILE    = 0x60,   /* ADXF file handle */
    CHRLOAD_ARCHIVE = 0x70,   /* index into the archive name table */
};
static u32 virtual_method(CPUState* ctx,u32 object,u32 field,u32 slot){return g_u32(ctx,g_u32(ctx,object+field)+slot);}
static void set_fpr(CPUState* ctx,double value){ctx->fpr[1]=value;ctx->ps1[1]=value;}
static double read_f64(CPUState* ctx,u32 address){return lf_f64(((u64)g_u32(ctx,address)<<32)|g_u32(ctx,address+4));}
/* The original pair loops read both words before writing either; retain this even
 * for overlapping guest ranges rather than replacing them with memcpy/memmove. */
static void copy_pair22(CPUState* ctx,u32 dest,u32 source){u32 a=g_u32(ctx,source),b=g_u32(ctx,source+4);g_w32(ctx,dest,a);g_w32(ctx,dest+4,b);}

/** 800689B0 PSO3_TItemMag_GetLevelAndCopyRecord (47 instructions).
 * r3=item record,r4=mag stats. Build a twenty-byte guest temporary with level,
 * masked component levels and metadata, byte-swap it, and copy it back to the record. */
void port_TItemMag_GetLevelAndCopyRecord(CPUState* ctx){
    u32 record=ctx->gpr[3],stats=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    /* copy the two leading record bytes into the temporary */
    g_w8(ctx,sp+MAGTMP_BASE,g_u8(ctx,record));g_w8(ctx,sp+MAGTMP_BASE+1,g_u8(ctx,record+1));
    /* level from the mag stats, then mask the four component levels */
    u32 level=guest_call(ctx,PSO3_TItemMag_Stats_GetLevel,stats),components[4];
    for(u32 i=0;i<4;i++)components[i]=(u32)g_s16(ctx,stats+MAGSTATS_COMPONENTS+i*2)&MAG_COMPONENT_MASK;
    u32 byte13=g_u8(ctx,stats+MAGSTATS_BYTE13);g_w8(ctx,sp+MAGTMP_LEVEL,level);
    s32 field2=g_s16(ctx,stats+MAGSTATS_FIELD2);g_w8(ctx,sp+MAGTMP_BYTE13,byte13);s32 field0=g_s16(ctx,stats+MAGSTATS_FIELD0);
    g_w16(ctx,sp+MAGTMP_COMPONENT0,components[0]);u32 byte12=g_u8(ctx,stats+MAGSTATS_BYTE12);
    g_w16(ctx,sp+MAGTMP_COMPONENT1,components[1]);u32 byte14=g_u8(ctx,stats+MAGSTATS_BYTE14);
    g_w16(ctx,sp+MAGTMP_COMPONENT2,components[2]);g_w16(ctx,sp+MAGTMP_COMPONENT3,components[3]);
    g_w32(ctx,sp+MAGTMP_RECORD_WORD,g_u32(ctx,record+MAGREC_WORD));g_w8(ctx,sp+MAGTMP_FIELD2,(u32)field2);g_w8(ctx,sp+MAGTMP_FIELD0,(u32)field0);
    g_w8(ctx,sp+MAGTMP_BYTE12,byte12);g_w8(ctx,sp+MAGTMP_BYTE14,byte14);
    /* byte-swap the finished temporary and copy it back over the item record */
    guest_call(ctx,PSO3_ByteSwap16InPlace_Thunk21,sp+MAGTMP_BASE);
    guest_call(ctx,PSO3_TItem_CopyItemRecord,record,sp+MAGTMP_BASE);port_frame_leave(ctx,0x30);
}

/** 8001A284 PSO3_Aram_ReadSync (36 instructions).
 * r3=owner,r4=ARAM source,r5=RAM destination,r6=bytes. Round length to32, invalidate,
 * post an ARAM read using the original guest request/callback, wait, invalidate again.
 * The current host ARQ hook copies and invokes the completion callback synchronously. */
void port_Aram_ReadSync(CPUState* ctx){
    u32 owner=ctx->gpr[3],source=ctx->gpr[4],dest=ctx->gpr[5],bytes=(ctx->gpr[6]+ARAM_ALIGN)&~ARAM_ALIGN;
    u32 sp=port_frame_enter(ctx,0x40);
    /* mark the read pending (cleared by the completion callback), invalidate the destination, post the request */
    g_w32(ctx,SMALL_DATA(ARAM_READ_BUSY),1);guest_call(ctx,SDK_DCInvalidateRange,dest,bytes);
    guest_call(ctx,SDK_ARQPostRequest,sp+8,owner,1,1,source,dest,bytes,PSO3_Global_Clear5e20);
    /* wait for the callback */
    while(g_u32(ctx,SMALL_DATA(ARAM_READ_BUSY))!=0){}
    guest_call(ctx,SDK_DCInvalidateRange,dest,bytes);ctx->gpr[3]=1;port_frame_leave(ctx,0x40);
}

/** 802E5624 PSO3_File_ReadBlockToAram_ThunkA (29 instructions).
 * r3/r4=short entry keys,r5=destination,r6=bytes,r7=mode. Build its guest descriptor
 * and dispatch to the file cache if present, otherwise return0. */
void port_File_ReadBlockToAram_ThunkA(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],dest=ctx->gpr[5],bytes=ctx->gpr[6],mode=ctx->gpr[7];
    u32 sp=port_frame_enter(ctx,0x40);
    if(g_u32(ctx,SMALL_DATA(FILE_CACHE))){guest_call(ctx,PSO3_Record_InitSentinels2,sp+8);g_w16(ctx,sp+8,a);g_w16(ctx,sp+10,b);
        guest_call(ctx,PSO3_File_ReadBlockToAram,g_u32(ctx,SMALL_DATA(FILE_CACHE)),sp+8,dest,bytes,mode);}
    else ctx->gpr[3]=0;port_frame_leave(ctx,0x40);
}

/** 80269F20 PSO3_Struct4c_Copy (33 instructions).
 * r3=destination,r4=source. Copy0x4C bytes using the original paired then scalar loads. */
void port_Struct4c_Copy(CPUState* ctx){
    u32 dest=ctx->gpr[3],source=ctx->gpr[4];/* 0x30 bytes as word pairs, then the remaining words up to 0x4C */
    for(u32 i=0;i<0x30;i+=8)copy_pair22(ctx,dest+i,source+i);
    for(u32 i=0x30;i<=0x48;i+=4)g_w32(ctx,dest+i,g_u32(ctx,source+i));
}

/** 802536D8 PSO3_CheckDistInRangeAndCopy (29 instructions).
 * r3=player index,r4=position. When movement is outside the original open distance
 * interval, update its cached vector and mark its flag bit0. */
void port_CheckDistInRangeAndCopy(CPUState* ctx){
    u32 index=ctx->gpr[3],position=ctx->gpr[4],cached=PLAYER_POS_CACHE+index*12;
    guest_call(ctx,PSO3_Nj_Vec3_Distance_803906A8,cached,position);
    if(!guest_call(ctx,PSO3_Float_InOpenRange)){guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,cached,position);
        u32 flags=PLAYER_POS_FLAGS+index*4;g_w32(ctx,flags,g_u32(ctx,flags)|POSFLAG_MOVED);}
}

/** 801E3C6C PSO3_Board_StampRangePattern (57 instructions).
 * r3=range pattern,r4=x,r5=y,r6=tag,r7=board. Type2 stamps the14x14 interior;
 * otherwise stamp its9x9 bytes with the original inclusive0..16 clipping bounds. */
void port_Board_StampRangePattern(CPUState* ctx){
    u32 pattern=ctx->gpr[3],x=ctx->gpr[4],y=ctx->gpr[5],tag=ctx->gpr[6],board=ctx->gpr[7];
    if(g_u8(ctx,pattern)==RANGE_TYPE_INTERIOR){for(u32 row=1;row<15;row++)for(u32 col=1;col<15;col++){
        u32 at=board+row*BOARD_ROW_STRIDE+col+BOARD_DATA;g_w8(ctx,at,g_u8(ctx,at)|tag);}}
    else for(u32 row=0;row<RANGE_PATTERN_SIZE;row++)for(u32 col=0;col<RANGE_PATTERN_SIZE;col++){
        u32 yy=y+row,xx=x+col;
        if(g_s8(ctx,pattern+row*RANGE_PATTERN_SIZE+col)&&(s32)yy>=0&&(s32)yy<=BOARD_MAX&&(s32)xx>=0&&(s32)xx<=BOARD_MAX){
            u32 at=board+yy*BOARD_ROW_STRIDE+xx+BOARD_DATA;g_w8(ctx,at,g_u8(ctx,at)|tag);}}
}

/** 8003E390 PSO3_KeyTrack_FindKeyAtTime (32 instructions).
 * r3=track,f1=time. Check time bounds, calculate/round its key index, preserve PPC
 * integer-conversion scratch, then return the twelve-byte-stride key pointer or0. */
void port_KeyTrack_FindKeyAtTime(CPUState* ctx){
    u32 track=ctx->gpr[3],sp=port_frame_enter(ctx,0x20);double time=ctx->fpr[1],start=g_f32(ctx,track+KEYTRACK_START);
    if(time<start||time>g_f32(ctx,track+KEYTRACK_END))ctx->gpr[3]=0;
    else{double relative=(float)(time-start);relative=(float)(relative+g_f32(ctx,F32_KEYTRACK_BIAS));
        relative=(float)(relative/g_f32(ctx,track+KEYTRACK_STEP));set_fpr(ctx,relative);guest_call(ctx,PSO3_Float_Round3);
        u64 bits=lf_f64bits(ctx->fpr[0]),converted;if(ppc_fctiw(ctx,ctx->fpr[1],true,&converted))bits=converted;
        ctx->fpr[0]=lf_f64(bits);u32 stride=g_u32(ctx,track+KEYTRACK_STRIDE),base=g_u32(ctx,track+KEYTRACK_BASE);
        g_w32(ctx,sp+8,(u32)(bits>>32));g_w32(ctx,sp+12,(u32)bits);ctx->gpr[3]=base+stride*g_u32(ctx,sp+12)*KEY_SIZE;}
    port_frame_leave(ctx,0x20);
}

/** 8026D490 PSO3_List_SortByKeyAt8 (42 instructions).
 * r3=list. Stable descending bubble sort of16-byte records by signed word key+8,
 * using the original guest-stack temporary and record copy calls. */
void port_List_SortByKeyAt8(CPUState* ctx){
    u32 list=ctx->gpr[3],sp=port_frame_enter(ctx,0x30),count=g_u32(ctx,list+LIST_COUNT);
    if((s32)count>=2)for(u32 end=count-1;(s32)end>0;end--){for(u32 i=0;(s32)i<(s32)end;i++){
        u32 a=list+i*LIST_RECORD_SIZE,b=a+LIST_RECORD_SIZE;if(g_s32(ctx,a+LIST_KEY)<g_s32(ctx,b+LIST_KEY)){
            guest_call(ctx,PSO3_Record_CopyS16Words,sp+8,a);guest_call(ctx,PSO3_Record_CopyS16Words,a,b);guest_call(ctx,PSO3_Record_CopyS16Words,b,sp+8);}}}
    port_frame_leave(ctx,0x30);
}

/** 8026D2C0 PSO3_Struct98_Copy (31 instructions).
 * r3=destination,r4=source. Historical name retained: the original actually reaches
 * through byte0xB3. Preserve pair ordering and the two separate short stores. */
void port_Struct98_Copy(CPUState* ctx){
    u32 dest=ctx->gpr[3],source=ctx->gpr[4];g_w32(ctx,dest,g_u32(ctx,source));
    for(u32 i=4;i<=0x7C;i+=8)copy_pair22(ctx,dest+i,source+i);
    g_w32(ctx,dest+0x84,g_u32(ctx,source+0x84));g_w16(ctx,dest+0x88,(u32)g_s16(ctx,source+0x88));
    g_w16(ctx,dest+0x8A,(u32)g_s16(ctx,source+0x8A));g_w32(ctx,dest+0x8C,g_u32(ctx,source+0x8C));
    g_w32(ctx,dest+0x90,g_u32(ctx,source+0x90));for(u32 i=0x94;i<=0xAC;i+=8)copy_pair22(ctx,dest+i,source+i);
}

/** 8030FA70 PSO3_TCShopGachaSequence_NextEligiblePoolCard (57 instructions).
 * r3=pool cursor,r4=signed level. Pool rows are 8 bytes: s16 card id (-1 ends the pool), s16 min level, s16 max level, s16 probability threshold. Scan eligible level bounds, draw one random value
 * per eligible row and compare its rounded probability threshold. Advance the cursor
 * after every tested row; return a signed card id or-1 at its sentinel. */
void port_TCShopGachaSequence_NextEligiblePoolCard(CPUState* ctx){
    u32 cursor=ctx->gpr[3],level=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    for(;;){u32 row=g_u32(ctx,cursor);if(g_s16(ctx,row)==-1){ctx->gpr[3]=0xFFFFFFFFu;break;}
        s32 low=g_s16(ctx,row+2),high=g_s16(ctx,row+4);
        if(!(low>0&&low>(s32)level)&&!(high>0&&high<(s32)level)){
            u32 random=guest_call(ctx,SDK_rand),biased=random^0x80000000u;
            g_w32(ctx,sp+12,biased);row=g_u32(ctx,cursor);g_w32(ctx,sp+8,0x43300000);
            double value=(float)(lf_f64(0x4330000000000000ULL|biased)-read_f64(ctx,F64_U32_BIAS));
            s32 threshold=g_s16(ctx,row+6);value=(float)(g_f32(ctx,F32_RAND_SCALE)*value);
            double scale=g_f32(ctx,F32_PERCENT);value=(float)(scale*value);value=(float)(scale*value);
            u64 bits=lf_f64bits(value),converted;if(ppc_fctiw(ctx,value,true,&converted))bits=converted;
            ctx->fpr[0]=lf_f64(bits);g_w32(ctx,sp+16,(u32)(bits>>32));g_w32(ctx,sp+20,(u32)bits);
            if((s16)(u32)bits<=threshold){u32 card=(u32)g_s16(ctx,row);g_w32(ctx,cursor,row+8);ctx->gpr[3]=card;break;}
        }
        row=g_u32(ctx,cursor);g_w32(ctx,cursor,row+8);
    }
    port_frame_leave(ctx,0x20);
}

/** 8025B33C PSO3_TAnonVt0847d910_Dtor (30 instructions).
 * r3=request,r4=delete flag. Detach its linked object, destroy its request base,
 * optionally free for a positive signed short flag. Return the request address. */
void port_TAnonVt0847d910_Dtor(CPUState* ctx){
    u32 request=ctx->gpr[3],flag=ctx->gpr[4];if(request){g_w32(ctx,request+REQ_VTABLE,VTABLE_TAnonVt0847d910);
        u32 linked=g_u32(ctx,request+REQ_LINK);if(linked){guest_call(ctx,PSO3_Object_Set38,linked,0);g_w32(ctx,request+REQ_LINK,0);}
        guest_call(ctx,PSO3_TCardRequestBase_Dtor,request,0);if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,request);}
    ctx->gpr[3]=request;
}

/** 80024FA8 PSO3_TFollowCamera_Dtor (25 instructions).
 * r3=camera,r4=delete flag. Clear its target fields, destroy the position-holder base,
 * optionally free for a positive signed short flag; return the camera. */
void port_TFollowCamera_Dtor(CPUState* ctx){
    u32 camera=ctx->gpr[3],flag=ctx->gpr[4];if(camera){g_w32(ctx,camera+OBJ_VTABLE,VTABLE_TFollowCamera_Dtor);
        g_w32(ctx,camera+FOLLOWCAM_TARGET,0);g_w32(ctx,camera+FOLLOWCAM_LOCK_ON,0);guest_call(ctx,PSO3_TPositionHolder_Dtor,camera,0);
        if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,camera);}
    ctx->gpr[3]=camera;
}

/** 800B301C PSO3_TObjFlyerBase_Ctor (30 instructions).
 * r3=flyer,r4=parent. Initialize its field-object base, flight parameters and flag0x40000000. */
void port_TObjFlyerBase_Ctor(CPUState* ctx){
    u32 flyer=ctx->gpr[3],parent=ctx->gpr[4];guest_call(ctx,PSO3_TObjFieldBase_Ctor,flyer,parent);
    g_w32(ctx,flyer+OBJ_VTABLE,G_VTABLE_TOBJFLYERBASE);g_w32(ctx,flyer+0xAC,0);
    u32 first=g_u32(ctx,GUEST_R2-0x6CA0),second=g_u32(ctx,GUEST_R2-0x6C9C);
    g_w32(ctx,flyer+FLYER_FRAME,first);g_w32(ctx,flyer+0xB4,first);g_w32(ctx,flyer+0xB8,second);g_w32(ctx,flyer+FLYER_MOTION,0);
    g_w32(ctx,flyer+OBJ_FLAGS,g_u32(ctx,flyer+OBJ_FLAGS)|FLYER_FLAG_FLYING);g_w32(ctx,flyer+FLYER_CULL_DIST,g_u32(ctx,GUEST_R2-0x6C98));
    g_w32(ctx,flyer+FLYER_CULL_RADIUS,g_u32(ctx,GUEST_R2-0x6CA4));ctx->gpr[3]=flyer;
}

/** 8005D3D8 PSO3_TItem_RemoveFromIdList (49 instructions).
 * r3=item. Find its signed id by lower-bound search, require pointer equality, shift
 * following pointers down and clear the final slot. Return its id or-1 when absent. */
void port_TItem_RemoveFromIdList(CPUState* ctx){
    u32 item=ctx->gpr[3],count=g_u32(ctx,SMALL_DATA(ITEM_ID_COUNT)),id=g_u32(ctx,item+ITEM_ID),items=g_u32(ctx,SMALL_DATA(ITEM_ID_TABLE));
    u32 low=0,high=count-1;while((s32)low<(s32)high){u32 mid=(u32)((s32)(low+high)>>1);
        u32 other=g_u32(ctx,items+mid*4);if(g_s32(ctx,other+ITEM_ID)<(s32)id)low=mid+1;else high=mid;}
    if(g_u32(ctx,items+low*4)!=item){ctx->gpr[3]=0xFFFFFFFFu;return;}
    guest_call(ctx,SDK_memmove,items+low*4,items+(low+1)*4,(count-low-1)*4);
    count=g_u32(ctx,SMALL_DATA(ITEM_ID_COUNT))-1;items=g_u32(ctx,SMALL_DATA(ITEM_ID_TABLE));g_w32(ctx,SMALL_DATA(ITEM_ID_COUNT),count);
    g_w32(ctx,items+count*4,0);ctx->gpr[3]=id;
}

/** 80066504 PSO3_TItemEquipBase_ClearStatBlocks (26 instructions).
 * r3=item. Clear four (0x24, 0x30, 0x20 and 4 byte) stat blocks using the original memset calls and sizes. */
void port_TItemEquipBase_ClearStatBlocks(CPUState* ctx){
    u32 item=ctx->gpr[3];guest_call(ctx,SDK_memset,item+EQUIP_STAT_DELTA,0,0x24);guest_call(ctx,SDK_memset,item+EQUIP_STAT_REC,0,0x30);
    guest_call(ctx,SDK_memset,item+EQUIP_BONUS_REC,0,0x20);guest_call(ctx,SDK_memset,item+EQUIP_VITAL_A,0,4);
}

/** 800BE274 PSO3_TObjPlayerSet_Ctor (36 instructions).
 * r3=player set,r4=parent,r5=set record. Construct its base, apply the record through
 * virtual initialization, clamp the X scale (object+0x68) to a minimum of f32 0.0/nonnegative field84, set flag0x10. */
void port_TObjPlayerSet_Ctor(CPUState* ctx){
    u32 object=ctx->gpr[3],parent=ctx->gpr[4],record=ctx->gpr[5];guest_call(ctx,PSO3_TObjRootBase_Ctor,object,parent);
    g_w32(ctx,object+OBJ_VTABLE,VTABLE_TObjPlayerSet);g_w32(ctx,object,g_u32(ctx,G_PTR_CLASSNAME_TOBJPLAYERSET));
    guest_call(ctx,virtual_method(ctx,object,OBJ_VTABLE,0x1C),object,record);
    if(g_f32(ctx,object+0x68)<g_f32(ctx,F32_MIN_X_SCALE))g_w32(ctx,object+0x68,g_u32(ctx,F32_MIN_X_SCALE));
    if(g_s32(ctx,object+0x84)<0)g_w32(ctx,object+0x84,0);guest_call(ctx,PSO3_UIObject_SetFlag0x10_80018538,object);ctx->gpr[3]=object;
}

/* NumberWidgetDefaults fields (named in readability round 3). */
enum {
    NUMDEF_FLAGS = 0x14,   /* u16 flags copied into the widget's NUMW_FLAGS */
    NUMDEF_COLOR = 0x10,   /* u32 colour copied into the widget's NUMW_COLOR */
    NUMDEF_VALUE = 0x18,   /* u32 value copied into the widget's NUMW_VALUE */
};

/** 80160FA4 PSO3_Vt8045b2a0_Ctor (28 instructions).
 * r3=widget,r4=base argument. Initialize the base and copy layout/style defaults from
 * the current shared descriptor; return the widget. */
void port_Vt8045b2a0_Ctor(CPUState* ctx){
    u32 widget=ctx->gpr[3],arg=ctx->gpr[4];guest_call(ctx,PSO3_Vt8045b260_Ctor,widget,arg);g_w32(ctx,widget+NUMW_VTABLE,G_VT_NUMBER_WIDGET);
    u32 defaults=g_u32(ctx,G_WIDGET_DEFAULTS_PTR);g_w32(ctx,widget+NUMW_X,g_u32(ctx,defaults+4));g_w32(ctx,widget+NUMW_Y,g_u32(ctx,defaults+8));
    g_w32(ctx,widget+NUMW_Z,g_u32(ctx,defaults+12));g_w16(ctx,widget+NUMW_FLAGS,g_u32(ctx,defaults+NUMDEF_FLAGS));
    g_w32(ctx,widget+NUMW_COLOR,g_u32(ctx,defaults+NUMDEF_COLOR));g_w32(ctx,widget+NUMW_VALUE,g_u32(ctx,defaults+NUMDEF_VALUE));ctx->gpr[3]=widget;
}

/** 800A0EC0 PSO3_TObjMotion_Ctor (28 instructions).
 * r3=motion object,r4=parent. Construct its field base, install identity/vtable,
 * invoke virtual initialization and clear its owned motion/state words. */
void port_TObjMotion_Ctor(CPUState* ctx){
    u32 object=ctx->gpr[3],parent=ctx->gpr[4];guest_call(ctx,PSO3_TObjFieldBase_Ctor,object,parent);
    g_w32(ctx,object+OBJ_VTABLE,VTABLE_TObjMotion);g_w32(ctx,object,g_u32(ctx,G_CLASSNAME_TOBJMOTION));guest_call(ctx,virtual_method(ctx,object,OBJ_VTABLE,0x20),object);
    g_w32(ctx,object+MOTION_ENTRIES,0);g_w32(ctx,object+MOTION_DATA,0);g_w32(ctx,object+MOTION_DATA_LIST,0);g_w32(ctx,object+MOTION_MTX_BUF,0);g_w32(ctx,object+0xAC,0);ctx->gpr[3]=object;
}

/** 8019C75C PSO3_TObjPathObj_Ctor (29 instructions, including adjacent stub).
 * r3=path object,r4=parent,r5=set record. Construct its root base, apply the record
 * through its virtual method, and initialize path interpolation parameters (object+0x90 = f32 500.0, object+0x94 = f32 150.0). */
void port_TObjPathObj_Ctor(CPUState* ctx){
    u32 object=ctx->gpr[3],parent=ctx->gpr[4],record=ctx->gpr[5];guest_call(ctx,PSO3_TObjRootBase_Ctor,object,parent);
    g_w32(ctx,object+PATHOBJ_VTABLE,VTABLE_TObjPathObj);g_w32(ctx,object,g_u32(ctx,G_CLASSNAME_TOBJPATHOBJ));
    guest_call(ctx,virtual_method(ctx,object,PATHOBJ_VTABLE,0x1C),object,record);
    g_w32(ctx,object+PATHOBJ_SPEED_A,g_u32(ctx,GUEST_R2-0x5214));g_w32(ctx,object+PATHOBJ_SPEED_B,g_u32(ctx,GUEST_R2-0x5228));ctx->gpr[3]=object;
}

/** 8005E560 PSO3_TItem_Dtor (29 instructions).
 * r3=item,r4=delete flag. Detach floor/owner state, collision state and id registry,
 * destroy its field base, optionally return it to its dedicated heap; return item. */
void port_TItem_Dtor(CPUState* ctx){
    u32 item=ctx->gpr[3],flag=ctx->gpr[4];if(item){g_w32(ctx,item+ITEM_VTABLE,VTABLE_TItem);
        guest_call(ctx,PSO3_TItem_SetEquipState,item,3);guest_call(ctx,PSO3_Object_Clear9cA4,item);guest_call(ctx,PSO3_TItem_RemoveFromIdList,item);
        guest_call(ctx,PSO3_TObjFieldBase_Dtor,item,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap58B0_Free,item);}
    ctx->gpr[3]=item;
}

/** 8005D49C PSO3_TItem_InsertIntoIdList (66 instructions).
 * r3=item. Insert by signed id, flag invalid/internal duplicate ids, shift later
 * pointers when needed and return its id. Preserve the original append path even
 * for an id equal to the final entry; do not add new duplicate handling. */
void port_TItem_InsertIntoIdList(CPUState* ctx){
    u32 item=ctx->gpr[3],id=g_u32(ctx,item+ITEM_ID),count=g_u32(ctx,SMALL_DATA(ITEM_ID_COUNT)),high=count-1,index=count;
    if(id==0xFFFFFFFFu){g_w32(ctx,SMALL_DATA(ITEM_ID_ALLOC_PENDING),1);ctx->gpr[3]=id;return;}
    if((s32)high>-1){u32 items=g_u32(ctx,SMALL_DATA(ITEM_ID_TABLE)),last=g_u32(ctx,items+high*4);
        if((s32)id<g_s32(ctx,last+ITEM_ID)){
            index=0;while((s32)index<(s32)high){u32 mid=(u32)((s32)(index+high)>>1),other=g_u32(ctx,items+mid*4);
                if(g_s32(ctx,other+ITEM_ID)<(s32)id)index=mid+1;else high=mid;}
            u32 other=g_u32(ctx,items+index*4);if(id==g_u32(ctx,other+ITEM_ID)){
                g_w32(ctx,SMALL_DATA(ITEM_ID_ALLOC_PENDING),1);ctx->gpr[3]=id;return;}
            guest_call(ctx,SDK_memmove,items+(index+1)*4,items+index*4,(count-index)*4);
        }
    }
    g_w32(ctx,g_u32(ctx,SMALL_DATA(ITEM_ID_TABLE))+index*4,item);g_w32(ctx,SMALL_DATA(ITEM_ID_COUNT),g_u32(ctx,SMALL_DATA(ITEM_ID_COUNT))+1);ctx->gpr[3]=id;
}

/** 8005B77C PSO3_TItem_InitFlagsFromRecord (30 instructions, including adjacent stubs).
 * r3=item,r4=record. Set text metadata and wrapped-item flags when present, retaining
 * existing flags and storing the combined text value as a short. */
void port_TItem_InitFlagsFromRecord(CPUState* ctx){
    u32 item=ctx->gpr[3],record=ctx->gpr[4];if(guest_call(ctx,PSO3_IsTextEntryNonEmpty,record)){
        g_w32(ctx,item+ITEM_FLAGS,g_u32(ctx,item+ITEM_FLAGS)|ITEM_FLAG_HAS_TEXT);g_w16(ctx,item+ITEM_TEXT_VALUE,guest_call(ctx,PSO3_TextEntry_GetCombinedValue,record));}
    if(guest_call(ctx,PSO3_ItemRec_IsWrapped,record))g_w32(ctx,item+ITEM_FLAGS,g_u32(ctx,item+ITEM_FLAGS)|ITEM_FLAG_WRAPPED);
}

/** 8005B6EC PSO3_TItem_AssignItemId (36 instructions).
 * r3=item. Keep existing ids; otherwise mark allocation pending and derive an online
 * card-event id in scene15, or allocate from the local slot's counter in other scenes. */
void port_TItem_AssignItemId(CPUState* ctx){
    u32 item=ctx->gpr[3],scene=guest_call(ctx,PSO3_Scene_GetCurrent_8000E9C8),sp=port_frame_enter(ctx,0x20);
    if(g_s32(ctx,item+ITEM_ID)==-1){g_w32(ctx,SMALL_DATA(ITEM_ID_ALLOC_PENDING),1);u32 id;
        if(scene==SCENE_CARD_EVENT){u32 slots=g_u32(ctx,G_SETDATA_TABLE_C),index=(u32)g_s16(ctx,item+ITEM_SLOT_INDEX);
            g_w32(ctx,sp+8,g_u32(ctx,slots+index*4));id=guest_call(ctx,PSO3_Item_MakeCardEventId,g_u16(ctx,sp+10));}
        else id=guest_call(ctx,PSO3_Stats_IncrementCounter,g_u32(ctx,G_GAME_HUD_SEAT)&0xFFFF);
        g_w32(ctx,item+ITEM_ID,id);}
    port_frame_leave(ctx,0x20);
}

static void motion_table22(CPUState* ctx,u32 base){
    u32 group=ctx->gpr[4],index=ctx->gpr[5],result=0;
    if(guest_call(ctx,PSO3_PlyMotion_IsClassGroupValid,group)&&guest_call(ctx,PSO3_CheckAtLeast19,index))result=g_u32(ctx,g_u32(ctx,base+group*4)+index*4);
    ctx->gpr[3]=result;
}
/** 801953E8 PSO3_PlyMotionSet_Field_ClassMotionTableA (29 instructions).
 * r4=class group,r5=motion index. Validate both, return the table-A pointer or0. */
void port_PlyMotionSet_Field_ClassMotionTableA(CPUState* ctx){motion_table22(ctx,G_PTR_PTR_DAT_6090);}
/** 80195374 PSO3_PlyMotionSet_Field_ClassMotionTableB (29 instructions).
 * r4=class group,r5=motion index. Validate both, return the table-B pointer or0. */
void port_PlyMotionSet_Field_ClassMotionTableB(CPUState* ctx){motion_table22(ctx,G_PTR_PTR_DAT_6270);}

/* TMotionGetterTable fields (named in readability round 3). */
enum {
    MOTIONTABLE_ENTRIES = 0x10,   /* array of 8-byte motion descriptors indexed by getter result */
};

/** 801952A8 PSO3_TMotionGetterTable_MarkRelatedEntries (51 instructions, including
 * adjacent lookup helper). r3=motion table. Query three related indices in order and
 * mark bit0x80 on each selected motion descriptor. */
void port_TMotionGetterTable_MarkRelatedEntries(CPUState* ctx){
    u32 table=ctx->gpr[3];for(u32 slot=0x44;slot<=0x4C;slot+=4){
        u32 index=guest_call(ctx,virtual_method(ctx,table,8,slot),table),entry=g_u32(ctx,table+MOTIONTABLE_ENTRIES+index*8);
        g_w16(ctx,entry+10,g_u16(ctx,entry+10)|0x80);}
}

/** 801847A8 PSO3_ChrCreate_LoadAfsAsset (44 instructions).
 * r3=character loader. Resolve entry id, open the selected archive, allocate its
 * sector-sized buffer and begin asynchronous reading into the current asset slot. */
void port_ChrCreate_LoadAfsAsset(CPUState* ctx){
    u32 loader=ctx->gpr[3],entry=guest_call(ctx,PSO3_UIObject_DeleteByName,loader),archive=g_u32(ctx,G_NAMETBL+g_u32(ctx,loader+CHRLOAD_ARCHIVE)*16);
    u32 file=guest_call(ctx,SDK_ADXF_OpenAfs,archive,entry);g_w32(ctx,loader+CHRLOAD_FILE,file);if(!file)return;
    g_w32(ctx,loader+0x20,0);g_w32(ctx,loader+0x24,0);u32 sectors=guest_call(ctx,SDK_ADXF_GetFsizeSct,g_u32(ctx,loader+CHRLOAD_FILE));
    u32 buffer=guest_call(ctx,PSO3_SysAlloc2_8002C6BC,sectors<<AFS_SECTOR_SHIFT);g_w32(ctx,loader+CHRLOAD_BUFFERS+g_u32(ctx,loader+CHRLOAD_SLOT)*4,buffer);
    if(buffer){u32 dest=g_u32(ctx,loader+CHRLOAD_BUFFERS+g_u32(ctx,loader+CHRLOAD_SLOT)*4);
        guest_call(ctx,SDK_ADXF_ReadNw,g_u32(ctx,loader+CHRLOAD_FILE),sectors,dest);g_w32(ctx,loader+CHRLOAD_STATE,2);}
}

/** 8006B2C8 PSO3_TAdxFileHandle_OpenAfsGetSize (25 instructions).
 * r3=file handle,r4=entry id. In openable state1 close its old file, open the new
 * entry and cache its sector size if successful. Return the current file pointer. */
void port_TAdxFileHandle_OpenAfsGetSize(CPUState* ctx){
    u32 handle=ctx->gpr[3],entry=ctx->gpr[4];if(g_s32(ctx,handle+ADXH_STATE)==1){guest_call(ctx,PSO3_TAdxFileHandle_CloseFile,handle);
        g_w32(ctx,handle+ADXH_FILE,guest_call(ctx,SDK_ADXF_OpenAfs,g_u32(ctx,handle+ADXH_ARCHIVE),entry));u32 file=g_u32(ctx,handle+ADXH_FILE);
        if(file)g_w32(ctx,handle+ADXH_SECTORS,guest_call(ctx,SDK_ADXF_GetFsizeSct,file));}
    ctx->gpr[3]=g_u32(ctx,handle+ADXH_FILE);
}

/** 8006AF3C PSO3_Bits32_SetAndTest2 (35 instructions).
 * r3=loader. Acquire shared read ownership if needed, open its AFS entry, obtain its
 * size and start reading into shared compressed storage; enter state2 on success. */
void port_Bits32_SetAndTest2(CPUState* ctx){
    u32 loader=ctx->gpr[3];if(!guest_call(ctx,PSO3_Bits32_Test_8001968C,loader+ADXL_BITS,4)){
        if(g_s32(ctx,SMALL_DATA(ADX_LOAD_OWNER))==1)return;g_w32(ctx,SMALL_DATA(ADX_LOAD_OWNER),1);guest_call(ctx,PSO3_Bits32_Set,loader+ADXL_BITS,4);}
    if(guest_call(ctx,PSO3_TAdxFileHandle_OpenAfsGetSize,loader,g_u32(ctx,loader+ADXL_ENTRY))){guest_call(ctx,PSO3_Object_GetCE,loader);
        guest_call(ctx,PSO3_ADXF_ReadNw_Thunk,loader,g_u32(ctx,SMALL_DATA(ADX_SHARED_BUFFER)));g_w32(ctx,loader+ADXL_STATE,2);}
}

/** 8006ADFC PSO3_TAdxFileHandle_CloseAndClearBits (26 instructions).
 * r3=loader. Close its file, set completion bit2, release shared ownership/bit4 when
 * held, then reset its load state0. */
void port_TAdxFileHandle_CloseAndClearBits(CPUState* ctx){
    u32 loader=ctx->gpr[3];guest_call(ctx,PSO3_TAdxFileHandle_CloseFile,loader);guest_call(ctx,PSO3_Bits32_Set,loader+ADXL_BITS,2);
    if(guest_call(ctx,PSO3_Bits32_Test_8001968C,loader+ADXL_BITS,4)){g_w32(ctx,SMALL_DATA(ADX_LOAD_OWNER),0);guest_call(ctx,PSO3_Flags_AndNot_8001967C,loader+ADXL_BITS,4);}
    g_w32(ctx,loader+ADXL_STATE,0);
}
