/* Battle batch3a: portable battle/item records, targeting, equipment and field objects.
 * PAL guest-memory code shared by all source regions. Calls retain original order.
 * Host effects include object destruction, equipment updates and random draws.
 */
#include "port.h"
#include "leafops.h"
#define SD3A(x) (0x80581F20u+(u32)(s32)(x))

/* Object / record field offsets used below (offset from the object or record pointer). */
enum {
    OBJ_VTABLE = 0x18,           /* object: vtable pointer */
    OBJ_ID = 0x1C,               /* field object: u16 object id; TEffect: link word cleared on init */
    EFFECT_SCALE_BEGIN = 0x20,   /* TEffect: first of the f32 transform words (scale, 1.0 each) */
    EFFECT_SCALE_END = 0x38,
    EFFECT_ROT_BEGIN = 0x3C,     /* f32 words set to 0.0 */
    EFFECT_ROT_END = 0x44,
    EFFECT_POS_BEGIN = 0x48,     /* f32 words set to 1.0 */
    EFFECT_POS_END = 0x50,
    EFFECT_WORD_54 = 0x54,
    EFFECT_WORD_58 = 0x58,
    EFFECT_WORD_5C = 0x5C,
    EFFECT_F32_60 = 0x60,
    EFFECT_F32_64 = 0x64,
    EFFECT_WORD_68 = 0x68,
    EFFECT_WORD_6C = 0x6C,
    FADE_OPACITY = 0x1C,         /* TFadeEffect: f32 opacity */
    FADE_ACTIVE = 0x24,          /* TFadeEffect: word cleared when the fade completes */
    FADE_CALLBACK = 0x28,        /* TFadeEffect: optional completion callback (guest function) */
    ITEM_KIND = 0,               /* item record: u8 category (0 weapon, 1 armor/shield, 2 mag ...) */
    ITEM_SUB = 1,                /* item record: u8 sub-kind */
    ITEM_SUB2 = 2,               /* item record: u8 second sub-kind */
    ITEM_OWNER = 0xF0,           /* TItemEquipBase: owner player object */
    ITEM_EFFECT_ID = 0x17A,      /* TItemEquipBase: u16 cached effect id */
    ITEM_PHOTON_RES = 0x17C,     /* TItemEffectWeapon owner: photon effect resource */
    ITEM_EFFECT_CHILDREN = 0x194,/* TItemEquipBase: word[4] photon effect child objects */
    ITEM_EFFECT_ATTACH = 0x1A4,  /* TItemEquipBase: s8[4] attachment point ids (-1 = unused) */
    OWNER_FLAGS20_BLOCK = 0x7CC, /* player object: block the Flag20 set/clear helpers act on */
    RANGE_MULTI_TARGET = 0x10,   /* PMT weapon range record: s32 target count */
    ITEM_VF_BC = 0xBC,           /* TItemEquipBase vtable: virtual method run when the first effect flag is removed */
    ITEM_EFFECT_WEAPON_SIZE = 0x2C, /* TItemEffectWeapon object size */
    GCREC_BLOCK_4 = 4,           /* guild card record: first pair block (105 word pairs) */
    GCREC_PAIRS_34C = 0x34C,     /* guild card record: 4 word pairs */
    GCREC_WORD_36C = 0x36C,      /* guild card record: single word */
    GCREC_PAIRS_370 = 0x370,     /* guild card record: 10 word pairs */
    GCREC_NESTED_3C0 = 0x3C0,    /* guild card record: nested block copied by Record_CopyTwoBlocks */
    GCREC_PAIRS_408 = 0x408,     /* guild card record: 2 word pairs */
    GCREC_WORD_418 = 0x418,      /* guild card record: last word (record size 0x41C) */
    STK_LOCAL = 8,               /* stack: first local word / scratch record */
    STK_REC_WORD4 = 0x14         /* stack: fifth word of the copied record (scene id) */
};
/* Constant-pool floats (value verified with tools/port_peek.py). */
#define POOL_F32_0_0 (GUEST_R2-0x7B50)         /* f32 0.0 */
#define POOL_F32_1_0 (GUEST_R2-0x7B4C)         /* f32 1.0 */
#define POOL_FADE_STEP (GUEST_R2-0x7678)       /* f32 8.0: opacity removed per step */
#define POOL_FADE_MIN (GUEST_R2-0x7690)        /* f32 0.0: opacity floor */
#define POOL_F32_2POW32 (GUEST_R2-0x7460)      /* f32 4294967296.0: range divisor for the RNG scale */
#define POOL_MULT_1_0 (GUEST_R2-0x73C8)        /* f32 1.0: default multiplier */
#define POOL_MULT_1_5 (GUEST_R2-0x73C0)        /* f32 1.5: mag + matching weapon multiplier */
#define POOL_MULT_2_0 (GUEST_R2-0x73C4)        /* f32 2.0: kind 0x1A weapon multiplier */
#define POOL_F32_255 (GUEST_R2-0x72A8)         /* f32 255.0: colour channel scale */
#define VTABLE_TARGET_TRACKER G_VTABLE_TARGET_TRACKER       /* vtable of TTargetTracker */
#define VTABLE_TARGET_TRACKER_PLAYER G_VTABLE_TARGET_TRACKER_PLAYER /* vtable of TTargetTrackerFromPlayer */
#define ITEM_READER_TABLE G_ITEM_READER_TABLE          /* u32[5]: per-category record readers */
#define RANGE_U32_BIAS_DOUBLE G_RANGE_U32_BIAS_DOUBLE      /* f64 2^52 (0x4330000000000000): u32->f64 conversion bias */
#define ATTACK_ANIM_TABLE G_ATTACK_ANIM_TABLE          /* u32[19]: attack animation ids by kind */
#define FIELD_REGISTRY G_FIELD_REGISTRY             /* u32[]: sorted array of field object pointers */
#define EXP_HI_WORD 0x43300000                 /* high word of a double 2^52 + n (u32->f64 conversion trick) */
static void set_fpr_single(CPUState* ctx,unsigned r,f64 v) { ctx->fpr[r]=(f64)(f32)v;ctx->ps1[r]=ctx->fpr[r]; }
static f64 read_f64(CPUState* ctx,u32 a) { return lf_f64(((u64)g_u32(ctx,a)<<32)|g_u32(ctx,a+4)); }
static void float3a(CPUState* ctx,u32 a,f64 v) { g_w32(ctx,a,lf_f32bits((f32)v)); }

