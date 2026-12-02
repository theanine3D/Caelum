/* Batch19: shared PAL reward/deck menus, texture loading and battle/field helpers. */
#include "port.h"
#include "layout.h"
#include "leafops.h"
enum { VTABLE19=0x18, ITEM_ID19=0xD8, CARD_LOADER_VTABLE19=VTABLE_TCardTexLoad,
       ROOT_VTABLE19=G_ROOT_VTABLE19, CRYPT_CURSOR19=0x82C, CRYPT_END19=0x830 };
/* Field offsets of the game objects used below (names by what the ported code does with them). */
enum {
    /* TObject base: vtable slots */
    VSLOT_DEF_READY=0xC8,
    /* enemy (TObjEnemyBase) */
    ENEMY_POS_X=0x38, ENEMY_POS_Y=0x3C, ENEMY_POS_Z=0x40,
    ENEMY_DEFINITION=0x2B0, ENEMY_HIT_CENTER=0x2FC, ENEMY_HIT_CENTER_Y=0x300, ENEMY_HIT_CENTER_Z=0x304,
    DEF_HIT_HEIGHT=0x10,
    /* item object */
    ITEMOBJ_DEF_PTR=0xF4, ITEMOBJ_24=0x24, ITEMOBJ_ID=0x17A, ITEMOBJ_DEF_184=0x184, ITEMOBJ_DEF_188=0x188,
    ITEMOBJ_DEF_18C=0x18C, ITEMOBJ_DEF_190=0x190,
    /* card texture loader (TCardTexLoad) */
    CARDTEX_ACTIVE=0x1C, CARDTEX_BUFFER=0x20, CARDTEX_KIND=0x24, CARDTEX_FLAG_25=0x25, CARDTEX_SHORT_26=0x26,
    CARDTEX_ADXF=0x2C, CARDTEX_FILE_ID=0x28, CARDTEX_TEX_LIST=0x30, CARDTEX_LIST_STATE=0x34, CARDTEX_LIST_STORAGE=0x38,
    CARDTEX_LIST_3C=0x3C, CARDTEX_44=0x44, CARDTEX_48=0x48, CARDTEX_4C=0x4C, CARDTEX_CLIENT=0x50,
    CARDTEX_KIND_ADXF=1, CARDTEX_KIND_TEXTURE=2, CARDTEX_BUFFER_SIZE=0x9800,
    /* field object (TObjRootBase) */
    ROOTOBJ_ID=0x1C, ROOTOBJ_FLAGS_1E=0x1E, ROOTOBJ_20=0x20, ROOTOBJ_24=0x24, ROOTOBJ_28=0x28, ROOTOBJ_2A=0x2A, ROOTOBJ_2C=0x2C,
    ROOTOBJ_30=0x30, ROOTOBJ_34=0x34, ROOTOBJ_POS=0x38, ROOTOBJ_POS_PREV1=0x44, ROOTOBJ_POS_PREV2=0x50,
    ROOTOBJ_ROT=0x5C, ROOTOBJ_SCALE=0x68, ROOTOBJ_VEC_74=0x74, ROOTOBJ_SETREC=0x80,
    /* owned task */
    OWNEDTASK_VTABLE=8, OWNEDTASK_OWNER=0xC, OWNEDTASK_RESULT=0x10,
    /* reward screens / menu sequence (TCCMenuSeqBase) */
    MENUSEQ_STATE=0x34, MENUSEQ_DEP_A=0x60, MENUSEQ_DEP_B=0x64,
    GETCARD_NEXT_STATE=0x330, GETCARD_PENDING=0x334,
    /* time-limit text */
    TIMELIMIT_TEXT_LEN=0x14,
    /* timed sound object (TTimerDeleteD) */
    /* frame item (TCFrameItem) */
    FRM_HELPER_VT=0x88, FRM_AE_OBJ=0x90, FRM_XFORM=0x94, FRM_LAYOUT_FRAME=0xC4, FRM_ANCHOR=0xD0,
    TIMERSND_TICKS=0x1C, TIMERSND_POSITIONED=0x1E, TIMERSND_SOUND=0x20, TIMERSND_POS=0x24
};
/* Globals (r13-relative) and offsets used by the functions of this pass. */
#define ITEM_TABLE_COUNT G_ITEM_TABLE_COUNT   /* number of entries in the sorted item pointer array */
#define ITEM_TABLE_PTR G_ITEM_TABLE_PTR     /* the sorted item pointer array */
#define COMBO_TABLE_OWNER G_COMBO_TABLE_OWNER  /* owner of the loaded combo table */
#define INT_TO_DOUBLE_BIAS_DECKEDIT G_INT_TO_DOUBLE_BIAS_DECKEDIT /* f64 2^52+2^31 (4330000080000000): int-to-double bias */
#define INT_TO_DOUBLE_BIAS_RESULT G_INT_TO_DOUBLE_BIAS_RESULT   /* the same bias constant, second copy */
enum {
    /* stack slots */
    STK_STATMOD=8, STK_STATMOD_B=10, STK_STATMOD_VALUE=12,
    STK_PAIR_TEMP=8, STK_CIPHER=8, STK_REL_ENTRY=8, STK_REL_BUFFER=0x24, STK_REL_SIZE=0x28,
    /* stat-mod source record (8 bytes each) */
    STATMOD_SRC_B=1, STATMOD_SRC_VALUE=4, STATMOD_SRC_SIZE=8,
    /* card city door */
    DOOR_STATE=0xAC, DOOR_DATA=0xB8, DOOR_DATA_RADIUS=8, DOOR_STATE_CLOSING=3,
    VSLOT_DOOR_OUTSIDE_RADIUS=0x38, VSLOT_DOOR_START_CLOSE=0x4C,
    /* combo table owner / table */
    COMBO_OWNER_TABLE=0x1C, COMBO_TABLE_COUNT=4,
    /* object holding two four-element arrays */
    ARRAYOBJ_ARRAY_A=4, ARRAYOBJ_ARRAY_B=0x14,
    /* encrypted blob header */
    BLOB_SIZE=0, BLOB_SEED=4, BLOB_PAYLOAD=8,
    /* deck editor / personal result screen time-limit text */
    DECKEDIT_TIMELIMIT_TEXT=0xD18, DECKEDIT_TIMELIMIT_TEXT_B=0xD08, DECKEDIT_LAYOUT=0x24D4,
    LAYOUT_ELEMENTS=0x1C, TIMELIMIT_ELEMENT_ID=0x42,
    RESULT_TIMELIMIT_TEXT=0x76C
};
static u32 virtual_method(CPUState* ctx,u32 object,u32 field,u32 slot){return g_u32(ctx,g_u32(ctx,object+field)+slot);}
static void set_fpr(CPUState* ctx,double value){ctx->fpr[1]=value;ctx->ps1[1]=value;}