/** 8001ABB4 PSO3_BattleParam_SwapMovement (31): swap six shorts and five words in a movement record. r3=record. */
/* 8001ABB4 PSO3_BattleParam_SwapMovement: 31 original instructions. */
void port_BattleParam_SwapMovement(CPUState* ctx) {
    u32 rec=ctx->gpr[3];
    for(u32 off=0;off<12;off+=2) guest_call(ctx,PSO3_ByteSwap16InPlace,rec+off);
    for(u32 off=12;off<32;off+=4) guest_call(ctx,PSO3_ByteSwap32InPlace,rec+off);
}
/** 8001AC30 PSO3_BattleParam_SwapResist (41): swap resistance record fields in their wire order. r3=record. */
/* 8001AC30 PSO3_BattleParam_SwapResist: 41 original instructions. */
void port_BattleParam_SwapResist(CPUState* ctx) {
    u32 rec=ctx->gpr[3];
    for(u32 off=0;off<8;off+=2) guest_call(ctx,PSO3_ByteSwap16InPlace,rec+off);
    for(u32 off=8;off<20;off+=4) guest_call(ctx,PSO3_ByteSwap32InPlace,rec+off);
    for(u32 off=20;off<28;off+=2) guest_call(ctx,PSO3_ByteSwap16InPlace,rec+off);
    for(u32 off=28;off<48;off+=4) guest_call(ctx,PSO3_ByteSwap32InPlace,rec+off);
}
/** 8001ACD4 PSO3_BattleParam_SwapAttack (35): swap eight attack shorts and five words. r3=record. */
/* 8001ACD4 PSO3_BattleParam_SwapAttack: 35 original instructions. */
void port_BattleParam_SwapAttack(CPUState* ctx) {
    u32 rec=ctx->gpr[3];
    for(u32 off=0;off<16;off+=2) guest_call(ctx,PSO3_ByteSwap16InPlace,rec+off);
    for(u32 off=16;off<36;off+=4) guest_call(ctx,PSO3_ByteSwap32InPlace,rec+off);
}
/** 80022308 PSO3_TTargetTracker_Dtor (24): release tracking and optional allocation. r3=object,r4=delete flag; returns object. */
/* 80022308 PSO3_TTargetTracker_Dtor: 24 original instructions. */
void port_TTargetTracker_Dtor(CPUState* ctx) {
    u32 obj=ctx->gpr[3],flags=ctx->gpr[4];
    if(obj) {
        g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TARGET_TRACKER);g_w32(ctx,SD3A(-0x5D88),0);
        guest_call(ctx,PSO3_TPositionHolder_Dtor,obj,0);
        if((s16)flags>0) guest_call(ctx,PSO3_Heap_Free,obj);
    }
    ctx->gpr[3]=obj;
}
/** 80023174 PSO3_TTargetTrackerFromPlayer_Dtor (22): destroy player's tracker, optionally free. r3=object,r4=delete flag. */
/* 80023174 PSO3_TTargetTrackerFromPlayer_Dtor: 22 original instructions. */
void port_TTargetTrackerFromPlayer_Dtor(CPUState* ctx) {
    u32 obj=ctx->gpr[3],flags=ctx->gpr[4];
    if(obj) {
        g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TARGET_TRACKER_PLAYER);guest_call(ctx,PSO3_TPositionHolder_Dtor,obj,0);
        if((s16)flags>0) guest_call(ctx,PSO3_Heap_Free,obj);
    }
    ctx->gpr[3]=obj;
}
/** 80030EC8 PSO3_TEffect_Dtor (24): clear effect links, run base destructor and optional free. r3=effect,r4=flag. */
/* 80030EC8 PSO3_TEffect_Dtor: 24 original instructions. */
void port_TEffect_Dtor(CPUState* ctx) {
    u32 obj=ctx->gpr[3],flags=ctx->gpr[4];
    if(obj) {
        g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TEffect);g_w32(ctx,obj+OBJ_ID,0);
        guest_call(ctx,PSO3_TObject_Dtor,obj,0);
        if((s16)flags>0) guest_call(ctx,PSO3_Heap_Free,obj);
    }
    ctx->gpr[3]=obj;
}
/** 80030F28 PSO3_TEffect_Ctor (42): initialize effect transforms and list ownership. r3=effect; returns effect. */
/* 80030F28 PSO3_TEffect_Ctor: 42 original instructions. */
void port_TEffect_Ctor(CPUState* ctx) {
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObject_Ctor_80134A60,obj,g_u32(ctx,SD3A(-0x5040)));
    g_w32(ctx,obj+OBJ_VTABLE,VTABLE_TEffect);
    /* f1 = 0.0, f0 = 1.0 (as loaded by the original) */
    set_fpr_single(ctx,1,g_f32(ctx,POOL_F32_0_0));set_fpr_single(ctx,0,g_f32(ctx,POOL_F32_1_0));
    g_w32(ctx,obj,g_u32(ctx,SD3A(-0x7F68)));
    for(u32 off=EFFECT_SCALE_BEGIN;off<=EFFECT_SCALE_END;off+=4) float3a(ctx,obj+off,ctx->fpr[1]);
    for(u32 off=EFFECT_ROT_BEGIN;off<=EFFECT_ROT_END;off+=4) float3a(ctx,obj+off,ctx->fpr[0]);
    for(u32 off=EFFECT_POS_BEGIN;off<=EFFECT_POS_END;off+=4) float3a(ctx,obj+off,ctx->fpr[1]);
    g_w32(ctx,obj+EFFECT_WORD_54,0);g_w32(ctx,obj+EFFECT_WORD_58,0);g_w32(ctx,obj+EFFECT_WORD_5C,0);
    float3a(ctx,obj+EFFECT_F32_60,ctx->fpr[1]);float3a(ctx,obj+EFFECT_F32_64,ctx->fpr[1]);
    g_w32(ctx,obj+EFFECT_WORD_68,0);g_w32(ctx,obj+EFFECT_WORD_6C,0);g_w32(ctx,obj+OBJ_ID,0);ctx->gpr[3]=obj;
}
/** 8004B4F8 PSO3_TFadeEffect_StepFadeOutB (27): reduce opacity, then notify completion. r3=fade; optional callback at+28. */
/* 8004B4F8 PSO3_TFadeEffect_StepFadeOutB: 27 original instructions. */
void port_TFadeEffect_StepFadeOutB(CPUState* ctx) {
    u32 obj=ctx->gpr[3];/* f1 = step (8.0), f0 = floor (0.0), f2 = current opacity */
    set_fpr_single(ctx,1,g_f32(ctx,POOL_FADE_STEP));
    set_fpr_single(ctx,0,g_f32(ctx,POOL_FADE_MIN));set_fpr_single(ctx,2,g_f32(ctx,obj+FADE_OPACITY));
    set_fpr_single(ctx,1,ctx->fpr[2]-ctx->fpr[1]);float3a(ctx,obj+FADE_OPACITY,ctx->fpr[1]);
    set_fpr_single(ctx,1,g_f32(ctx,obj+FADE_OPACITY));
    if(ctx->fpr[1]<=ctx->fpr[0]) {
        float3a(ctx,obj+FADE_OPACITY,ctx->fpr[0]);u32 cb=g_u32(ctx,obj+FADE_CALLBACK);
        if(cb) guest_call(ctx,cb,obj);
        g_w32(ctx,obj+FADE_ACTIVE,0);
    }
}
/** 8005E7D8 PSO3_ItemRec_GetValidOrSceneSub_Thunk (8): forward record classification. r3=record. */
/* 8005E7D8 PSO3_ItemRec_GetValidOrSceneSub_Thunk: 8 original instructions. */
void port_ItemRec_GetValidOrSceneSub_Thunk(CPUState* ctx) { guest_call(ctx,PSO3_ItemRec_GetValidOrSceneSub,ctx->gpr[3]); }
/** 8005F98C PSO3_ItemPMT_GetAttackAnim_Thunk2 (12): null-safe attack-animation lookup. r3=item record. */
/* 8005F98C PSO3_ItemPMT_GetAttackAnim_Thunk2: 12 original instructions. */
void port_ItemPMT_GetAttackAnim_Thunk2(CPUState* ctx) {
    if(ctx->gpr[3]) guest_call(ctx,PSO3_ItemPMT_GetAttackAnim_Thunk,ctx->gpr[3]);else ctx->gpr[3]=0;
}
/** 800609E0 PSO3_ItemRec_GetValidOrSceneSub (45): copy/validate a record and dispatch its category reader. r3=record. */
/* 800609E0 PSO3_ItemRec_GetValidOrSceneSub: 45 original instructions. */
void port_ItemRec_GetValidOrSceneSub(CPUState* ctx) {
    u32 rec=ctx->gpr[3],sp=port_frame_enter(ctx,0x30),result=0;
    if(rec) {
        for(u32 off=0;off<20;off+=4) g_w32(ctx,sp+STK_LOCAL+off,g_u32(ctx,rec+off));
        guest_call(ctx,PSO3_Stub_Nop_EY,sp+STK_LOCAL);
        if(guest_call(ctx,PSO3_ItemRec_IsValid,sp+STK_LOCAL)) {
            u32 kind=g_u8(ctx,rec);   /* category index into the reader table */
            if(kind<5) {
                u32 reader=g_u32(ctx,ITEM_READER_TABLE+kind*4);
                if(reader) {
                    guest_call(ctx,PSO3_Scene_GetCurrentSub_Thunk8,g_u32(ctx,sp+STK_REC_WORD4));
                    result=guest_call(ctx,reader,sp+STK_LOCAL);
                }
            }
        }
    }
    ctx->gpr[3]=result;port_frame_leave(ctx,0x30);
}
/** 80061AD8 PSO3_ItemDrop_RandScaled (26): advance V2 RNG and scale to an unsigned range, preserving single rounding. r3=RNG,r4=range. */
/* 80061AD8 PSO3_ItemDrop_RandScaled: 26 original instructions. */
void port_ItemDrop_RandScaled(CPUState* ctx) {
    u32 rng=ctx->gpr[3],range=ctx->gpr[4],sp=port_frame_enter(ctx,0x20);
    u32 value=guest_call(ctx,PSO3_V2Crypt_Next_8002A73C,rng);
    g_w32(ctx,sp+0xC,value);g_w32(ctx,sp+8,EXP_HI_WORD);
    ctx->fpr[3]=read_f64(ctx,RANGE_U32_BIAS_DOUBLE);set_fpr_single(ctx,0,g_f32(ctx,POOL_F32_2POW32));
    ctx->fpr[1]=read_f64(ctx,sp+8);g_w32(ctx,sp+0x14,range);
    set_fpr_single(ctx,2,ctx->fpr[1]-ctx->fpr[3]);g_w32(ctx,sp+0x10,EXP_HI_WORD);
    ctx->fpr[1]=read_f64(ctx,sp+0x10);set_fpr_single(ctx,1,ctx->fpr[1]-ctx->fpr[3]);
    set_fpr_single(ctx,1,ctx->fpr[1]*ctx->fpr[2]);set_fpr_single(ctx,1,ctx->fpr[1]/ctx->fpr[0]);
    guest_call(ctx,SDK___cvt_fp2unsigned);port_frame_leave(ctx,0x20);
}