/** 8005D368 PSO3_TItem_FindById (28 instructions).
 * r3=signed item id. Lower-bound search the sorted item pointer array, then check equality.
 * The original still probes slot zero for an empty list; preserve that sentinel lookup. */
void port_TItem_FindById(CPUState* ctx){
    /* search range = [0, count-1] over the sorted item pointer array */
    s32 id=(s32)ctx->gpr[3];u32 low=0,high=g_u32(ctx,ITEM_TABLE_COUNT)-1;
    u32 items=g_u32(ctx,ITEM_TABLE_PTR);
    /* binary lower-bound search by item id */
    while((s32)low<(s32)high){
        u32 middle=(u32)((s32)(low+high)>>1),item=g_u32(ctx,items+middle*4);
        if(g_s32(ctx,item+ITEM_ID19)<id)low=middle+1;else high=middle;
    }
    /* hit only if the found item has exactly this id (else null) */
    u32 item=g_u32(ctx,items+low*4);ctx->gpr[3]=item&&g_s32(ctx,item+ITEM_ID19)==id?item:0;
}

/** 801D9544 PSO3_TV3Crypt_V3Crypt_Next (47 instructions, including adjacent refresh helper).
 * r3=cipher. Advance its key cursor, invoke virtual refresh exactly at the end,
 * then return the next cipher word. Mutates network encryption state. */
void port_TV3Crypt_V3Crypt_Next(CPUState* ctx){
    /* advance the cursor by one key word */
    u32 cipher=ctx->gpr[3],next=g_u32(ctx,cipher+CRYPT_CURSOR19)+4;
    g_w32(ctx,cipher+CRYPT_CURSOR19,next);
    /* cursor reached the end of the key table: call the virtual refresh (vtable slot 8 of the object's table at +0) */
    if(next==g_u32(ctx,cipher+CRYPT_END19))guest_call(ctx,virtual_method(ctx,cipher,0,8),cipher);
    /* return the key word at the (possibly reset) cursor */
    ctx->gpr[3]=g_u32(ctx,g_u32(ctx,cipher+CRYPT_CURSOR19));
}

/** 800176D4 PSO3_TObjEnemyBase_UpdateHitCenter (25 instructions).
 * r3=enemy. Copy position to hit center, adding the definition's scaled height when present.
 * Use the PPC fused-single helper to preserve rounding and exception behavior. */
void port_TObjEnemyBase_UpdateHitCenter(CPUState* ctx){
    u32 enemy=ctx->gpr[3],definition=g_u32(ctx,enemy+ENEMY_DEFINITION);
    if(definition){
        /* hit center X = position X */
        g_w32(ctx,enemy+ENEMY_HIT_CENTER,g_u32(ctx,enemy+ENEMY_POS_X));
        /* hit center Y = position Y + definition height * 0.5 (fused multiply-add, f32 0.5 from the constant pool) */
        ctx->fpr[0]=g_f32(ctx,enemy+ENEMY_POS_Y);ctx->ps1[0]=ctx->fpr[0];
        set_fpr(ctx,g_f32(ctx,definition+DEF_HIT_HEIGHT));
        ctx->fpr[2]=g_f32(ctx,GUEST_R2-0x7FB0);ctx->ps1[2]=ctx->fpr[2];
        lf_fma(ctx,0,2,1,0,1,0,0);g_w32(ctx,enemy+ENEMY_HIT_CENTER_Y,lf_f32bits((float)ctx->fpr[0]));
        /* hit center Z = position Z */
        g_w32(ctx,enemy+ENEMY_HIT_CENTER_Z,g_u32(ctx,enemy+ENEMY_POS_Z));
    /* no definition: hit center is a plain copy of the position vector */
    }else guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,enemy+ENEMY_HIT_CENTER,enemy+ENEMY_POS_X);
}

/** 80065BD8 PSO3_Item_ApplyDefFromId (40 instructions).
 * r3=item. When its definition is missing, resolve its signed short id, copy definition
 * pointers in original order, and invoke the item's definition-ready method. */
void port_Item_ApplyDefFromId(CPUState* ctx){
    /* already has a definition: nothing to do */
    u32 item=ctx->gpr[3];if(g_u32(ctx,item+ITEMOBJ_DEF_PTR))return;
    /* the item id must exist (-1 = none) */
    s32 id=g_s16(ctx,item+ITEMOBJ_ID);if(id==-1||guest_call(ctx,PSO3_Item_ExistsById,(u32)id)!=1)return;
    u32 node=guest_call(ctx,PSO3_Item_FindNodeById,(u32)g_s16(ctx,item+ITEMOBJ_ID));if(!node)return;
    /* copy the definition pointers in the original order */
    g_w32(ctx,item+ITEMOBJ_DEF_PTR,g_u32(ctx,node));g_w32(ctx,item+ITEMOBJ_DEF_190,g_u32(ctx,node+4));
    g_w32(ctx,item+ITEMOBJ_24,g_u32(ctx,node+0x10));g_w32(ctx,item+ITEMOBJ_DEF_184,g_u32(ctx,node+0x14));
    g_w32(ctx,item+ITEMOBJ_DEF_188,g_u32(ctx,node+8));g_w32(ctx,item+ITEMOBJ_DEF_18C,g_u32(ctx,node+0xC));
    /* tell the item its definition is ready (vtable slot 0xC8) */
    guest_call(ctx,virtual_method(ctx,item,VTABLE19,VSLOT_DEF_READY),item);
}