/** Apply paired pending equipment flags in their original dependency order. */
/* 80065DE0 PSO3_TItemEquipBase_ApplyPendingEffects: 98 original instructions. */
void port_TItemEquipBase_ApplyPendingEffects(CPUState* ctx) {
    u32 obj=ctx->gpr[3];
    for(unsigned i=0;i<9;i++) {
        u32 flag=2u<<(i*2);
        if(!guest_call(ctx,PSO3_TItemEquipBase_TryApplyEffect,obj,flag,flag*2))continue;
        if(i==2)guest_call(ctx,PSO3_TItemEquipBase_OwnerSetFlag20,g_u32(ctx,obj+ITEM_OWNER)+OWNER_FLAGS20_BLOCK);
        else {
            u32 owner=guest_call(ctx,PSO3_TItem_GetOwnerSlot,obj);
            if(i==0)guest_call(ctx,PSO3_Slot_AddRefGlobal,owner);
            else guest_call(ctx,PSO3_EquipSlots_CallB60,owner,i==1?0:i-2);
        }
    }
}
/** Remove applied equipment flags; the owner may be absent during teardown. */
/* 80065F90 PSO3_TItemEquipBase_RemovePendingEffects: 100 original instructions. */
void port_TItemEquipBase_RemovePendingEffects(CPUState* ctx) {
    u32 obj=ctx->gpr[3];
    if(guest_call(ctx,PSO3_TItemEquipBase_TryRemoveEffect,obj,1))
        guest_call(ctx,g_u32(ctx,g_u32(ctx,obj+OBJ_VTABLE)+ITEM_VF_BC),obj);
    for(unsigned i=0;i<9;i++) {
        if(!guest_call(ctx,PSO3_TItemEquipBase_TryRemoveEffect,obj,4u<<(i*2)))continue;
        if(i==2) {u32 owner=g_u32(ctx,obj+ITEM_OWNER);if(owner)guest_call(ctx,PSO3_TItemEquipBase_OwnerClearFlag20,owner+OWNER_FLAGS20_BLOCK);}
        else {
            u32 owner=guest_call(ctx,PSO3_TItem_GetOwnerSlot,obj);
            if(i==0)guest_call(ctx,PSO3_Slot_ReleaseGlobal,owner);
            else guest_call(ctx,PSO3_EquipSlots_CallAF4,owner,i==1?0:i-2);
        }
    }
}
/** Build the card-event key on the guest stack and cache its effect identifier. */
/* 80066AF0 PSO3_TItemEquipBase_LookupEffectId: 23 original instructions. */
void port_TItemEquipBase_LookupEffectId(CPUState* ctx) {
    u32 obj=ctx->gpr[3],sub=ctx->gpr[4],sp=port_frame_enter(ctx,0x30);
    guest_call(ctx,PSO3_ClearCardEventData,sp+8);
    g_w8(ctx,sp+8,guest_call(ctx,PSO3_TItem_GetKind,obj));g_w8(ctx,sp+9,sub);
    g_w8(ctx,sp+10,guest_call(ctx,PSO3_TItemEquipBase_GetByteEE,obj));
    g_w16(ctx,obj+ITEM_EFFECT_ID,guest_call(ctx,PSO3_ItemPMT_ReadEntryCopy,sp+8));
    port_frame_leave(ctx,0x30);
}
/** Resolve a weapon's animation through the original stack-local lookup table. */
/* 80067DF4 PSO3_ItemPMT_GetAttackAnim_Thunk: 35 original instructions. */
void port_ItemPMT_GetAttackAnim_Thunk(CPUState* ctx) {
    u32 item=ctx->gpr[3],sp=port_frame_enter(ctx,0x60),result=0;
    if(g_u8(ctx,item)==0) {
        for(unsigned off=0;off<76;off+=4)g_w32(ctx,sp+STK_LOCAL+off,g_u32(ctx,ATTACK_ANIM_TABLE+off));
        u32 kind=g_u8(ctx,item+1);
        if(kind<0xAA)kind=guest_call(ctx,PSO3_ItemPMT_GetAttackAnim,kind);
        if((kind&255)<19)result=g_u32(ctx,sp+STK_LOCAL+((kind<<2)&0x3FC));
    }
    ctx->gpr[3]=result;port_frame_leave(ctx,0x60);
}
static void restore3a(CPUState* ctx,unsigned r,f64 scalar,f64 paired) {
    union{f32 f;u32 u;}p={(f32)paired};
    if(!(p.u&0x7F800000)&&(p.u&0x7FFFFF))p.u=0;
    ctx->fpr[r]=scalar;ctx->ps1[r]=p.f;
}
/** Calculate the mag/weapon combination multiplier; preserve the caller's f31. */
/* 8006903C PSO3_Item_ReadMagFields: 116 original instructions. */
void port_Item_ReadMagFields(CPUState* ctx) {
    u32 item=ctx->gpr[3],player=ctx->gpr[4],kind=g_u8(ctx,item+ITEM_SUB);
    f64 saved=ctx->fpr[31],paired=ctx->ps1[31];
    /* default multiplier 1.0 */
    set_fpr_single(ctx,31,g_f32(ctx,POOL_MULT_1_0));
    if(((kind==1||kind==2)&&g_u8(ctx,item+ITEM_SUB2)==5)||(kind==6&&g_u8(ctx,item+ITEM_SUB2)==6)) {
        u32 weapon=guest_call(ctx,PSO3_Item_GetSlotKind3,player),mag=guest_call(ctx,PSO3_TObjPlayer_GetMag,player);
        u32 expected=kind==1?0x26:kind==2?0x24:0x25;
        if(weapon&&mag&&(guest_call(ctx,PSO3_TItemEquipBase_GetByteEE,weapon)&255)==expected&&
           (guest_call(ctx,PSO3_TItemEquipBase_GetByteEE,mag)&255)==expected+2)
            set_fpr_single(ctx,31,g_f32(ctx,POOL_MULT_1_5));
    } else if(kind==0x1A) {
        u32 weapon=guest_call(ctx,PSO3_Item_GetSlotKind3,player);
        if(weapon&&(guest_call(ctx,PSO3_TItemEquipBase_GetByteEE,weapon)&255)==0x1A)
            set_fpr_single(ctx,31,g_f32(ctx,POOL_MULT_2_0));
    }
    ctx->fpr[1]=ctx->fpr[31];restore3a(ctx,31,saved,paired);
}
/** Select the mag, shield or armor multiplier reader for an item record. */
/* 8006920C PSO3_Item_ReadMagAndEquipFields: 28 original instructions. */
void port_Item_ReadMagAndEquipFields(CPUState* ctx) {
    u32 item=ctx->gpr[3],kind=g_u8(ctx,item),target=0;
    if(kind==0)target=PSO3_Item_ReadMagFields;
    else if(kind==1) {
        u32 sub=g_u8(ctx,item+ITEM_SUB);
        if(sub==1)target=PSO3_ItemProShield_UpdatePartyEffects;else if(sub==2)target=PSO3_Item_ReadEquipFields;
    }
    if(target)guest_call(ctx,target);else set_fpr_single(ctx,1,g_f32(ctx,POOL_MULT_1_0));
}
/** Apply class-specific equipment, common boosts and nearby shield bonuses. */
/* 8006927C PSO3_Item_ApplyEquipEffectsByClass: 99 original instructions. */
void port_Item_ApplyEquipEffectsByClass(CPUState* ctx) {
    u32 item=ctx->gpr[3],player=ctx->gpr[4],a=ctx->gpr[5],b=ctx->gpr[6],c=ctx->gpr[7],d=ctx->gpr[8];
    if(!player) {player=guest_call(ctx,PSO3_TObjPlayer_GetBySlot_800D7910,g_u32(ctx,SD3A(-0x5BB8)));if(!player)return;}
    guest_call(ctx,PSO3_Item_ReadMagAndEquipFields,item,player);guest_call(ctx,PSO3_Clock_GetDayIndex_Thunk,item,player);
    u32 kind=g_u8(ctx,item),target=0;
    if(kind==0)target=PSO3_TItemEquipBase_ApplyStatBoostFromPMT;
    else if(kind==2)target=PSO3_ItemMag_GetStatLevels;
    else if(kind==1) {
        u32 sub=g_u8(ctx,item+ITEM_SUB);
        if(sub==1)target=PSO3_Item_ReadPMTFieldAlt;else if(sub==2)target=PSO3_Item_ReadPMTFieldAlt2;else if(sub==3)target=PSO3_Item_ReadPMTField;
    }
    if(target)guest_call(ctx,target,item,player,a,b,c,d);
    guest_call(ctx,PSO3_TItemEquipBase_ApplyStatBoost,item,player,a,b,c,d);guest_call(ctx,PSO3_TItemProShield_ApplyNearbyBonus,item,player,a,b,c,d);
}
/** Construct effect children for active photon attachment points. */
/* 800795A0 PSO3_TItemEffectWeapon_Create: 48 original instructions. */
void port_TItemEffectWeapon_Create(CPUState* ctx) {
    u32 obj=ctx->gpr[3],color=guest_call(ctx,PSO3_TItemEquip_GetPhotonColorAndScale,obj)&0x8FFFFFFF;
    if(!g_u32(ctx,obj+ITEM_PHOTON_RES))return;
    for(unsigned i=0;i<4;i++) {
        if((s8)g_u8(ctx,obj+ITEM_EFFECT_ATTACH+i)!=-1) {
            u32 child=guest_call(ctx,PSO3_Heap_AllocGame58B0,ITEM_EFFECT_WEAPON_SIZE);
            if(child)child=guest_call(ctx,PSO3_TItemEffectWeapon_Ctor,child,g_u32(ctx,obj+ITEM_PHOTON_RES),color);
            g_w32(ctx,obj+ITEM_EFFECT_CHILDREN+4*i,child);
        }
        if(g_u32(ctx,obj+ITEM_EFFECT_CHILDREN+4*i)&&guest_call(ctx,PSO3_TestFlagsAt30_8000EFEC,obj,0x2000))
            guest_call(ctx,PSO3_Object_Or28,g_u32(ctx,obj+ITEM_EFFECT_CHILDREN+4*i),1);
    }
}
/** Convert four float channels to the game's packed photon color. */
/* 80079670 PSO3_TItemEquip_GetPhotonColorAndScale: 42 original instructions. */
void port_TItemEquip_GetPhotonColorAndScale(CPUState* ctx) {
    u32 obj=ctx->gpr[3],sp=port_frame_enter(ctx,0x30),packed=0;
    guest_call(ctx,PSO3_TItemEquip_GetPhotonColor_8007B068,sp+8,obj);
    g_w32(ctx,sp+0x1C,g_u32(ctx,sp+0xC));g_w32(ctx,sp+0x18,g_u32(ctx,sp+8));
    g_w32(ctx,sp+0x20,g_u32(ctx,sp+0x10));g_w32(ctx,sp+0x24,g_u32(ctx,sp+0x14));
    const u32 offsets[]={0x1C,0x18,0x20,0x24},shifts[]={16,24,8,0};
    for(unsigned i=0;i<4;i++) {
        set_fpr_single(ctx,1,g_f32(ctx,POOL_F32_255)*g_f32(ctx,sp+offsets[i]));
        packed|=guest_call(ctx,SDK___cvt_fp2unsigned)<<shifts[i];
    }
    ctx->gpr[3]=packed;port_frame_leave(ctx,0x30);
}
/** Select a dual-trail attack mode and add the multi-target range flag. */
/* 8007A4C0 PSO3_TItemDualTrail_GetAttackTypeFlags: 27 original instructions. */
void port_TItemDualTrail_GetAttackTypeFlags(CPUState* ctx) {
    u32 obj=ctx->gpr[3],kind=guest_call(ctx,PSO3_TItem_Record_Call5f98c,obj),flags=kind==3?2:1;
    u32 range=guest_call(ctx,PSO3_ItemPMT_GetWeaponRange,obj,0);
    if(range&&(s32)g_u32(ctx,range+RANGE_MULTI_TARGET)>1)flags|=4;
    ctx->gpr[3]=flags;
}
static void copy_pairs3a(CPUState* ctx,u32 dst,u32 src,unsigned start,unsigned count) {
    for(unsigned i=0;i<count;i++) {
        u32 off=start+i*8,a=g_u32(ctx,src+off),b=g_u32(ctx,src+off+4);
        g_w32(ctx,dst+off,a);g_w32(ctx,dst+off+4,b);
    }
}
/** Copy a complete guild-card record, retaining the nested field-copy callbacks. */
/* 80093C94 PSO3_GuildCardRec_Copy: 62 original instructions. */
void port_GuildCardRec_Copy(CPUState* ctx) {
    u32 dst=ctx->gpr[3],src=ctx->gpr[4];
    for(unsigned i=0;i<4;i++)g_w8(ctx,dst+i,g_u8(ctx,src+i));
    copy_pairs3a(ctx,dst,src,GCREC_BLOCK_4,105);copy_pairs3a(ctx,dst,src,GCREC_PAIRS_34C,4);
    g_w32(ctx,dst+GCREC_WORD_36C,g_u32(ctx,src+GCREC_WORD_36C));copy_pairs3a(ctx,dst,src,GCREC_PAIRS_370,10);
    guest_call(ctx,PSO3_Record_CopyTwoBlocks,dst+GCREC_NESTED_3C0,src+GCREC_NESTED_3C0);
    copy_pairs3a(ctx,dst,src,GCREC_PAIRS_408,2);g_w32(ctx,dst+GCREC_WORD_418,g_u32(ctx,src+GCREC_WORD_418));
    ctx->gpr[3]=dst;
}
/** Copy the leading word and eight nested record fields. */
/* 80093DCC PSO3_Record_CopyNineFields: 38 original instructions. */
void port_Record_CopyNineFields(CPUState* ctx) {
    u32 dst=ctx->gpr[3],src=ctx->gpr[4];g_w32(ctx,dst,g_u32(ctx,src));
    for(unsigned off=4;off<0x24;off+=4)guest_call(ctx,PSO3_Struct_Copy4,dst+off,src+off);
    ctx->gpr[3]=dst;
}
/** Initialize lock-on selection to no card and action zero. */
/* 8009AF50 PSO3_TLOC_Start_SetCardId_Thunk: 18 original instructions. */
void port_TLOC_Start_SetCardId_Thunk(CPUState* ctx) {
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_Struct_Clear4Bytes,obj);
    guest_call(ctx,PSO3_TLOC_Start_SetCardId,obj,0xFFFF);guest_call(ctx,PSO3_Object_SetHalf6,obj,0);
}
/* 8009BC14 PSO3_TLockOnCursor_Action_GetId: 8 original instructions. */
void port_TLockOnCursor_Action_GetId(CPUState* ctx) {guest_call(ctx,PSO3_Object_GetByte1D);}
/* 8009BC34 PSO3_TLockOnCursor_Action_GetKind: 8 original instructions. */
void port_TLockOnCursor_Action_GetKind(CPUState* ctx) {guest_call(ctx,PSO3_GetByte0_8009a5cc);}
/** Initialize an empty NPC target pair and return its storage. */
/* 800ACEE4 PSO3_TNpcPlayer_TargetPair_CtorRet: 12 original instructions. */
void port_TNpcPlayer_TargetPair_CtorRet(CPUState* ctx) {
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TNpcPlayer_TargetPair_Init,obj);ctx->gpr[3]=obj;
}
/** Remove an object from the sorted field registry and its ID-family counter. */
/* 800B0A7C PSO3_TObjFieldBase_Unregister: 74 original instructions. */
void port_TObjFieldBase_Unregister(CPUState* ctx) {
    u32 obj=ctx->gpr[3],id=g_u16(ctx,obj+OBJ_ID),count=g_u32(ctx,SD3A(-0x56E0)),list=FIELD_REGISTRY;
    s32 lo=0,hi=(s32)count-1;
    while(lo<hi) {
        s32 mid=(s32)((u32)lo+(u32)hi)/2;
        if(g_u16(ctx,g_u32(ctx,list+4*(u32)mid)+OBJ_ID)<id)lo=mid+1;else hi=mid;
    }
    if(g_u32(ctx,list+4*(u32)lo)!=obj) {ctx->gpr[3]=0xFFFF;return;}
    guest_call(ctx,SDK_memmove,list+4*(u32)lo,list+4*((u32)lo+1),(count-(u32)lo-1)*4);
    u32 left=g_u32(ctx,SD3A(-0x56E0))-1;g_w32(ctx,SD3A(-0x56E0),left);
    u32 family=guest_call(ctx,PSO3_TObjFieldBase_GetU16_1C_8000F0E0,obj)&0xFFFF;
    u32 counter=SD3A(family<0x1000?-0x56DC:family<0x4000?-0x56D8:-0x56D4);
    g_w32(ctx,counter,g_u32(ctx,counter)-1);g_w32(ctx,list+left*4,0);ctx->gpr[3]=id;
}
/** Allocate the field ID then insert the object into the sorted registry. */
/* 800B0BA4 PSO3_TObjFieldBase_AssignIdAndRegister: 14 original instructions. */
void port_TObjFieldBase_AssignIdAndRegister(CPUState* ctx) {
    u32 obj=ctx->gpr[3];guest_call(ctx,PSO3_TObjFieldBase_AssignObjectId,obj,0);guest_call(ctx,PSO3_TObjFieldBase_Register,obj);
}