/** 80065D34 PSO3_TItemEquipBase_StatMod_GetOwnerSlot (41 instructions).
 * r3=item,r4=three stat-mod records. Convert each byte/float record to the guest
 * stack format and apply it to owner slots 0..2 for kind0, otherwise 3..5. */
void port_TItemEquipBase_StatMod_GetOwnerSlot(CPUState* ctx){
    u32 item=ctx->gpr[3],records=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    /* first owner slot: 0 for kind 0, else 3 */
    if(records){u32 first=(guest_call(ctx,PSO3_TItem_GetKind,item)&255)?3:0;
        for(u32 i=0;i<3;i++,records+=STATMOD_SRC_SIZE){
            /* build the stat-mod on the stack from the source record, then apply it to owner slot first+i */
            guest_call(ctx,PSO3_TItemEquipBase_StatMod_CtorThunk,sp+STK_STATMOD);g_w16(ctx,sp+STK_STATMOD,(u32)g_s8(ctx,records));
            g_w16(ctx,sp+STK_STATMOD_B,g_u8(ctx,records+STATMOD_SRC_B));g_w32(ctx,sp+STK_STATMOD_VALUE,g_u32(ctx,records+STATMOD_SRC_VALUE));
            u32 owner=guest_call(ctx,PSO3_TItem_GetOwnerSlot,item);guest_call(ctx,PSO3_Table_ProcessEntry4,sp+STK_STATMOD,owner,first+i);
        }
    }
    port_frame_leave(ctx,0x20);
}

/** 8005FEF0 PSO3_ItemCode_MatchesByClass (51 instructions).
 * r3/r4=item codes. Require equal class/subclass, then compare with the class-specific mask. */
void port_ItemCode_MatchesByClass(CPUState* ctx){
    u32 a=ctx->gpr[3],b=ctx->gpr[4],mask=0;
    /* both codes must exist and share class (byte 0) and subclass (byte 1) */
    if(!a||!b||g_u8(ctx,a)!=g_u8(ctx,b)||g_u8(ctx,a+1)!=g_u8(ctx,b+1)){ctx->gpr[3]=0;return;}
    /* class-specific compare mask (0x41 = also compare the extra field; classes 2 and 4 use no bits) */
    switch(g_u8(ctx,a)){
        case 0:mask=0x41;break;case 1:mask=1;break;case 2:break;
        case 3:mask=g_u8(ctx,a+1)==2?0x41:1;break;case 4:break;
        default:ctx->gpr[3]=0;return;
    }
    /* compare the two codes under that mask */
    guest_call(ctx,PSO3_ItemCode_Matches,a,b,mask);
}

/** 800B1954 PSO3_Flags_AreCompatible (61 instructions).
 * r3/r4=collision flags. Require shared enable/category bits, reject symmetric
 * category exclusions (8/0x2000,16/0x4000,32/0x8000,64/0x10000,128/0x40000). */
void port_Flags_AreCompatible(CPUState* ctx){
    /* compatible needs the enable bit (1) and a category bit (2 or 4) in common */
    u32 a=ctx->gpr[3],b=ctx->gpr[4],shared=a&b;int ok=(shared&1)&&(shared&6);
    /* each own-category flag excludes its paired other-category flag, in either direction */
    static const u32 own[]={8,16,32,64,128},other[]={0x2000,0x4000,0x8000,0x10000,0x40000};
    for(unsigned i=0;ok&&i<5;i++)if(((a&own[i])&&(b&other[i]))||((b&own[i])&&(a&other[i])))ok=0;
    ctx->gpr[3]=ok;
}

/** 80099E58 PSO3_List_SortByLeadingPair (52 instructions).
 * r3=count/pointer list. Stable bubble-sort four-byte records by their signed leading
 * halfword, using the original guest temporary and copy calls. Return list-present status. */
void port_List_SortByLeadingPair(CPUState* ctx){
    u32 list=ctx->gpr[3],sp=port_frame_enter(ctx,0x30);guest_call(ctx,PSO3_Struct_Clear2Halfs,sp+STK_PAIR_TEMP);
    /* no record data: return 0 */
    if(!guest_call(ctx,PSO3_Object_Get4K,list)){ctx->gpr[3]=0;port_frame_leave(ctx,0x30);return;}
    /* bubble sort: each pass shrinks the compared range by one record */
    u32 count=guest_call(ctx,PSO3_Object_Get0C,list);
    while((s32)(--count)>0){
        u32 record=guest_call(ctx,PSO3_Object_Get4K,list);
        for(u32 i=0;(s32)i<(s32)count;i++,record+=4){
            s32 next=(s16)guest_call(ctx,PSO3_Object_GetSignedHalf0F,record+4);
            s32 current=(s16)guest_call(ctx,PSO3_Object_GetSignedHalf0F,record);
            /* out of order: swap the two records through the stack temporary */
            if(current>next){guest_call(ctx,PSO3_Struct_Copy2SignedHalfsB,sp+STK_PAIR_TEMP,record);guest_call(ctx,PSO3_Struct_Copy2SignedHalfsB,record,record+4);guest_call(ctx,PSO3_Struct_Copy2SignedHalfsB,record+4,sp+STK_PAIR_TEMP);}
        }
    }
    ctx->gpr[3]=1;port_frame_leave(ctx,0x30);
}

/** 802595D8 PSO3_Board_IsPassable (29 instructions).
 * r3=x,r4=y. Return true for a valid type1 square on the shared battle board. */
void port_Board_IsPassable(CPUState* ctx){
    /* square must be inside the board and of type 1 (passable) */
    u32 x=ctx->gpr[3],y=ctx->gpr[4];
    ctx->gpr[3]=guest_call(ctx,PSO3_Board_IsValidSquare,G_GAME_BOARD_DIMS,x,y)
        &&(s8)guest_call(ctx,PSO3_Board_GetSquareType,G_GAME_BOARD_DIMS,x,y)==1;
}

/** 800B92B0 PSO3_TObjCardCityDoor_StateOpen (25 instructions).
 * r3=door. When outside its open radius, enter closing state3 and invoke its transition. */
void port_TObjCardCityDoor_StateOpen(CPUState* ctx){
    /* f1 = open radius from the door data; virtual check whether the player is still inside it */
    u32 door=ctx->gpr[3],data=g_u32(ctx,door+DOOR_DATA);set_fpr(ctx,g_f32(ctx,data+DOOR_DATA_RADIUS));
    /* outside: switch to closing state and run the transition method */
    if(!guest_call(ctx,virtual_method(ctx,door,VTABLE19,VSLOT_DOOR_OUTSIDE_RADIUS),door,data)){
        g_w32(ctx,door+DOOR_STATE,DOOR_STATE_CLOSING);guest_call(ctx,virtual_method(ctx,door,VTABLE19,VSLOT_DOOR_START_CLOSE),door);}
}

/** 8030ED58 PSO3_ComboTable_GetEntry (28 instructions).
 * r3=signed combo index. Resolve the loaded combo table, validate the signed count,
 * and return its indexed pointer, or zero. */
void port_ComboTable_GetEntry(CPUState* ctx){
    s32 index=(s32)ctx->gpr[3];u32 owner=g_u32(ctx,COMBO_TABLE_OWNER),result=0;
    /* table is valid only if loaded and the index is in 0..count-1; then fetch its entry pointer array */
    if(owner){u32 table=g_u32(ctx,owner+COMBO_OWNER_TABLE);
        if(index>=0&&g_s16(ctx,table+COMBO_TABLE_COUNT)>index){u32 entries=guest_call(ctx,PSO3_Object_InitDefault,table);result=g_u32(ctx,entries+(u32)index*4);}}
    ctx->gpr[3]=result;
}

/** 80227D14 PSO3_TCardTexLoad_Release (32 instructions).
 * r3=card texture loader. Release loaded textures or its open ADXF file, clear state,
 * and decrement the shared active-load count if this loader contributed to it. */
void port_TCardTexLoad_Release(CPUState* ctx){
    u32 loader=ctx->gpr[3];
    /* release whatever the loader holds: loaded textures (kind 2) or an open ADXF file (kind 1) */
    if(g_u8(ctx,loader+CARDTEX_KIND)==CARDTEX_KIND_TEXTURE)guest_call(ctx,PSO3_Nj_ReleaseTexture_Thunk2,loader+CARDTEX_TEX_LIST);
    if(g_u8(ctx,loader+CARDTEX_KIND)==CARDTEX_KIND_ADXF)guest_call(ctx,SDK_ADXF_Close,g_u32(ctx,loader+CARDTEX_ADXF));
    /* clear the kind and file id */
    g_w8(ctx,loader+CARDTEX_KIND,0);g_w32(ctx,loader+CARDTEX_FILE_ID,0xFFFFFFFFu);
    /* if this loader was counted as an active load, drop the shared count (r13-0x446C) */
    if(g_u32(ctx,loader+CARDTEX_ACTIVE))g_w32(ctx,SMALL_DATA(-0x446C),g_u32(ctx,SMALL_DATA(-0x446C))-1);
    g_w32(ctx,loader+CARDTEX_ACTIVE,0);
}

/** 80093B74 PSO3_Array_DestroyAndFree (29 instructions).
 * r3=object,r4=delete flag. Destroy its two four-element arrays in reverse field order,
 * optionally free the object for a positive signed short flag; return the original object. */
void port_Array_DestroyAndFree(CPUState* ctx){
    /* destroy the later array first, then the earlier one; free the object itself only for a positive flag */
    u32 object=ctx->gpr[3],flag=ctx->gpr[4];if(object){
        guest_call(ctx,SDK___destroy_arr,object+ARRAYOBJ_ARRAY_B,PSO3_SysFree_ThunkAC,4,4);
        guest_call(ctx,SDK___destroy_arr,object+ARRAYOBJ_ARRAY_A,PSO3_SysFree_ThunkAC,4,4);
        if((s16)flag>0)guest_call(ctx,PSO3_SysFree_8002C634,object);}
    ctx->gpr[3]=object;
}

/** 8004CDC0 PSO3_Blob_DecryptDecompress (31 instructions).
 * r3=blob,r4=blob bytes,r5=output,r6=output capacity. Validate decoded size,
 * initialize a guest V2 cipher, decrypt the payload in place, PRS-decompress, return size. */
void port_Blob_DecryptDecompress(CPUState* ctx){
    u32 blob=ctx->gpr[3],bytes=ctx->gpr[4],output=ctx->gpr[5],capacity=ctx->gpr[6];
    /* header: decoded size, then the cipher seed; the payload follows */
    u32 size=g_u32(ctx,blob+BLOB_SIZE),seed=g_u32(ctx,blob+BLOB_SEED),sp=port_frame_enter(ctx,0x110);
    /* fits the output buffer: set up the cipher on the stack, decrypt in place, then PRS-decompress */
    if(size<=capacity){guest_call(ctx,PSO3_V2Crypt_InitZero,sp+STK_CIPHER);guest_call(ctx,PSO3_V2Crypt_Init,sp+STK_CIPHER,seed);
        guest_call(ctx,PSO3_V2Crypt_Crypt,sp+STK_CIPHER,blob+BLOB_PAYLOAD,bytes-BLOB_PAYLOAD);guest_call(ctx,PSO3_PRS_Decompress,blob+BLOB_PAYLOAD,output);}
    /* too large: return 0 */
    else size=0;
    ctx->gpr[3]=size;port_frame_leave(ctx,0x110);
}

/** 8004CB78 PSO3_RelFile_ApplyAndDestroy (29 instructions).
 * r3=REL buffer,r4=signed size. Build the temporary file entry, relocate positive-size
 * data, always destroy the temporary, and return the relocation result or zero. */
void port_RelFile_ApplyAndDestroy(CPUState* ctx){
    u32 buffer=ctx->gpr[3],size=ctx->gpr[4],result=0,sp=port_frame_enter(ctx,0x50);
    /* temporary file entry on the stack */
    guest_call(ctx,PSO3_Object_CtorThunk26,sp+STK_REL_ENTRY);
    /* non-empty file: point the entry at the buffer and apply the relocations */
    if((s32)size>0){g_w32(ctx,sp+STK_REL_BUFFER,buffer);g_w32(ctx,sp+STK_REL_SIZE,size);result=guest_call(ctx,PSO3_RelFile_ApplyRelocations,sp+STK_REL_ENTRY);}
    /* always destroy the temporary entry */
    guest_call(ctx,PSO3_TFileEntry_Dtor,sp+STK_REL_ENTRY,0xFFFFFFFFu);ctx->gpr[3]=result;port_frame_leave(ctx,0x50);
}

/** 80228170 PSO3_TCardTexLoad_Ctor (51 instructions).
 * r3=loader,r4=parent. Construct its texture list and 0x9800-byte buffer, register
 * the first loader, and initialize card/load state. Return the loader. */
void port_TCardTexLoad_Ctor(CPUState* ctx){
    /* base constructor, then the TCardTexLoad vtable */
    u32 loader=ctx->gpr[3],parent=ctx->gpr[4];guest_call(ctx,PSO3_TObject_Ctor_80134A60,loader,parent);
    g_w32(ctx,loader+VTABLE19,CARD_LOADER_VTABLE19);g_w32(ctx,loader,g_u32(ctx,G_VTABLE_PTR_TCARDTEXLOAD));
    /* construct the texture list (0x8038BD44) in place */
    guest_call(ctx,0x8038BD44,loader+CARDTEX_TEX_LIST,loader+CARDTEX_LIST_STORAGE,g_u32(ctx,SMALL_DATA(-0x4474)),1);
    g_w32(ctx,loader+CARDTEX_LIST_3C,0);g_w32(ctx,loader+CARDTEX_LIST_STATE,1);g_w32(ctx,loader+CARDTEX_FILE_ID,0xFFFFFFFFu);g_w8(ctx,loader+CARDTEX_KIND,0);
    /* allocate the 0x9800-byte load buffer */
    g_w32(ctx,loader+CARDTEX_BUFFER,guest_call(ctx,PSO3_OperatorNew_800A5494,CARDTEX_BUFFER_SIZE));
    /* count this loader (r13-0x4470) and register it as the first loader (r13-0x4468) if none is */
    g_w32(ctx,G_CARD_TEX_LOADER_COUNT,g_u32(ctx,G_CARD_TEX_LOADER_COUNT)+1);g_w32(ctx,loader+CARDTEX_CLIENT,0);
    if(!g_u32(ctx,G_CARD_TEX_FIRST_LOADER))g_w32(ctx,G_CARD_TEX_FIRST_LOADER,loader);
    /* initial card/load state */
    g_w16(ctx,loader+CARDTEX_SHORT_26,0);g_w32(ctx,loader+CARDTEX_44,0xFFFFFFFFu);g_w32(ctx,loader+CARDTEX_48,0);
    g_w32(ctx,loader+CARDTEX_4C,0);g_w8(ctx,loader+CARDTEX_FLAG_25,1);g_w32(ctx,loader+CARDTEX_ACTIVE,0);ctx->gpr[3]=loader;
}

/** 802280C4 PSO3_TCardTexLoad_Dtor (43 instructions).
 * r3=loader,r4=delete flag. Release textures/buffer, unregister and unlink its client,
 * destroy its base, optionally free for a positive signed short flag; return the loader. */
void port_TCardTexLoad_Dtor(CPUState* ctx){
    u32 loader=ctx->gpr[3],flag=ctx->gpr[4];if(loader){
        /* release textures, then free the load buffer */
        g_w32(ctx,loader+VTABLE19,CARD_LOADER_VTABLE19);guest_call(ctx,PSO3_TCardTexLoad_Release,loader);
        u32 buffer=g_u32(ctx,loader+CARDTEX_BUFFER);if(buffer){guest_call(ctx,PSO3_OperatorDelete_800A546C,buffer);g_w32(ctx,loader+CARDTEX_BUFFER,0);}
        /* unregister: drop the loader count (r13-0x4470) and the first-loader slot (r13-0x4468) */
        u32 count=g_u32(ctx,G_CARD_TEX_LOADER_COUNT),first=g_u32(ctx,G_CARD_TEX_FIRST_LOADER);g_w32(ctx,G_CARD_TEX_LOADER_COUNT,count-1);
        if(first==loader)g_w32(ctx,G_CARD_TEX_FIRST_LOADER,0);
        /* clear the client's back pointer to this loader */
        u32 client=g_u32(ctx,loader+CARDTEX_CLIENT);if(client)g_w32(ctx,client,0);
        guest_call(ctx,PSO3_TObject_Dtor,loader,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,loader);
    }
    ctx->gpr[3]=loader;
}

/** 800C61C0 PSO3_TObjRootBase_Ctor (52 instructions).
 * r3=field object,r4=parent. Initialize ids, flags, position history, rotation and unit
 * scale after the base constructor. Return the object. */
void port_TObjRootBase_Ctor(CPUState* ctx){
    u32 object=ctx->gpr[3],parent=ctx->gpr[4];guest_call(ctx,PSO3_TObject_Ctor_80134A60,object,parent);
    /* ids and flags (0xFFFF = none) */
    g_w32(ctx,object+VTABLE19,ROOT_VTABLE19);g_w32(ctx,object+ROOTOBJ_30,0);
    g_w16(ctx,object+ROOTOBJ_ID,0xFFFF);g_w16(ctx,object+ROOTOBJ_28,0xFFFF);g_w16(ctx,object+ROOTOBJ_2A,0);g_w16(ctx,object+ROOTOBJ_2C,0xFFFF);
    g_w32(ctx,object+ROOTOBJ_20,1);g_w32(ctx,object+ROOTOBJ_24,0);g_w32(ctx,object+ROOTOBJ_34,0);g_w32(ctx,object+ROOTOBJ_SETREC,0);
    /* position = (f32 0.0 x3), copied into the two position-history vectors */
    u32 zero=g_u32(ctx,GUEST_R2-0x69F0);for(u32 i=0;i<3;i++)g_w32(ctx,object+ROOTOBJ_POS+i*4,zero);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+ROOTOBJ_POS_PREV1,object+ROOTOBJ_POS);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,object+ROOTOBJ_POS_PREV2,object+ROOTOBJ_POS);
    /* rotation = 0 (integer zero x3) */
    for(u32 i=0;i<3;i++)g_w32(ctx,object+ROOTOBJ_ROT+i*4,0);
    /* scale = (f32 1.0 x3), then the vector at +0x74 = (f32 0.0 x3) */
    u32 one=g_u32(ctx,GUEST_R2-0x69E8);zero=g_u32(ctx,GUEST_R2-0x69F0);
    for(u32 i=0;i<3;i++)g_w32(ctx,object+ROOTOBJ_SCALE+i*4,one);
    for(u32 i=0;i<3;i++)g_w32(ctx,object+ROOTOBJ_VEC_74+i*4,zero);
    g_w16(ctx,object+ROOTOBJ_FLAGS_1E,0);ctx->gpr[3]=object;
}

/** 800C6134 PSO3_TObjRootBase_Dtor (35 instructions).
 * r3=field object,r4=delete flag. Clear its set-record bit1 for valid dynamic ids,
 * destroy the base, optionally free for a positive signed short flag; return the object. */
void port_TObjRootBase_Dtor(CPUState* ctx){
    u32 object=ctx->gpr[3],flag=ctx->gpr[4];if(object){
        g_w32(ctx,object+VTABLE19,ROOT_VTABLE19);
        /* dynamic ids (0x4000..0xFFFE) with a set record: clear the record's bit 1 (mask ~2) */
        if(g_u32(ctx,object+ROOTOBJ_SETREC)){u32 id=g_u16(ctx,object+ROOTOBJ_ID);
            if(id>=0x4000&&id<0xFFFF){guest_call(ctx,PSO3_Record_AndFlag2,object,0xFFFFFFFDu);g_w32(ctx,object+ROOTOBJ_SETREC,0);}}
        guest_call(ctx,PSO3_TObject_Dtor,object,0);if((s16)flag>0)guest_call(ctx,PSO3_Heap_Free,object);
    }
    ctx->gpr[3]=object;
}

/** 801E6128 PSO3_OwnedTask_Ctor (40 instructions, including adjacent constant helpers).
 * r3=task,r4=owner. Replace/delete the owner's previous task, install this task,
 * and clear its result/state words. Return the new task. */
void port_OwnedTask_Ctor(CPUState* ctx){
    /* install the task vtable and owner */
    u32 task=ctx->gpr[3],owner=ctx->gpr[4];g_w32(ctx,task+OWNEDTASK_VTABLE,G_VTABLE_TCARDREQUESTBASE2);g_w32(ctx,task+OWNEDTASK_OWNER,owner);g_w32(ctx,task+OWNEDTASK_RESULT,0);
    /* delete the owner's previous task (vtable slot 0x10, delete flag 1), then register this one */
    owner=g_u32(ctx,task+OWNEDTASK_OWNER);if(owner){u32 previous=g_u32(ctx,owner+OWNEDTASK_RESULT);
        if(previous)guest_call(ctx,virtual_method(ctx,previous,OWNEDTASK_VTABLE,0x10),previous,1);
        g_w32(ctx,g_u32(ctx,task+OWNEDTASK_OWNER)+OWNEDTASK_RESULT,task);}
    g_w32(ctx,task,0);g_w32(ctx,task+4,0);ctx->gpr[3]=task;
}

/** 802C4B38 PSO3_TCCAdGetCard_UpdateStates (59 instructions).
 * r3=reward screen. Dispatch its loaded state, process an unblocked queued transition,
 * then update the card information panel. */
void port_TCCAdGetCard_UpdateStates(CPUState* ctx){
    u32 screen=ctx->gpr[3];if(!g_u32(ctx,screen+MENUSEQ_DEP_A))return;
    static const u32 states[]={0,0,0,PSO3_TCCAdGetCard_StateLoad,PSO3_TCCAdGetCard_StateIntro,PSO3_TCCAdGetCard_StateSelectSlot,PSO3_TCCAdGetCard_StateShowCount,PSO3_TCCAdGetCard_StateSetupCardList,
        PSO3_TCCAdGetCard_StateFlipCard,PSO3_TCCAdGetCard_StateNextCard,PSO3_TCCAdGetCard_StateWaitReveal,PSO3_TCCAdGetCard_StateWaitReveal,PSO3_TCCAdGetCard_StateWaitReveal,PSO3_TCCAdGetCard_StateRollDrop,PSO3_TCCAdGetCard_StateFadeOut,PSO3_TCCMenuSeqBase_RequestClose};
    /* run the handler of the current state (states 0-2 have none) */
    u32 state=g_u32(ctx,screen+MENUSEQ_STATE);if(state<16&&states[state])guest_call(ctx,states[state],screen);
    /* a queued transition (pending bit 0) is applied once input is no longer blocked */
    if(!guest_call(ctx,PSO3_TCCAdGetCard_IsInputBlockedState,screen)&&(g_u32(ctx,screen+GETCARD_PENDING)&1)){
        guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,screen,g_u32(ctx,screen+GETCARD_NEXT_STATE));g_w32(ctx,screen+GETCARD_PENDING,g_u32(ctx,screen+GETCARD_PENDING)&~1u);}
    guest_call(ctx,PSO3_TCCAdGetCard_UpdateCardInfoPanel,screen);
}

/** 802C2C64 PSO3_TCCGetCardCtrl_UpdateStates (35 instructions).
 * r3=reward controller. Dispatch its ten reward/selection/completion states. */
void port_TCCGetCardCtrl_UpdateStates(CPUState* ctx){
    static const u32 states[]={PSO3_TCCGetCardCtrl_State0_RollRewards,PSO3_TCCGetCardCtrl_State1_ShowCardBacks,PSO3_TCCGetCardCtrl_State2_SelectCard,PSO3_TCCGetCardCtrl_State3_RevealCard,PSO3_TCCGetCardCtrl_State4_TradeOffer,
        PSO3_TCCGetCardCtrl_State5_StartCompletion,PSO3_TCCGetCardCtrl_State6_ShowCompCardIntro,PSO3_TCCGetCardCtrl_State7_AwardCompCard,PSO3_TCCGetCardCtrl_State8_FinishCompCard,PSO3_TCCMenuSeqBase_RequestClose};
    u32 screen=ctx->gpr[3],state=g_u32(ctx,screen+MENUSEQ_STATE);if(state<10)guest_call(ctx,states[state],screen);
}

/** 802812A8 PSO3_TCDeckEdit_Is255C_Thunk (26 instructions).
 * r3=deck editor,r4=slot. Reject state9, resolve its wrapped card index, return the card entry. */
void port_TCDeckEdit_Is255C_Thunk(CPUState* ctx){
    /* not in state 9: map the slot to a card index (wrapped); a valid index returns that card entry, else 0 */
    u32 editor=ctx->gpr[3],slot=ctx->gpr[4],result=0;
    if(!guest_call(ctx,PSO3_TCDeckEdit_Is255C,editor,9)){u32 index=guest_call(ctx,PSO3_Table_LookupWrapped24,editor,slot);
        if((s32)index>=0)result=guest_call(ctx,PSO3_Table1904_GetByCardIndex,editor,index);}
    ctx->gpr[3]=result;
}

/** 802811E8 PSO3_Table_WrapIndex (27 instructions).
 * r3=editor,r4=signed index. Wrap once by its rounded list size when wrapping is enabled. */
void port_Table_WrapIndex(CPUState* ctx){
    /* wrapping enabled: add the count to a negative index, subtract it from an index past the end */
    u32 editor=ctx->gpr[3],index=ctx->gpr[4];
    if(guest_call(ctx,PSO3_Object_Check8,editor)){u32 count=guest_call(ctx,PSO3_Object_RoundUpD34To4,editor);
        if((s32)index<0)index+=count;else if((s32)count<=(s32)index)index-=count;}
    ctx->gpr[3]=index;
}

/** 80257B58 PSO3_RecordList_CompactNonNull (39 instructions).
 * r4=records,r5=signed count. Stably compact records whose leading short is not -1,
 * then initialize each remaining 16-byte slot to its sentinel state. */
void port_RecordList_CompactNonNull(CPUState* ctx){
    /* pass 1: move records whose leading short is not -1 to the front, keeping their order */
    u32 records=ctx->gpr[4];s32 count=(s32)ctx->gpr[5];u32 used=0;
    for(s32 i=0;i<count;i++){u32 source=records+(u32)i*16;
        if(g_s16(ctx,source)!=-1){u32 dest=records+used*16;if(dest!=source)guest_call(ctx,PSO3_Record14_Copy,dest,source);used++;}}
    /* pass 2: reset the freed tail slots */
    for(u32 i=used;(s32)i<count;i++)guest_call(ctx,PSO3_Record_InitSentinels_8022EEF8,records+i*16);
}

/* TCFrameItem fields (named in readability round 3). */
enum {
    FRM_XFORM2_X = 0xA0,   /* f32 x of 2nd transformed point (vec3) */
    FRM_XFORM3_X = 0xAC,   /* f32 x of 3rd transformed point (vec3) */
    FRM_XFORM4_X = 0xB8,   /* f32 x of 4th transformed point (vec3) */
    FRM_ANCHOR2_X = 0xDC,   /* vec3 copy of the anchor (2nd anchor point) */
    FRM_ANCHOR3_X = 0xE8,   /* vec3 copy of the anchor (3rd anchor point) */
};

/** 80269154 PSO3_TCFrameItem_CreateAtPos (42 instructions).
 * r3=frame,r4=owner,r5=rect descriptor. Construct its base, install the derived vtable,
 * then initialize eight position vectors through the original chained copy return values. */
void port_TCFrameItem_CreateAtPos(CPUState* ctx){
    u32 frame=ctx->gpr[3],owner=ctx->gpr[4],rect=ctx->gpr[5];guest_call(ctx,PSO3_TCFrameItem_Ctor,frame,owner,rect);
    /* derived vtable (0x8047DD48) */
    g_w32(ctx,frame+FRM_HELPER_VT,G_CURSORFRAME_VTABLE_ADDR);g_w32(ctx,frame+FRM_AE_OBJ,0);
    /* base vector at FRM_LAYOUT_FRAME = (f32 0.0 x3), copied into the other seven vectors through the chained return values */
    u32 zero=g_u32(ctx,GUEST_R2-0x3D70);for(u32 i=0;i<3;i++)g_w32(ctx,frame+FRM_LAYOUT_FRAME+i*4,zero);
    u32 vector=guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,frame+FRM_XFORM,frame+FRM_LAYOUT_FRAME);
    vector=guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,frame+FRM_XFORM2_X,vector);vector=guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,frame+FRM_XFORM3_X,vector);
    guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,frame+FRM_XFORM4_X,vector);vector=guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,frame+FRM_ANCHOR,frame+FRM_LAYOUT_FRAME);
    vector=guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,frame+FRM_ANCHOR2_X,vector);guest_call(ctx,PSO3_Vec3_Copy_8000EF4C,frame+FRM_ANCHOR3_X,vector);ctx->gpr[3]=frame;
}

/** 802D1554 PSO3_TTimerDeleteD_Update (31 instructions).
 * r3=timed sound object. Decrement its signed short timer with wrapping; on expiry,
 * play the optional positional sound and mark the object for deletion. */
void port_TTimerDeleteD_Update(CPUState* ctx){
    /* count the timer down */
    u32 object=ctx->gpr[3];s16 ticks=(s16)(g_s16(ctx,object+TIMERSND_TICKS)-1);g_w16(ctx,object+TIMERSND_TICKS,(u32)ticks);
    /* expired: play the sound (at the stored position if flagged), then delete the object */
    if(ticks<0){u32 positioned=g_s16(ctx,object+TIMERSND_POSITIONED)!=0;
        guest_call(ctx,PSO3_SE_Play_80130608,g_u32(ctx,object+TIMERSND_SOUND),positioned?object+TIMERSND_POS:0,0,positioned);
        guest_call(ctx,PSO3_UIObject_MarkForDelete_80017B74,object);}
}

/* Shared implementation of the two original time-limit text functions. Keep their
 * 0x20-byte guest frame, biased integer scratch, PPC conversion and integer varargs CR. */
static void time_text19(CPUState* ctx,u32 screen,u32 frames,u32 text_offset,u32 bias_address){
    /* clamp negative frames to 0, clear the 0x14-byte text, get the frame step (frames per second) */
    u32 sp=port_frame_enter(ctx,0x20);if((s32)frames<0)frames=0;
    guest_call(ctx,SDK_memset,screen+text_offset,0,TIMELIMIT_TEXT_LEN);guest_call(ctx,PSO3_Video_GetFrameStep);
    /* PPC int-to-double via the biased magic number, then seconds = frames / step (single precision) */
    double step=ctx->fpr[1];u32 low=frames^0x80000000u;g_w32(ctx,sp+12,low);g_w32(ctx,sp+8,0x43300000);
    double magic=lf_f64(((u64)g_u32(ctx,bias_address)<<32)|g_u32(ctx,bias_address+4));
    double value=(float)(lf_f64(0x4330000000000000ULL|low)-magic);value=(float)(value/step);
    /* convert to integer (fctiw), spill it to the stack as the original does */
    u64 bits=lf_f64bits(value),converted;if(ppc_fctiw(ctx,value,true,&converted))bits=converted;
    g_w32(ctx,sp+16,(u32)(bits>>32));g_w32(ctx,sp+20,(u32)bits);
    ctx->fpr[0]=lf_f64(bits);ctx->ps1[0]=value;ctx->fpr[2]=magic;
    /* format string = text table 0x29 entry 0x15; print the seconds as an integer into the text (max 0x13 chars) */
    u32 format=guest_call(ctx,PSO3_Text_GetString_8008DBDC,0x29,0x15);ctx->cr&=~(1u<<25);
    guest_call(ctx,SDK_snprintf,screen+text_offset,0x13,format,(u32)bits);port_frame_leave(ctx,0x20);
}

/** 80280B08 PSO3_TCDeckEditSubBase_SetTimeLimitText (48 instructions).
 * r3=editor,r4=frames. Format remaining seconds and update text element0x42 if present. */
void port_TCDeckEditSubBase_SetTimeLimitText(CPUState* ctx){
    u32 editor=ctx->gpr[3],frames=ctx->gpr[4];time_text19(ctx,editor,frames,DECKEDIT_TIMELIMIT_TEXT,INT_TO_DOUBLE_BIAS_DECKEDIT);
    /* push the text into layout element 0x42 when the layout exists */
    u32 layout=g_u32(ctx,editor+DECKEDIT_LAYOUT);if(layout)guest_call(ctx,PSO3_LayoutElem_SetTextBoxed_80224D64,layout+LAYOUT_ELEMENTS,TIMELIMIT_ELEMENT_ID,editor+DECKEDIT_TIMELIMIT_TEXT_B);
}

/** 802A7A40 PSO3_TCCAdBattleResult_Person_SetTimeLimitText (40 instructions).
 * r3=personal result screen,r4=frames. Format remaining seconds into its text buffer. */
void port_TCCAdBattleResult_Person_SetTimeLimitText(CPUState* ctx){
    time_text19(ctx,ctx->gpr[3],ctx->gpr[4],RESULT_TIMELIMIT_TEXT,INT_TO_DOUBLE_BIAS_RESULT);
}

/** 802A8D10 PSO3_TCCAdBattleResult_Person_UpdateStates (41 instructions).
 * r3=personal result screen. Force fade-out when either dependency is absent,
 * otherwise run intro, browsing, fade-out or close according to its state. */
void port_TCCAdBattleResult_Person_UpdateStates(CPUState* ctx){
    u32 screen=ctx->gpr[3];if(!g_u32(ctx,screen+MENUSEQ_DEP_A)||!g_u32(ctx,screen+MENUSEQ_DEP_B))guest_call(ctx,PSO3_TCCMenuSeqBase_SetState,screen,2);
    static const u32 states[]={PSO3_TCCAdBattleResult_Person_StateIntro,PSO3_TCCAdBattleResult_Person_StateBrowse,PSO3_TCCAdBattleResult_Person_StateFadeOut,PSO3_TCCMenuSeqBase_RequestClose};
    u32 state=g_u32(ctx,screen+MENUSEQ_STATE);if(state<4)guest_call(ctx,states[state],screen);
}
