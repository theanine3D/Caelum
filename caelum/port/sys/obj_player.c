/* Batch57: items (load/list/mag/armor/drop info/PMT), enemies, key cards, card objects and the last quest set-data reset - reached in online_warps_teleporters / language_switching / character_Creation (pso_ep3_ports_batch57.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* TObject fields shared by every game object below */
enum {
    OBJ_VTABLE = 0x18,   /* vtable pointer */
    OBJ_POS = 0x38,      /* vec3 world position */
    OBJ_VT_SLOT_A8 = 0xA8,   /* vtable byte offset of the virtual called on the held item */
};

/* helper from draft 1 */
static void ci57_g1_fma(CPUState* c, unsigned dest, unsigned a, unsigned b, unsigned add, bool sub, bool neg) {
    double value;
    if (ppc_fma(c, c->fpr[a], c->fpr[b], c->fpr[add], true, sub, neg, &value)) set_fpr(c, dest, value);
}

/* PSO3_Nj_Vec3_Add(buf, self + OBJ_POS), then the particle (arg at small-data offset) unless the global bit-test result is nonzero */
static void ci57_g1_burst(CPUState* c, u32 self, u32 buf, u32 bits, int sd_off) {
    guest_call(c, PSO3_Nj_Vec3_Add_80386F6C, buf, self + OBJ_POS);
    if (bits == 0) guest_call(c, PSO3_Particle_CreateWithArg, buf, g_u32(c, SMALL_DATA(sd_off)), 0x40);
}

/* helper from draft 2 */
/* slw: shift left word, shift amount is the low 6 bits, 32..63 gives 0 */
static u32 ci57_g2_slw(u32 value, u32 count) { count &= 0x3F; return (count & 0x20) ? 0u : value << count; }

/** 8004AC1C PSO3_SysInit_Enemy_Init (12 instructions). Clears the small-data word at -0x5C38(r13) when the current scene is 0x0E. */
void port_SysInit_Enemy_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0x0E) g_w32(ctx, G_GAME_SESSION_SEED, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8004ACE0 PSO3_TObjEnemy_UnregisterSelf (8 instructions). Tail forward to PSO3_TObjFieldBase_Unregister with the same object. */
void port_TObjEnemy_UnregisterSelf(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjFieldBase_Unregister, self);
    port_frame_leave(ctx, 0x10);
}

/** 8005C57C PSO3_TItem_Record_Call5f98c (11 instructions). Builds the item record into a stack buffer, then calls 8005F98C on it. */
void port_TItem_Record_Call5f98c(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_TItem_BuildItemRecord, self, sp + 8);
    guest_call(ctx, PSO3_ItemPMT_GetAttackAnim_Thunk2, sp + 8);
    port_frame_leave(ctx, 0x20);
}

/* TItem drop-info record fields */
enum {
    DROPINFO_KIND       = 0x00,   /* u8 kind, 0xFF = none */
    DROPINFO_FLAGS      = 0x01,   /* u8 flags */
    DROPINFO_ID         = 0x02,   /* u16 id, 0xFFFF = none */
    DROPINFO_FLOAT_A    = 0x04,   /* f32 (pool value 0.0) */
    DROPINFO_FLOAT_B    = 0x08,   /* f32 (pool value 0.0) */
    DROPINFO_PARAM      = 0x0C,   /* u16, 0xFFFF = none */
    DROPINFO_PARAM2     = 0x0E,   /* u16 */
    DROPINFO_EVENT_DATA = 0x10,   /* embedded card event data, cleared by ClearCardEventData */
};
#define DROPINFO_F32_0_0 (GUEST_R2 - 0x74B0)   /* f32 0.0 */

/** 8005D9FC PSO3_TItem_DropInfo_Init (20 instructions). Resets a drop-info record (kind -1, floats from the pool) and clears its event data. */
void port_TItem_DropInfo_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* f0 = 0.0, used for both floats */
    const double f0 = g_f32(ctx, DROPINFO_F32_0_0);
    set_fpr(ctx, 0, f0);
    /* kind = none, id = none, floats = 0.0, params reset */
    g_w8(ctx, self + DROPINFO_FLAGS, 0);
    g_w8(ctx, self + DROPINFO_KIND, 0xFF);
    g_w16(ctx, self + DROPINFO_ID, 0xFFFF);
    write_f32(ctx, self + DROPINFO_FLOAT_A, f0);
    write_f32(ctx, self + DROPINFO_FLOAT_B, f0);
    g_w16(ctx, self + DROPINFO_PARAM, 0xFFFF);
    g_w16(ctx, self + DROPINFO_PARAM2, 0);
    /* clear the embedded event data */
    guest_call(ctx, PSO3_ClearCardEventData, self + DROPINFO_EVENT_DATA, 0, self);
    port_frame_leave(ctx, 0x10);
}

/** 800610D4 PSO3_TItemDisconnectCtrl_Dtor (22 instructions). Set the vtable word (+0x18), run the TObject destructor, free the block if the delete flag is positive; returns self. */
void port_TItemDisconnectCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemDisconnectCtrl);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006112C PSO3_TItemDisconnectCtrl_Ctor (20 instructions). Runs the TObject constructor, installs the vtable at +0x18 and the type word at +0, sets flag 0x10; returns this. */
void port_TItemDisconnectCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_WEIGHT_OWNER_PTR));
    ctx->gpr[4] = 0x80440000u;                                              /* lis r4,-0x7fbc */
    ctx->gpr[0] = VTABLE_TItemDisconnectCtrl;                                              /* addi r0,r4,-0x1958 */
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemDisconnectCtrl);
    ctx->gpr[0] = g_u32(ctx, G_VTBL_PTR_TITEMDISCONNECTCTRL);
    g_w32(ctx, self, ctx->gpr[0]);
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TItemEffArmor object fields (armor effect: a rising light flash) */
enum {
    ARMOREFF_OWNER_OBJ = 0x1C,   /* object that receives the effect position (SetPos70) */
    ARMOREFF_TIMER     = 0x24,   /* f32 timer, +1.0 per frame, object deleted when it equals 29.0 */
    ARMOREFF_POS       = 0x2C,   /* vec3 position, copied from the parent's +0x38 */
    ARMOREFF_POS_Y     = 0x30,   /* f32 Y of that position, scrolled by timer * speed / 29 */
    ARMOREFF_LIGHT_Y   = 0x38,   /* f32 1.0 - timer / 29 (light fade) */
    ARMOREFF_SPEED     = 0x58,   /* f32 scroll speed */
    ARMOREFF_LIGHT_VAL = 0x5C,   /* f32 light intensity passed to the flash */
    ARMOREFF_LIGHT_ARG = 0x60,   /* f32 second flash argument */
    ARMOREFF_LIGHT_VEL = 0x64,   /* f32 intensity velocity, multiplied by -1.0 once intensity >= 1.0 */
    ARMOREFF_COUNTER   = 0x68,   /* u32 running counter, += 0x139D per frame */
    ARMOREFF_PARENT    = 0x6C,   /* parent object (position source) */
    ARMOREFF_COUNTER_STEP = 0x139D,   /* added to the counter every frame */
};
#define ARMOREFF_F32_29_0   (GUEST_R2 - 0x7448)  /* f32 29.0: effect length in frames, also the divisor */
#define ARMOREFF_F32_1_0    (GUEST_R2 - 0x744C)  /* f32 1.0 */
#define ARMOREFF_F32_M1_0   (GUEST_R2 - 0x7444)  /* f32 -1.0 */

/** 80063320 PSO3_TItemEffArmor_Update (69 instructions). Per-frame update of the armor effect: advances the counter, follows the parent position, scrolls the Y position by the timer, updates the light flash and fades the light, deletes the object when the timer reaches the end value. */
void port_TItemEffArmor_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + ARMOREFF_COUNTER);
    ctx->gpr[0] = ctx->gpr[3] + ARMOREFF_COUNTER_STEP;
    g_w32(ctx, self + ARMOREFF_COUNTER, ctx->gpr[0]);
    ctx->gpr[4] = g_u32(ctx, self + ARMOREFF_PARENT);
    if (ctx->gpr[4] != 0) {
        ctx->gpr[3] = self + ARMOREFF_POS;
        ctx->gpr[4] += OBJ_POS;
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, ctx->gpr[3], ctx->gpr[4]);
    }
    double f2 = g_f32(ctx, self + ARMOREFF_TIMER);
    double f1 = g_f32(ctx, self + ARMOREFF_SPEED);
    double f0 = g_f32(ctx, ARMOREFF_F32_29_0);
    f1 = (float)(f2 * f1);
    f2 = g_f32(ctx, self + ARMOREFF_POS_Y);
    f0 = (float)(f1 / f0);
    f0 = (float)(f2 + f0);
    write_f32(ctx, self + ARMOREFF_POS_Y, f0);
    ctx->gpr[3] = g_u32(ctx, self + ARMOREFF_OWNER_OBJ);
    if (ctx->gpr[3] != 0) {
        ctx->gpr[4] = self + ARMOREFF_POS;
        guest_call(ctx, PSO3_TObj_SetPos70, ctx->gpr[3], ctx->gpr[4]);
    }
    f1 = g_f32(ctx, self + ARMOREFF_TIMER);
    f0 = g_f32(ctx, ARMOREFF_F32_29_0);
    f2 = g_f32(ctx, ARMOREFF_F32_1_0);
    f0 = (float)(f1 / f0);
    f0 = (float)(f2 - f0);
    write_f32(ctx, self + ARMOREFF_LIGHT_Y, f0);
    ctx->gpr[3] = g_u32(ctx, self + ARMOREFF_PARENT);
    if (ctx->gpr[3] != 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, ctx->gpr[3]);
        set_fpr(ctx, 1, g_f32(ctx, self + ARMOREFF_LIGHT_ARG));
        ctx->gpr[3] &= 0xFFFFu;
        set_fpr(ctx, 2, g_f32(ctx, self + ARMOREFF_LIGHT_VAL));
        ctx->gpr[3] = guest_call(ctx, PSO3_LightFlash_AddOrUpdate, ctx->gpr[3]);            /* PSO3_LightFlash_AddOrUpdate; f1,f2 set */
    }
    f1 = g_f32(ctx, self + ARMOREFF_LIGHT_VAL);
    f0 = g_f32(ctx, ARMOREFF_F32_1_0);
    if (f1 >= f0) {                                                          /* fcmpo; cror eq,gt,eq; bne */
        f1 = g_f32(ctx, ARMOREFF_F32_M1_0);
        f0 = g_f32(ctx, self + ARMOREFF_LIGHT_VEL);
        f0 = (float)(f1 * f0);
        write_f32(ctx, self + ARMOREFF_LIGHT_VEL, f0);
    }
    f2 = g_f32(ctx, self + ARMOREFF_LIGHT_VAL);
    f0 = g_f32(ctx, self + ARMOREFF_LIGHT_VEL);
    f1 = g_f32(ctx, ARMOREFF_F32_29_0);
    f0 = (float)(f2 + f0);
    write_f32(ctx, self + ARMOREFF_LIGHT_VAL, f0);
    f0 = g_f32(ctx, self + ARMOREFF_TIMER);
    if (f1 == f0) {                                                          /* fcmpu; bne */
        ctx->gpr[3] = self;
        ctx->gpr[3] = guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }
    f1 = g_f32(ctx, self + ARMOREFF_TIMER);
    f0 = g_f32(ctx, ARMOREFF_F32_1_0);
    f0 = (float)(f1 + f0);
    write_f32(ctx, self + ARMOREFF_TIMER, f0);
    set_fpr(ctx, 1, f1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Item record layout (the record built by TItem_BuildItemRecord) */
enum {
    ITEMREC_KIND         = 0x00,   /* u8 kind: 0 weapon, 1 armor/shield/unit, 2 mag, 3 tool */
    ITEMREC_SUBKIND      = 0x01,   /* u8 sub-kind within the kind */
    ITEMREC_VARIANT      = 0x02,   /* u8 variant / index within the sub-kind */
    ITEMREC_FLAGS_K3     = 0x03,   /* u8 flags for kind 3 (bit 0x40 = wrapped) */
    ITEMREC_FLAGS_K01    = 0x04,   /* u8 flags for kinds 0 and 1 (bit 0x40 = wrapped, 0x80 = has wrap flag) */
    ITEMREC_FLAGS_K2     = 0x12,   /* u8 flags for kind 2 (bit 0x40 = wrapped) */
};
#define ITEMREC_WRAPPED_BIT 0x40   /* "wrapped" flag bit */


/** 80067A6C PSO3_ItemRec_IsWrapped (44 instructions). Tests the "wrapped" bit (0x40) of the kind-dependent flag byte. */
void port_ItemRec_IsWrapped(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* pick the flag byte by item kind; kinds 4+ are never wrapped */
    const s32 kind = (s32)g_u8(ctx, self + ITEMREC_KIND);
    u32 result;
    if (kind == 2) {
        result = (g_u8(ctx, self + ITEMREC_FLAGS_K2) & ITEMREC_WRAPPED_BIT) == ITEMREC_WRAPPED_BIT;
    } else if (kind < 2) {
        result = (kind >= 0) ? ((g_u8(ctx, self + ITEMREC_FLAGS_K01) & ITEMREC_WRAPPED_BIT) == ITEMREC_WRAPPED_BIT) : 0;
    } else if (kind >= 4) {
        result = 0;
    } else {
        if (guest_call(ctx, PSO3_Record_IsValidKindPair, self) != 0) result = 0;
        else result = (g_u8(ctx, self + ITEMREC_FLAGS_K3) & ITEMREC_WRAPPED_BIT) == ITEMREC_WRAPPED_BIT;
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Mag stat unpack: destination mag record fields and the byte-swapped stack copy */
enum {
    MAGSTATS_BYTE13 = 0xD,   /* u8: level */
    MAGSTATS_FIELD0 = 0x0, MAGSTATS_FIELD2 = 0x2, MAGSTATS_BYTE12 = 0xC, MAGSTATS_BYTE14 = 0xE,   /* as named in ui/item.c */
    MAGDST_DEF     = 0x4,    /* u16, low bit and top bit masked off (0x7FFE) */
    MAGDST_POW     = 0x6,    /* u16, masked */
    MAGDST_DEX     = 0x8,    /* u16, masked */
    MAGDST_MIND    = 0xA,    /* u16, masked */
    MAGTMP_FIELD2 = 0x18, MAGTMP_FIELD0 = 0x19, MAGTMP_BYTE12 = 0x1A, MAGTMP_BYTE14 = 0x1B,   /* u8 copies of the stats fields */
    MAGSTK_COPY    = 0x08,   /* 20-byte copy of the source on the stack */
    MAGSTK_LEVEL   = 0x0B,   /* u8 */
    MAGSTK_DEF     = 0x0C,   /* u16 after the byte swap */
    MAGSTK_POW     = 0x0E,
    MAGSTK_DEX     = 0x10,
    MAGSTK_MIND    = 0x12,
};
#define MAG_STAT_MASK 0x7FFEu   /* keeps bits 1..14 of each stat halfword */


/** 80068AB4 PSO3_ItemMag_UnpackStats (46 instructions). Copy 20 bytes to the stack, byte-swap the halfwords, and unpack the stat fields into the destination record. */
void port_ItemMag_UnpackStats(CPUState* ctx) {
    const u32 src = ctx->gpr[3], dst = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = dst;
    if (dst != 0) {
        /* copy the 20 source bytes to the stack, then byte-swap the halfwords there */
        for (u32 i = 0; i < 5; i++) g_w32(ctx, sp + MAGSTK_COPY + i * 4, g_u32(ctx, src + i * 4));
        guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk21, sp + MAGSTK_COPY);
        /* unpack the level and the four masked stats */
        g_w8(ctx, dst + MAGSTATS_BYTE13, g_u8(ctx, sp + MAGSTK_LEVEL));
        g_w16(ctx, dst + MAGDST_DEF, g_u16(ctx, sp + MAGSTK_DEF) & MAG_STAT_MASK);
        g_w16(ctx, dst + MAGDST_POW, g_u16(ctx, sp + MAGSTK_POW) & MAG_STAT_MASK);
        g_w16(ctx, dst + MAGDST_DEX, g_u16(ctx, sp + MAGSTK_DEX) & MAG_STAT_MASK);
        g_w16(ctx, dst + MAGDST_MIND, g_u16(ctx, sp + MAGSTK_MIND) & MAG_STAT_MASK);
        g_w16(ctx, dst + MAGSTATS_FIELD2, g_u8(ctx, sp + MAGTMP_FIELD2));
        g_w16(ctx, dst + MAGSTATS_FIELD0, g_u8(ctx, sp + MAGTMP_FIELD0));
        g_w8(ctx, dst + MAGSTATS_BYTE12, g_u8(ctx, sp + MAGTMP_BYTE12));
        g_w8(ctx, dst + MAGSTATS_BYTE14, g_u8(ctx, sp + MAGTMP_BYTE14));
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80069408 PSO3_Item_IsKindAtLeast9 (13 instructions). Returns 1 when the star value from 0x80069EE4 (low byte) is at least 9. */
void port_Item_IsKindAtLeast9(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const u32 v = guest_call(ctx, PSO3_ItemPMT_GetStarValueIfValid, arg3) & 0xFFu;
    ctx->gpr[3] = v >= 9 ? 1 : 0;
    port_frame_leave(ctx, 0x10);
}

/** 80069D0C PSO3_ItemPMT_GetEntry (68 instructions). Looks up the PMT entry for an item record by its type byte (0 weapon, 1 armor/shield/unit, 2 mag, 3 tool); returns the entry pointer or 0. */
void port_ItemPMT_GetEntry(CPUState* ctx) {
    const u32 item_rec = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    u32 r4 = 0;
    /* dispatch on the item kind byte */
    const s32 type = g_u8(ctx, item_rec + ITEMREC_KIND);
    if (type == 2) {
        r4 = guest_call(ctx, PSO3_ItemPMT_GetMag, g_u8(ctx, item_rec + ITEMREC_SUBKIND));
    } else if (type < 2) {
        if (type == 0) {
            const u32 b1 = g_u8(ctx, item_rec + ITEMREC_SUBKIND);
            if (b1 == 0x6E) r4 = guest_call(ctx, PSO3_ItemPMT_GetWeapon, b1, 0);
            else r4 = guest_call(ctx, PSO3_ItemPMT_GetWeapon, b1, g_u8(ctx, item_rec + ITEMREC_VARIANT));
        } else if (type > 0) {
            const s32 b1 = g_u8(ctx, item_rec + ITEMREC_SUBKIND);
            if (b1 == 3) {
                r4 = guest_call(ctx, PSO3_ItemPMT_GetUnit, g_u8(ctx, item_rec + ITEMREC_VARIANT));
            } else if (b1 < 3 && b1 >= 1) {
                r4 = guest_call(ctx, PSO3_ItemPMT_GetArmorShield, (u32)b1, g_u8(ctx, item_rec + ITEMREC_VARIANT));
            }
        }
    } else if (type < 4) {
        const u32 b1 = g_u8(ctx, item_rec + ITEMREC_SUBKIND);
        if (b1 == 2) {
            if (g_u8(ctx, item_rec + ITEMREC_VARIANT) <= 0x1D)
                r4 = guest_call(ctx, PSO3_ItemPMT_GetTool, b1, g_u8(ctx, item_rec + 4));
        } else {
            r4 = guest_call(ctx, PSO3_ItemPMT_GetTool, b1, g_u8(ctx, item_rec + ITEMREC_VARIANT));
        }
    }
    ctx->gpr[4] = r4;
    ctx->gpr[3] = r4;
    port_frame_leave(ctx, 0x10);
}

/** 80069F78 PSO3_ItemRec_IsWrapped_Thunk (18 instructions). 1 unless the record is kind 0 with bit 0x80 set, then IsWrapped != 0. */
void port_ItemRec_IsWrapped_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (g_u8(ctx, self + ITEMREC_KIND) == 0 && (g_u8(ctx, self + ITEMREC_FLAGS_K01) & 0x80) != 0) {
        const u32 r = guest_call(ctx, PSO3_ItemRec_IsWrapped, self);
        ctx->gpr[3] = r != 0;
    } else {
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x10);
}

/** 8006B8B8 PSO3_TItemLoad_Ctor (19 instructions). Base TObject ctor, vtable at +0x18, word from r13-0x7DCC at +0, flag 0x10 set. */
void port_TItemLoad_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemLoad);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TITEMLOAD));
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006BA68 PSO3_TItemLoad_Create (13 instructions). Allocates 0x1C bytes and, if that succeeded, runs the TItemLoad constructor on them; returns the object (or 0). */
void port_TItemLoad_Create(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    u32 r3 = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    ctx->gpr[3] = r3;
    if (r3 != 0) {
        ctx->gpr[4] = g_u32(ctx, G_WEIGHT_OWNER_PTR);
        r3 = guest_call(ctx, PSO3_TItemLoad_Ctor, r3, ctx->gpr[4]);
        ctx->gpr[3] = r3;
    }
    port_frame_leave(ctx, 0x10);
}

/** 8006BA9C PSO3_TItemLoad_Dtor (22 instructions). Sets the vtable, runs PSO3_TObject_Dtor and frees the object when the delete flag is positive. */
void port_TItemLoad_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemLoad);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TItemMag object fields */
enum {
    MAG_PB_SLOTS_A     = 0xC,    /* u8 photon-blast presence bits (mask table at pool -0x7374) */
    MAG_PB_SLOTS_B     = 0xD,    /* u8 packed photon-blast indices (mask table at pool -0x7378) */
    MAG_OWNER          = 0xF0,   /* owning player object */
    MAG_SUBOBJECT_0    = 0x1B0,  /* two sub-objects, 4 bytes apart (+0x1B0 / +0x1B4) */
    MAG_TRIGGER_TABLE1 = 0x1C5,  /* 4-byte table */
    MAG_TRIGGER_TABLE2 = 0x1C9,  /* 4-byte table */
    MAG_PB_GAUGE_USED  = 0x1D4,  /* s32 gauge value already consumed */
    MAG_PB_GAUGE_FULL  = 0x1D8,  /* s32 gauge value at the latch */
    MAG_LATCH          = 0x1DC,  /* latch bit set (bit 0x100 = PB gauge latched) */
    MAG_OWNER_COUNTER  = 0x644,  /* offset of the counter inside the owner player */
};

/** 8006C4A4 PSO3_TItemMag_SetTriggerTables (18 instructions). Copies two 4-byte tables into the mag at +0x1C5 and +0x1C9. */
void port_TItemMag_SetTriggerTables(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src1 = ctx->gpr[4], src2 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = src2;
    guest_call(ctx, SDK_memmove, self + MAG_TRIGGER_TABLE1, src1, 4);
    guest_call(ctx, SDK_memmove, self + MAG_TRIGGER_TABLE2, src2, 4);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006CB9C PSO3_TItemMag_SetSubObjectsVisible (26 instructions). For the two sub-objects at +0x1B0/+0x1B4: clear bit 1 of the flags if visible is set, else set flag 4. */
void port_TItemMag_SetSubObjectsVisible(CPUState* ctx) {
    const u32 self = ctx->gpr[3], visible = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = visible;
    for (u32 i = 0; i < 2; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = i * 4;
        const u32 object = g_u32(ctx, self + MAG_SUBOBJECT_0 + i * 4);
        ctx->gpr[3] = object;
        if (object) {
            if ((s32)visible != 0) guest_call(ctx, PSO3_Flags4_ClearBit1, object);
            else guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4, object);
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8006E390 PSO3_TItemMag_PbGauge_ConsumeIfFull (28 instructions). When the owner exists and latch bit 0x100 is set, subtracts (+0x1D8 - +0x1D4) from the owner's counter at +0x644 if positive, then clears the latch. */
void port_TItemMag_PbGauge_ConsumeIfFull(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[0] = g_u32(ctx, self + MAG_OWNER);
    if (ctx->gpr[0] != 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TItemMag_Latch_Test, self + MAG_LATCH, 0x100);
        if (ctx->gpr[3] != 0) {
            ctx->gpr[3] = g_u32(ctx, self + MAG_PB_GAUGE_USED);
            ctx->gpr[0] = g_u32(ctx, self + MAG_PB_GAUGE_FULL);
            const s32 diff = (s32)(ctx->gpr[0] - ctx->gpr[3]);
            ctx->gpr[4] = (u32)diff;
            if (diff > 0) {
                ctx->gpr[3] = g_u32(ctx, self + MAG_OWNER) + MAG_OWNER_COUNTER;
                ctx->gpr[3] = guest_call(ctx, PSO3_Counter_SubClamp, ctx->gpr[3], (u32)diff);
            }
            ctx->gpr[3] = guest_call(ctx, PSO3_TItemMag_Latch_Clear, self + MAG_LATCH, 0x100);
        }
    } else {
        ctx->gpr[3] = self;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006F6AC PSO3_TItemMag_Stats_GetPhotonBlastInSlot (79 instructions). Returns the photon blast index stored in slot 0/1/2 of a mag (slot 2 is the first free index not already used, counted by the slot-2 field), or -1. */
void port_TItemMag_Stats_GetPhotonBlastInSlot(CPUState* ctx) {
    const u32 item = ctx->gpr[3];
    const s32 slot = (s32)ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 A = GUEST_R2 - 0x7374u, B = GUEST_R2 - 0x7378u;
    u32 result = 0xFFFFFFFFu;
    ctx->gpr[31] = item;
    if (slot == 0) {
        if ((g_u8(ctx, item + MAG_PB_SLOTS_A) & g_u8(ctx, A)) != 0)
            result = g_u8(ctx, item + MAG_PB_SLOTS_B) & g_u8(ctx, B);
    } else if (slot == 1) {
        if ((g_u8(ctx, item + MAG_PB_SLOTS_A) & g_u8(ctx, A + 1)) != 0)
            result = (u32)((s32)(g_u8(ctx, item + MAG_PB_SLOTS_B) & g_u8(ctx, B + 1)) >> 3);
    } else if (slot == 2) {
        if ((g_u8(ctx, item + MAG_PB_SLOTS_A) & g_u8(ctx, A + 2)) != 0) {
            guest_call(ctx, SDK_memset, sp + 8, 0, 6);
            const u32 r7 = g_u8(ctx, item + MAG_PB_SLOTS_B);
            const u32 idx0 = (r7 & g_u8(ctx, B)) & 0xFFu;
            const u32 idx1 = (u32)((s32)(r7 & g_u8(ctx, B + 1)) >> 3) & 0xFFu;
            u32 count = (u32)((s32)(r7 & g_u8(ctx, B + 2)) >> 6);
            g_w8(ctx, sp + 8 + idx0, 1);
            g_w8(ctx, sp + 8 + idx1, 1);
            for (u32 i = 0; i < 6; i++) {
                if (g_u8(ctx, sp + 8 + i) != 1) {
                    if ((count & 0xFFu) == 0) { result = i; break; }
                    count--;
                }
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800718A0 PSO3_TItemObject_CreateThunkA (15 instructions). Runs PSO3_TItemObject_Ctor, then installs the derived vtable. */
void port_TItemObject_CreateThunkA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItemObject_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TITEMHEALEFFECT /* lis -0x7fbc; addi -0x1160 */);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80072558 PSO3_TItemObject_CreateThunkJ (15 instructions). Runs the TItemObject ctor and overrides the vtable at +0x18. */
void port_TItemObject_CreateThunkJ(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItemObject_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TITEMADDTPEFFECT /* lis -0x7fbc; addi -0x0AD0 */);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TItemProArmor object fields */
enum {
    PROARMOR_BITSET        = 0x180,   /* u32 bitset (0x2 / 0x200 set by the equip byte) */
    PROARMOR_LINKED_RECORD = 0x194,   /* pointer to the linked item record */
    PROARMOR_FLAGS16       = 0x198,   /* u16 flags, bit 1 set from the linked record */
    PROARMOR_REC_FLAG      = 0x1A,    /* u8 in the linked record, 1 = set flag bit 1 */
};


/** 80072A0C PSO3_TItemProArmor_ApplyEquipFlags (35 instructions). Sets bits 0x2 / 0x200 in the +0x180 bitset by the equip byte (0x23 / 0x33), and bit 1 of the u16 at +0x198 when the linked record's byte +0x1A is 1. */
void port_TItemProArmor_ApplyEquipFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* equip byte 0x33 / 0x23 select which bit of the bitset is set */
    const u32 equip = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, self) & 0xFF;
    if (equip == 0x33) guest_call(ctx, PSO3_Bits32_Set, self + PROARMOR_BITSET, 0x200);
    else if (equip < 0x33 && equip == 0x23) guest_call(ctx, PSO3_Bits32_Set, self + PROARMOR_BITSET, 2);
    /* then copy the linked record's flag into bit 1 of the u16 flags */
    const u32 record = g_u32(ctx, self + PROARMOR_LINKED_RECORD);
    ctx->gpr[3] = record;
    if (g_u8(ctx, record + PROARMOR_REC_FLAG) == 1) g_w16(ctx, self + PROARMOR_FLAGS16, g_u16(ctx, self + PROARMOR_FLAGS16) | 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800756F0 PSO3_TItemReverseTechCtrl_Dtor (22 instructions). If this is non-null: set the vtable, run the TObject dtor and free when the delete flag (s16) is positive. Returns this. */
void port_TItemReverseTechCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemReverseTechCtrl);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0, 0x80440000u);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* PMT record fields used for the stat boost */
enum {
    PMTW_BOOST_INDEX = 0x1A,   /* u8 stat-boost index in a weapon PMT record */
    PMTA_BOOST_INDEX = 0x18,   /* u8 stat-boost index in an armor/shield PMT record */
    PMT_BOOST_TABLE  = 0x38,   /* pointer to the stat-boost table inside the item PMT */
};
#define PMT_BOOST_ENTRY_SIZE 6u   /* bytes per stat-boost entry */


/** 800775F4 PSO3_ItemPMT_GetStatBoost (44 instructions). Look up the PMT weapon (kind 0) or armor/shield (kind 1) record, take its stat-boost index, and return the pointer into the boost table (table[+0x38] + index*6; index 0 gives the table base). */
void port_ItemPMT_GetStatBoost(CPUState* ctx) {
    const u32 kind = ctx->gpr[3] & 0xFFu, a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    u32 boost = 0;
    ctx->gpr[31] = 0;
    /* weapons (kind 0) and armor/shields (kind 1) carry a boost index in their PMT record */
    if (kind == 0) {
        const u32 rec = guest_call(ctx, PSO3_ItemPMT_GetWeapon, a4 & 0xFFu, a5 & 0xFFu);
        if (rec != 0) boost = g_u8(ctx, rec + PMTW_BOOST_INDEX);
    } else if (kind == 1) {
        const u32 sub = a4 & 0xFFu;
        if (sub >= 1 && sub < 3) {
            const u32 rec = guest_call(ctx, PSO3_ItemPMT_GetArmorShield, sub, a5 & 0xFFu);
            if (rec != 0) boost = g_u8(ctx, rec + PMTA_BOOST_INDEX);
        }
    }
    /* boost pointer = table + index * entry size (index 0 gives the table base) */
    ctx->gpr[31] = boost;
    const u32 table = g_u32(ctx, g_u32(ctx, G_GAME_ITEM_PMT) + PMT_BOOST_TABLE);
    ctx->gpr[3] = (s32)boost > 0 ? table + boost * PMT_BOOST_ENTRY_SIZE : table;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TItemDualTrail object fields */
enum {
    DUALTRAIL_ARRAY       = 0x90,    /* pointer to a 16-word array cleared by ResetState */
    DUALTRAIL_PAIRS       = 0x1AC,   /* three byte pairs (id, value) */
    DUALTRAIL_STAT_BYTE   = 0x1D9,   /* u8 stat, cleared when above the definition's limit */
    DUALTRAIL_DEFINITION  = 0x1E4,   /* pointer to the item definition record */
    DUALDEF_STAT_LIMIT    = 0x16,    /* u8 limit for DUALTRAIL_STAT_BYTE */
    DUALDEF_FLAGS         = 0x27,    /* u8 flags, bit 0x08 = validate the byte pairs */
};


/** 80079420 PSO3_TItemDualTrail_SubmitItemRecord (17 instructions). Clear a stack record, fill it from the item, and return the wrapped-check of that record. */
void port_TItemDualTrail_SubmitItemRecord(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ClearCardEventData, sp + 8);
    guest_call(ctx, PSO3_TItem_BuildItemRecord, self, sp + 8);
    guest_call(ctx, PSO3_ItemRec_IsWrapped_Thunk, sp + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8007AE0C PSO3_TItemDualTrail_ValidateStats (27 instructions). Clamps byte +0x1D9 to the limit, clears invalid byte pairs at +0x1AC. */
void port_TItemDualTrail_ValidateStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    /* clear the stat byte when it exceeds the definition limit */
    u32 limit = g_u8(ctx, g_u32(ctx, self + DUALTRAIL_DEFINITION) + DUALDEF_STAT_LIMIT);
    u32 value = g_u8(ctx, self + DUALTRAIL_STAT_BYTE);
    if (limit < value) g_w8(ctx, self + DUALTRAIL_STAT_BYTE, 0);
    const u32 def = g_u32(ctx, self + DUALTRAIL_DEFINITION);
    if ((g_u8(ctx, def + DUALDEF_FLAGS) & 0x08) == 0) return;   /* r3 stays self */
    /* with flag 0x08 set, clear every pair whose id is valid but has a nonzero value */
    u32 p = self + DUALTRAIL_PAIRS;
    for (int i = 0; i < 3; i++) {
        const u32 a = g_u8(ctx, p);
        const s32 b = g_s8(ctx, p + 1);
        if (!(a > 5) && b != 0) {
            g_w8(ctx, p, 0);
            g_w8(ctx, p + 1, 0);
        }
        p += 2;
    }
    ctx->gpr[3] = 0;
}

/** 800A0A80 PSO3_TObjEnemyBase_SetMotionSet (19 instructions). Calls the motion setters _D8(self), _DC(self, arg5) and SetMotionImmediate(self, arg6). */
void port_TObjEnemyBase_SetMotionSet(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    guest_call(ctx, PSO3_TObjMotion_Set_D8, self, arg4, arg5, arg6);
    guest_call(ctx, PSO3_TObjMotion_Set_DC, self, arg5);
    guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, arg6);
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800B28DC PSO3_TItemDualTrail_ResetState (11 instructions). Clears the 16-word array at +0x90 when present. */
void port_TItemDualTrail_ResetState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 array = g_u32(ctx, self + DUALTRAIL_ARRAY);
    ctx->gpr[3] = array;
    if (array) guest_call(ctx, PSO3_Array_Clear16Words, array);
    port_frame_leave(ctx, 0x10);
}

/** 800CD010 PSO3_TObjPlayer_CallHeldItemVfA8 (14 instructions). Calls vtable slot 0xA8 of the held item (slot 1) when there is one. */
void port_TObjPlayer_CallHeldItemVfA8(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 item = guest_call(ctx, PSO3_TObjFieldBase_GetItemSlot1, ctx->gpr[3]);
    if (item) {
        const u32 vtable = g_u32(ctx, item + OBJ_VTABLE);
        const u32 method = g_u32(ctx, vtable + OBJ_VT_SLOT_A8);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, item);
    }
    port_frame_leave(ctx, 0x10);
}

/** 800D5644 PSO3_TObjPlayer_CopyItemEntry (22 instructions). Copies a 0x1C-byte item entry from r4 to r3: four bytes, then seven words. */
void port_TObjPlayer_CopyItemEntry(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    /* the four leading bytes */
    g_w8(ctx, dst + 0, g_u8(ctx, src + 0));
    g_w8(ctx, dst + 1, g_u8(ctx, src + 1));
    g_w8(ctx, dst + 2, g_u8(ctx, src + 2));
    g_w8(ctx, dst + 3, g_u8(ctx, src + 3));
    g_w32(ctx, dst + 4, g_u32(ctx, src + 4));
    /* then the remaining words, copied pairwise like the original (r4/r5/r6 are left as it leaves them) */
    u32 r5 = src + 4, r6 = dst + 4, r4 = 0;
    for (int i = 0; i < 2; i++) {
        r4 = g_u32(ctx, r5 + 4);
        r5 += 8;
        const u32 r0 = g_u32(ctx, r5);
        g_w32(ctx, r6 + 4, r4);
        r6 += 8;
        g_w32(ctx, r6, r0);
        ctx->gpr[0] = r0;
    }
    ctx->gpr[0] = g_u32(ctx, r5 + 4);
    g_w32(ctx, r6 + 4, ctx->gpr[0]);
    ctx->gpr[4] = r4;
    ctx->gpr[5] = r5;
    ctx->gpr[6] = r6;
}

/** 800D672C PSO3_TObjPlayer_GetItemStackLimit (17 instructions). Returns PSO3_Record_IsValidKind(item kind, object byte 0xED) as the result. */
void port_TObjPlayer_GetItemStackLimit(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 byte_ed = guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, self) & 0xFFu;
    ctx->gpr[31] = byte_ed;
    const u32 kind = guest_call(ctx, PSO3_TItem_GetKind, self) & 0xFFu;
    guest_call(ctx, PSO3_Record_IsValidKind, kind, byte_ed);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D6864 PSO3_TObjPlayer_CanPickUpItem (16 instructions). Builds an item record for the item and asks CanPickUpRecord. */
void port_TObjPlayer_CanPickUpItem(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItem_BuildItemRecord, item, sp + 8);
    guest_call(ctx, PSO3_TObjPlayer_CanPickUpRecord, self, sp + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TPlyItem object fields */
enum { TPLYITEM_VTABLE = 0x24 };   /* array vtable pointer (reset by the destructor) */

/** 800EB5B4 PSO3_TPlyItem_DtorBase (18 instructions). If this is non-null, resets its vtable at +0x24 to the base class and frees it when the delete flag (signed 16-bit, > 0) is set; returns this. */
void port_TPlyItem_DtorBase(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 flags = (s16)ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self != 0) {
        ctx->gpr[5] = 0x80450000u;                                           /* lis r5,-0x7fbb */
        ctx->gpr[0] = G_TOBJPLAYER_ARR_VTABLE;                                           /* addi r0,r5,0xfec */
        g_w32(ctx, self + TPLYITEM_VTABLE, G_TOBJPLAYER_ARR_VTABLE);
        if (flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TItemList object fields */
enum {
    ITEMLIST_VTABLE   = 0x18,   /* vtable pointer */
    ITEMLIST_FIELD_1C = 0x1C,   /* word cleared by the constructor */
};


/** 800EBE40 PSO3_TItemList_Ctor (21 instructions). Runs PSO3_TObject_Ctor, sets vtable, copies the small-data word -0x7A78(r13) to +0, clears +0x1C, then sets flag 0x10. */
void port_TItemList_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + ITEMLIST_VTABLE, VTABLE_TItemList);
    const u32 word = g_u32(ctx, G_SCENE_LAYER_ID);
    g_w32(ctx, self, word);
    g_w32(ctx, self + ITEMLIST_FIELD_1C, 0);
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self, word);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* fnmsubs/fmadds on the FPR file: dest = +-(a*b +- add), single precision */

/** 800EBE94 PSO3_TItemList_Dtor (22 instructions). If self is non-null: set vtable, run TObject dtor, free when the delete flag (s16 r4) is positive. */
void port_TItemList_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + ITEMLIST_VTABLE, VTABLE_TItemList);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Set-data tables (small-data pointers) and their element geometry */
#define SETDATA_TABLE_A G_SETDATA_TABLE_A   /* 0xBA0 entries of 0x44 bytes, u16 id at +0 reset to 0xFFFF */
#define SETDATA_TABLE_B G_SETDATA_TABLE_B   /* 0x5A8 entries of 0x48 bytes, u16 id at +0 reset to 0xFFFF */
#define SETDATA_TABLE_C G_SETDATA_TABLE_C   /* 0xBA0 entries of 4 bytes, u16 sequence id at +2 */
#define SETDATA_TABLE_D G_SETDATA_TABLE_D   /* 0xB50 entries of 0xC bytes, u16 sequence id at +4 */
#define SETDATA_TABLE_A_BYTES 0x31680u
#define SETDATA_TABLE_B_BYTES 0x19740u
#define SETDATA_TABLE_C_BYTES 0x2E80
#define SETDATA_TABLE_D_BYTES 0x87C0u
#define SETDATA_ID_BASE       0x100   /* sequence ids in tables C and D start here */
enum {   /* the data buffer at G_DATABUF_BASE (see sys/mem.c DATABUF_*) */
    DATABUF_PAIR_SECOND = 0x4,      /* second word of each 8-byte pair (18 pairs at the base) */
    DATABUF_ZERO_A = 0x240, DATABUF_ZERO_A_BYTES = 0x48,
    DATABUF_ZERO_B = 0x288, DATABUF_ZERO_B_BYTES = 0x48,
    DATABUF_ZERO_C = 0x2D0, DATABUF_ZERO_C_BYTES = 0x24,
    DATABUF_SLOTS = 0x90,           /* 18 slots of DATABUF_SLOT_STRIDE bytes */
    DATABUF_SLOTS_BYTES = 0x1B0,
    DATABUF_SLOT_ENTRY_A = 0x10, DATABUF_SLOT_ENTRY_B = 0x14,   /* heap entries released back to the heap */
    SETDATA_A_COUNT = 0xBA0, SETDATA_A_STRIDE = 0x44,
    SETDATA_B_COUNT = 0x5A8, SETDATA_B_STRIDE = 0x48,
    SETDATA_C_COUNT = 0xBA0, SETDATA_C_STRIDE = 4,
    SETDATA_D_COUNT = 0xB50, SETDATA_D_STRIDE = 0xC,
};


/** 80125BC0 PSO3_SetData_ResetAll (155 instructions). Clears the set-data tables, rebuilds their id fields, releases queued entries and zeroes the slot block. */
void port_SetData_ResetAll(CPUState* ctx) {
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 base = G_DATABUF_BASE;   /* lis -0x7fb6; addi 0x7E58 */
    ctx->gpr[31] = base;
    g_w16(ctx, G_LEVEL_LOAD_DONE_8057CCF4, 0);

    /* tables A and B: zero them, then mark every entry id as unused (0xFFFF) */
    u32 tbl = g_u32(ctx, SETDATA_TABLE_A);
    if (tbl != 0) {
        guest_call(ctx, SDK_memset, tbl, 0, SETDATA_TABLE_A_BYTES);   /* lis 3; addi 0x1680 */
        for (u32 i = 0, off = 0; i < SETDATA_A_COUNT; i++, off += SETDATA_A_STRIDE)
            g_w16(ctx, g_u32(ctx, SETDATA_TABLE_A) + off, 0xFFFF);
    }
    tbl = g_u32(ctx, SETDATA_TABLE_B);
    if (tbl != 0) {
        guest_call(ctx, SDK_memset, tbl, 0, SETDATA_TABLE_B_BYTES);   /* lis 2; addi -0x68C0 */
        for (u32 i = 0, off = 0; i < SETDATA_B_COUNT; i++, off += SETDATA_B_STRIDE)
            g_w16(ctx, g_u32(ctx, SETDATA_TABLE_B) + off, 0xFFFF);
    }
    /* small fixed blocks in the slot area */
    guest_call(ctx, SDK_memset, base + DATABUF_ZERO_A, 0, DATABUF_ZERO_A_BYTES);
    guest_call(ctx, SDK_memset, base + DATABUF_ZERO_B, 0, DATABUF_ZERO_B_BYTES);
    guest_call(ctx, SDK_memset, base + DATABUF_ZERO_C, 0, DATABUF_ZERO_C_BYTES);

    /* tables C and D: zero them and number the entries consecutively from the id base */
    u32 counter = 0;
    ctx->gpr[27] = 0;
    tbl = g_u32(ctx, SETDATA_TABLE_C);
    if (tbl != 0) {
        guest_call(ctx, SDK_memset, tbl, 0, SETDATA_TABLE_C_BYTES);
        for (u32 i = 0, off = 0; i < SETDATA_C_COUNT; i++, off += SETDATA_C_STRIDE) {
            g_w16(ctx, g_u32(ctx, SETDATA_TABLE_C) + off + 2, counter + SETDATA_ID_BASE);
            counter++;
        }
    }
    tbl = g_u32(ctx, SETDATA_TABLE_D);
    if (tbl != 0) {
        guest_call(ctx, SDK_memset, tbl, 0, SETDATA_TABLE_D_BYTES);    /* lis 1; addi -0x7840 */
        for (u32 i = 0, off = 0; i < SETDATA_D_COUNT; i++, off += SETDATA_D_STRIDE) {
            g_w16(ctx, g_u32(ctx, SETDATA_TABLE_D) + off + 4, counter + SETDATA_ID_BASE);
            counter++;
        }
    }
    ctx->gpr[27] = counter;

    /* reset the list heads and counters */
    g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_B, 0);
    g_w32(ctx, G_BATTLE_DEBUG_NAME_INDEX_A, 0);
    g_w32(ctx, G_SD_DOORREC_BUFFER, 0);
    g_w32(ctx, G_SD_SETDAT_BUFFER_B, 0);
    g_w32(ctx, G_SD_DOORREC_COUNT, 0);
    g_w32(ctx, G_SD_SETDAT_COUNT_B, 0);
    g_w32(ctx, SMALL_DATA(-0x5260), 0);

    /* loop A: entries at base + 4 + 8k (k = 17..0), release into the priority list */
    ctx->gpr[28] = base; ctx->gpr[29] = 0;
    for (s32 left = 0x11, off = 0x88; left >= 0; left--, off -= 8) {
        const u32 at = base + (u32)off + DATABUF_PAIR_SECOND;
        const u32 entry = g_u32(ctx, at);
        if (entry != 0) {
            guest_call(ctx, PSO3_PrioList_InsertSorted, g_u32(ctx, G_PRIO_POOL), entry);
            g_w32(ctx, at, 0);
        }
    }
    /* loop B: entries at base + 8k (k = 17..0) */
    for (s32 left = 0x11, off = 0x88; left >= 0; left--, off -= 8) {
        const u32 at = base + (u32)off;
        const u32 entry = g_u32(ctx, at);
        if (entry != 0) {
            guest_call(ctx, PSO3_PrioList_InsertSorted, g_u32(ctx, G_PRIO_POOL), entry);
            g_w32(ctx, at, 0);
        }
    }
    /* loop C: entries at base + 0x90 + 0x18k + 0x14 (k = 17..0), freed back to the heap */
    for (s32 left = 0x11, off = 0x198; left >= 0; left--, off -= 0x18) {
        const u32 at = base + DATABUF_SLOTS + (u32)off + DATABUF_SLOT_ENTRY_B;
        const u32 entry = g_u32(ctx, at);
        if (entry != 0) {
            guest_call(ctx, PSO3_Heap_FreeTo, g_u32(ctx, G_PRIO_HEAP), entry);
            g_w32(ctx, at, 0);
        }
    }
    /* loop D: same with +0x10 */
    for (s32 left = 0x11, off = 0x198; left >= 0; left--, off -= 0x18) {
        const u32 at = base + DATABUF_SLOTS + (u32)off + DATABUF_SLOT_ENTRY_A;
        const u32 entry = g_u32(ctx, at);
        if (entry != 0) {
            guest_call(ctx, PSO3_Heap_FreeTo, g_u32(ctx, G_PRIO_HEAP), entry);
            g_w32(ctx, at, 0);
        }
    }
    /* finally zero the slot block */
    guest_call(ctx, SDK_memset, base + DATABUF_SLOTS, 0, DATABUF_SLOTS_BYTES);

    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TObjCMMainMenu items-reveal animation */
enum { CMMENU_REVEAL = 0x38 };   /* f32 reveal value, 0.0 .. 1.0 */
#define CMMENU_STATE         G_CMM_MODE_GLOBAL   /* s32 menu state, 3..6 = reveal closing */
#define CMMENU_F32_M0_1667   (GUEST_R2 - 0x5548)   /* f32 -1/6: reveal step down in states 3..6 */
#define CMMENU_F32_0_0       (GUEST_R2 - 0x56B4)   /* f32 0.0: lower bound */
#define CMMENU_F32_0_00833   (GUEST_R2 - 0x5544)   /* f32 1/120: reveal step up */
#define CMMENU_F32_1_0       (GUEST_R2 - 0x56D4)   /* f32 1.0: upper bound */
#define CMMENU_F32_0_25      (GUEST_R2 - 0x5648)   /* f32 0.25: easing factor toward the maximum */


/** 8018E91C PSO3_TObjCMMainMenu_UpdateItemsReveal (43 instructions). Animates the reveal value at +0x38: during states 3..6 it ramps up and snaps to the constant if below it; otherwise it ramps by another step, optionally eases toward the maximum (global check) and clamps to it. */
void port_TObjCMMainMenu_UpdateItemsReveal(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* states 3..6: step the reveal value and clamp it at the lower bound */
    const s32 state = g_s32(ctx, CMMENU_STATE);
    ctx->gpr[0] = (u32)state;
    if (state < 7 && state >= 3) {
        double f2 = g_f32(ctx, self + CMMENU_REVEAL);
        double f1 = g_f32(ctx, CMMENU_F32_M0_1667);
        double f0 = g_f32(ctx, CMMENU_F32_0_0);
        f1 = (float)(f2 + f1);
        write_f32(ctx, self + CMMENU_REVEAL, f1);
        if (f1 < f0) write_f32(ctx, self + CMMENU_REVEAL, f0);                             /* bge skips: store only when f1 < f0 */
        set_fpr(ctx, 1, f1);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 0, f0);
        ctx->gpr[3] = self;
    } else {
        /* other states: step up, ease toward the maximum when the global check is set, clamp at the maximum */
        double f1 = g_f32(ctx, self + CMMENU_REVEAL);
        double f0 = g_f32(ctx, CMMENU_F32_0_00833);
        f0 = (float)(f1 + f0);
        write_f32(ctx, self + CMMENU_REVEAL, f0);
        ctx->gpr[3] = guest_call(ctx, PSO3_Global_Check4ed0Is1);
        if ((s32)ctx->gpr[3] != 0) {
            f0 = g_f32(ctx, CMMENU_F32_1_0);
            f1 = g_f32(ctx, self + CMMENU_REVEAL);
            double f2 = g_f32(ctx, CMMENU_F32_0_25);
            f0 = (float)(f0 - f1);
            set_fpr(ctx, 0, f0); set_fpr(ctx, 1, f1); set_fpr(ctx, 2, f2);
            fmadds_to_fpr(ctx, 0, 2, 0, 1);                                          /* fmadds f0 = f2*f0 + f1 */
            f0 = ctx->fpr[0];
            write_f32(ctx, self + CMMENU_REVEAL, f0);
        }
        double g1 = g_f32(ctx, self + CMMENU_REVEAL);
        double g0 = g_f32(ctx, CMMENU_F32_1_0);
        set_fpr(ctx, 1, g1);
        set_fpr(ctx, 0, g0);
        if (g1 > g0) write_f32(ctx, self + CMMENU_REVEAL, g0);                             /* ble skips */
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8019CF98 PSO3_TObjPlayer_CopyItemEntry_Thunk (22 instructions). Copy `count` 0x1C-byte item entries from src (r4) to dst (r5), one CopyItemEntry call each (dst first). */
void port_TObjPlayer_CopyItemEntry_Thunk(CPUState* ctx) {
    const s32 count = (s32)ctx->gpr[3];
    u32 src = ctx->gpr[4], dst = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = (u32)count;
    ctx->gpr[29] = src;
    ctx->gpr[30] = dst;
    ctx->gpr[31] = 0;
    for (s32 i = 0; i < count; i++) {
        const u32 s = src, d = dst;
        src += 0x1C; dst += 0x1C;
        ctx->gpr[29] = src; ctx->gpr[30] = dst; ctx->gpr[31] = (u32)i;
        guest_call(ctx, PSO3_TObjPlayer_CopyItemEntry, d, s);
        ctx->gpr[31] = (u32)(i + 1);
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801A1ABC PSO3_ItemTrade_ResetAndMarkD (10 instructions). Clears the s16 at r13-0x4D50, then marks the UI object for deletion (r3 passed through). */
void port_ItemTrade_ResetAndMarkD(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    g_w16(ctx, G_TRADE_FLAGS_8057D1D0, 0);
    guest_call(ctx, PSO3_UIObject_MarkForDelete_ThunkB, self);
    port_frame_leave(ctx, 0x10);
}

/* TCheckMemoryCard object and handler table */
enum {
    MEMCARD_STATE          = 0x20,    /* s32 current state */
    MEMCARD_HANDLER_STRIDE = 0x18,    /* bytes per handler record */
    MEMCARD_STK_PTMF       = 8,       /* 12-byte pointer-to-member copy on the stack */
};
#define MEMCARD_HANDLER_TABLE G_MEMCARD_STATE_TABLE   /* handler records indexed by state */


/** 801BFB04 PSO3_TCheckMemoryCard_SetState (33 instructions). Store a new state at +0x20 and, when it changed, call that state's pointer-to-member handler (12-byte records at 0x8046A430 + state*0x18 copied to the stack). */
void port_TCheckMemoryCard_SetState(CPUState* ctx) {
    const u32 self = ctx->gpr[3], state = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if ((s32)g_u32(ctx, self + MEMCARD_STATE) != (s32)state) {
        /* store the state, then copy its handler record to the stack and call it when set */
        g_w32(ctx, self + MEMCARD_STATE, state);
        const u32 rec = MEMCARD_HANDLER_TABLE + g_u32(ctx, self + MEMCARD_STATE) * MEMCARD_HANDLER_STRIDE;
        const u32 w0 = g_u32(ctx, rec), w1 = g_u32(ctx, rec + 4), w2 = g_u32(ctx, rec + 8);
        g_w32(ctx, sp + MEMCARD_STK_PTMF, w0);
        g_w32(ctx, sp + MEMCARD_STK_PTMF + 4, w1);
        g_w32(ctx, sp + MEMCARD_STK_PTMF + 8, w2);
        if (guest_call(ctx, SDK___ptmf_test, sp + MEMCARD_STK_PTMF) != 0) {
            ctx->gpr[12] = sp + MEMCARD_STK_PTMF;
            guest_call(ctx, SDK___ptmf_scall, self);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801D73B8 PSO3_TItemSubEffBase_Ctor (15 instructions). Runs the TObject constructor (r4 unchanged from entry) and installs the vtable at +0x18; returns this. */
void port_TItemSubEffBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, ctx->gpr[4]);
    ctx->gpr[4] = 0x80440000u;                                               /* lis r4,-0x7fbc */
    ctx->gpr[0] = G_VTABLE_TITEM_MAG_SUB;                                               /* addi r0,r4,-0x1310 */
    g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TITEM_MAG_SUB);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObj_FloatingCardMaterial fields */
enum {
    FLOATCARD_MODEL_FRAMES = 0x4,  /* in the model object: frame count */
    FLOATCARD_STK_VEC_A  = 0x08,   /* sp: vec3 particle position (state 6) */
    FLOATCARD_STK_VEC_B  = 0x14,   /* sp: vec3 particle position (states 3, 7, 8) */
    FLOATCARD_STK_MAGIC_HI = 0x20, /* sp: int-to-double conversion pair (high word) */
    FLOATCARD_STK_MAGIC_LO = 0x24, /* sp: int-to-double conversion pair (low word) */
    FLOATCARD_POS        = 0x90,   /* vec3 position, reset from FLOATCARD_POS_SRC */
    FLOATCARD_POS_SRC    = 0xA0,   /* pointer to the home position */
    FLOATCARD_ANIM_TIME  = 0xA4,   /* f32 animation frame, +2.0 per update, wraps at the model frame count */
    FLOATCARD_STEP_COUNT = 0xA8,   /* s32 frames spent in the current state */
    FLOATCARD_SCALE_X    = 0xAC,   /* f32 */
    FLOATCARD_SCALE_Y    = 0xB0,   /* f32 */
    FLOATCARD_SCALE_Z    = 0xB4,   /* f32 */
    FLOATCARD_MODEL      = 0xBC,   /* pointer to the model object (frame count at +4) */
    FLOATCARD_STATE      = 0xCC,   /* s32 state 0..8 */
};
#define FLOATCARD_WAIT_A_FRAMES   SMALL_DATA(-0x6BE0)   /* s32 60: state 0 length */
#define FLOATCARD_WAIT_B_FRAMES   SMALL_DATA(-0x6BDC)   /* s32 90: state 2 length */
#define FLOATCARD_HOLD_FRAMES     SMALL_DATA(-0x6BD4)   /* s32 140: state 6 start delay */
#define FLOATCARD_BURST_END       SMALL_DATA(-0x6BD8)   /* s32 150: state 6 end */
#define FLOATCARD_FALL_WAIT       SMALL_DATA(-0x42C0)   /* s32 frames to wait in state 8 */
#define FLOATCARD_SCALE_STEP      SMALL_DATA(-0x6BE4)   /* f32 0.2: scale step per update */
#define FLOATCARD_BURST_OFFSET_A 0x8047E2BCu   /* vec3 particle offset used in states 3 */
#define FLOATCARD_BURST_OFFSET_B 0x8047E2B0u   /* vec3 particle offset used in states 6..8 */
#define FLOATCARD_F64_BIAS       0x8041CC68u   /* f64 int-to-double bias (0x4330000080000000) */
#define FLOATCARD_MAGIC_HI       0x43300000u
#define FLOATCARD_F32_0_5   (GUEST_R2 - 0x3CD8)   /* f32 0.5 */
#define FLOATCARD_F32_0_0   (GUEST_R2 - 0x3CD4)   /* f32 0.0 */
#define FLOATCARD_F32_1_5   (GUEST_R2 - 0x3CD0)   /* f32 1.5 */
#define FLOATCARD_F32_1_0   (GUEST_R2 - 0x3CCC)   /* f32 1.0 */
#define FLOATCARD_F32_2_0   (GUEST_R2 - 0x3CC8)   /* f32 2.0: animation step */


/** 80270C68 PSO3_TObj_FloatingCardMaterial_Update (267 instructions). Per-frame state machine (state at +0xCC, 9-entry jump table at 0x8047E2FC) that floats the card material up and down with particles, then advances the +0xA4 timer. */
void port_TObj_FloatingCardMaterial_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self;
    const u32 bits = guest_call(ctx, PSO3_Global_TestBits, 2);
    ctx->gpr[31] = bits;
    const u32 state = g_u32(ctx, self + FLOATCARD_STATE);
    if (state <= 8) {
        switch (state) {
        case 0: {   /* wait, then go to state 1 */
            const s32 steps = g_s32(ctx, self + FLOATCARD_STEP_COUNT);
            g_w32(ctx, self + FLOATCARD_STEP_COUNT, (u32)(steps + 1));
            if (steps > g_s32(ctx, FLOATCARD_WAIT_A_FRAMES)) { g_w32(ctx, self + FLOATCARD_STATE, 1); g_w32(ctx, self + FLOATCARD_STEP_COUNT, 0); }
            break;
        }
        case 1:   /* step the card toward its target, then state 2 */
            if (guest_call(ctx, PSO3_TObj_FloatingCardMaterial_StepTowardTarget, self) != 0) g_w32(ctx, self + FLOATCARD_STATE, 2);
            break;
        case 2: {   /* wait again, then state 3 */
            const s32 steps = g_s32(ctx, self + FLOATCARD_STEP_COUNT);
            g_w32(ctx, self + FLOATCARD_STEP_COUNT, (u32)(steps + 1));
            if (steps > g_s32(ctx, FLOATCARD_WAIT_B_FRAMES)) { g_w32(ctx, self + FLOATCARD_STATE, 3); g_w32(ctx, self + FLOATCARD_STEP_COUNT, 0); }
            break;
        }
        case 3: {   /* spawn particles and shrink the scale until it reaches zero, then state 5 */
            const s32 steps = g_s32(ctx, self + FLOATCARD_STEP_COUNT);
            g_w32(ctx, self + FLOATCARD_STEP_COUNT, (u32)(steps + 1));
            if (steps >= 3) {
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + FLOATCARD_STK_VEC_B, FLOATCARD_BURST_OFFSET_A);
                ci57_g1_burst(ctx, self, sp + FLOATCARD_STK_VEC_B, bits, -0x6BF0);
                g_w32(ctx, self + FLOATCARD_STEP_COUNT, 0);
            }
            set_fpr(ctx, 1, g_f32(ctx, self + FLOATCARD_SCALE_X));
            set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_SCALE_STEP));
            set_fpr(ctx, 2, g_f32(ctx, FLOATCARD_F32_0_5));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
            set_fpr(ctx, 1, g_f32(ctx, FLOATCARD_F32_0_0));
            write_f32(ctx, self + FLOATCARD_SCALE_X, ctx->fpr[0]);
            set_fpr(ctx, 3, g_f32(ctx, FLOATCARD_SCALE_STEP));
            set_fpr(ctx, 0, g_f32(ctx, self + FLOATCARD_SCALE_Y));
            ci57_g1_fma(ctx, 0, 3, 2, 0, false, false);
            write_f32(ctx, self + FLOATCARD_SCALE_Y, ctx->fpr[0]);
            set_fpr(ctx, 2, g_f32(ctx, self + FLOATCARD_SCALE_Z));
            set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_SCALE_STEP));
            set_fpr(ctx, 0, (float)(ctx->fpr[2] - ctx->fpr[0]));
            write_f32(ctx, self + FLOATCARD_SCALE_Z, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, self + FLOATCARD_SCALE_X));
            if (!(ctx->fpr[0] <= ctx->fpr[1])) break;   /* fcmpo f0,f1; cror lt,eq; bne */
            write_f32(ctx, self + FLOATCARD_SCALE_Z, ctx->fpr[1]);
            set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_F32_1_5));
            write_f32(ctx, self + FLOATCARD_SCALE_X, ctx->fpr[1]);
            write_f32(ctx, self + FLOATCARD_SCALE_Y, ctx->fpr[0]);
            guest_call(ctx, PSO3_TObj_FloatingCardMaterial_SelectModelAndMotion, self, 1);
            g_w32(ctx, self + FLOATCARD_STATE, 5);
            g_w32(ctx, self + FLOATCARD_STEP_COUNT, 0);
            break;
        }
        case 4:     /* jump-table entry goes straight to the common tail */
            break;
        case 5: {   /* spawn particles and grow the scale back to 1.0, then state 6 */
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + FLOATCARD_STK_VEC_B, FLOATCARD_BURST_OFFSET_A);
            ci57_g1_burst(ctx, self, sp + FLOATCARD_STK_VEC_B, bits, -0x6BF0);
            set_fpr(ctx, 1, g_f32(ctx, self + FLOATCARD_SCALE_X));
            set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_SCALE_STEP));
            set_fpr(ctx, 2, g_f32(ctx, FLOATCARD_F32_0_5));
            set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
            set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_F32_1_0));
            write_f32(ctx, self + FLOATCARD_SCALE_X, ctx->fpr[1]);
            set_fpr(ctx, 3, g_f32(ctx, FLOATCARD_SCALE_STEP));
            set_fpr(ctx, 1, g_f32(ctx, self + FLOATCARD_SCALE_Y));
            ci57_g1_fma(ctx, 1, 3, 2, 1, true, true);   /* fnmsubs f1 = -(f3*f2 - f1) */
            write_f32(ctx, self + FLOATCARD_SCALE_Y, ctx->fpr[1]);
            set_fpr(ctx, 2, g_f32(ctx, self + FLOATCARD_SCALE_Z));
            set_fpr(ctx, 1, g_f32(ctx, FLOATCARD_SCALE_STEP));
            set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
            write_f32(ctx, self + FLOATCARD_SCALE_Z, ctx->fpr[1]);
            set_fpr(ctx, 1, g_f32(ctx, self + FLOATCARD_SCALE_X));
            if (!(ctx->fpr[1] >= ctx->fpr[0])) break;   /* fcmpo f1,f0; cror gt,eq; bne */
            write_f32(ctx, self + FLOATCARD_SCALE_Z, ctx->fpr[0]);
            write_f32(ctx, self + FLOATCARD_SCALE_Y, ctx->fpr[0]);
            write_f32(ctx, self + FLOATCARD_SCALE_X, ctx->fpr[0]);
            g_w32(ctx, self + FLOATCARD_STATE, 6);
            break;
        }
        case 6: {   /* particle burst for a while, then state 7 */
            const s32 steps = g_s32(ctx, self + FLOATCARD_STEP_COUNT);
            g_w32(ctx, self + FLOATCARD_STEP_COUNT, (u32)(steps + 1));
            if (steps <= g_s32(ctx, FLOATCARD_HOLD_FRAMES)) break;
            const u32 src = FLOATCARD_BURST_OFFSET_B;
            const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
            g_w32(ctx, sp + FLOATCARD_STK_VEC_A, w0);
            g_w32(ctx, sp + FLOATCARD_STK_VEC_A + 4, w1);
            g_w32(ctx, sp + FLOATCARD_STK_VEC_A + 8, w2);
            ci57_g1_burst(ctx, self, sp + FLOATCARD_STK_VEC_A, bits, -0x6BEC);
            if (g_s32(ctx, self + FLOATCARD_STEP_COUNT) > g_s32(ctx, FLOATCARD_BURST_END)) {
                g_w32(ctx, self + FLOATCARD_STATE, 7);
                g_w32(ctx, self + FLOATCARD_STEP_COUNT, 0);
            }
            break;
        }
        case 7: {   /* particles; shrink the scale again until zero, then state 8 */
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + FLOATCARD_STK_VEC_B, FLOATCARD_BURST_OFFSET_B);
            ci57_g1_burst(ctx, self, sp + FLOATCARD_STK_VEC_B, bits, -0x6BEC);
            if ((s32)(s8)g_u8(ctx, G_FLOATING_CARD_MATERIAL_STATIC_INIT) == 0) {
                set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_F32_1_5));
                g_w8(ctx, G_FLOATING_CARD_MATERIAL_STATIC_INIT, 1);
                write_f32(ctx, G_FLOATING_CARD_MATERIAL_STATIC_F32, ctx->fpr[0]);
            }
            set_fpr(ctx, 2, g_f32(ctx, self + FLOATCARD_SCALE_X));
            set_fpr(ctx, 1, g_f32(ctx, FLOATCARD_SCALE_STEP));
            set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_F32_0_0));
            set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
            write_f32(ctx, self + FLOATCARD_SCALE_X, ctx->fpr[1]);
            set_fpr(ctx, 3, g_f32(ctx, FLOATCARD_SCALE_STEP));
            set_fpr(ctx, 2, g_f32(ctx, G_FLOATING_CARD_MATERIAL_STATIC_F32));
            set_fpr(ctx, 1, g_f32(ctx, self + FLOATCARD_SCALE_Y));
            ci57_g1_fma(ctx, 1, 3, 2, 1, false, false);
            write_f32(ctx, self + FLOATCARD_SCALE_Y, ctx->fpr[1]);
            set_fpr(ctx, 2, g_f32(ctx, self + FLOATCARD_SCALE_Z));
            set_fpr(ctx, 1, g_f32(ctx, FLOATCARD_SCALE_STEP));
            set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
            write_f32(ctx, self + FLOATCARD_SCALE_Z, ctx->fpr[1]);
            set_fpr(ctx, 1, g_f32(ctx, self + FLOATCARD_SCALE_X));
            if (!(ctx->fpr[1] <= ctx->fpr[0])) break;   /* fcmpo f1,f0; cror lt,eq; bne */
            write_f32(ctx, self + FLOATCARD_SCALE_Z, ctx->fpr[0]);
            write_f32(ctx, self + FLOATCARD_SCALE_Y, ctx->fpr[0]);
            write_f32(ctx, self + FLOATCARD_SCALE_X, ctx->fpr[0]);
            g_w32(ctx, self + FLOATCARD_STATE, 8);
            g_w32(ctx, self + FLOATCARD_STEP_COUNT, 0);
            break;
        }
        case 8: {   /* particles; after the wait reset position and scale, back to state 0 */
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + FLOATCARD_STK_VEC_B, FLOATCARD_BURST_OFFSET_B);
            ci57_g1_burst(ctx, self, sp + FLOATCARD_STK_VEC_B, bits, -0x6BEC);
            const s32 steps = g_s32(ctx, self + FLOATCARD_STEP_COUNT);
            g_w32(ctx, self + FLOATCARD_STEP_COUNT, (u32)(steps + 1));
            if (steps <= g_s32(ctx, FLOATCARD_FALL_WAIT)) break;
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + FLOATCARD_POS, g_u32(ctx, self + FLOATCARD_POS_SRC));
            set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_F32_1_0));
            write_f32(ctx, self + FLOATCARD_SCALE_Z, ctx->fpr[0]);
            write_f32(ctx, self + FLOATCARD_SCALE_Y, ctx->fpr[0]);
            write_f32(ctx, self + FLOATCARD_SCALE_X, ctx->fpr[0]);
            guest_call(ctx, PSO3_TObj_FloatingCardMaterial_SelectModelAndMotion, self, 0);
            g_w32(ctx, self + FLOATCARD_STATE, 0);
            g_w32(ctx, self + FLOATCARD_STEP_COUNT, 0);
            break;
        }
        }
    }
    /* common tail: advance the +0xA4 timer, clamp it to the model's frame count */
    set_fpr(ctx, 1, g_f32(ctx, self + FLOATCARD_ANIM_TIME));
    set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_F32_2_0));
    g_w32(ctx, sp + FLOATCARD_STK_MAGIC_HI, FLOATCARD_MAGIC_HI);
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    ctx->fpr[1] = read_f64(ctx, FLOATCARD_F64_BIAS);
    write_f32(ctx, self + FLOATCARD_ANIM_TIME, ctx->fpr[0]);
    const u32 obj = g_u32(ctx, self + FLOATCARD_MODEL);
    ctx->gpr[3] = obj;
    set_fpr(ctx, 2, g_f32(ctx, self + FLOATCARD_ANIM_TIME));
    g_w32(ctx, sp + FLOATCARD_STK_MAGIC_LO, g_u32(ctx, obj + FLOATCARD_MODEL_FRAMES) /* model frame count */);
    ctx->fpr[0] = read_f64(ctx, sp + FLOATCARD_STK_MAGIC_HI);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    if (ctx->fpr[2] >= ctx->fpr[0]) {                   /* fcmpo f2,f0; cror gt,eq */
        set_fpr(ctx, 0, g_f32(ctx, FLOATCARD_F32_0_0));
        write_f32(ctx, self + FLOATCARD_ANIM_TIME, ctx->fpr[0]);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 8029AF9C PSO3_SysInit_CardTrade_Term (14 instructions). Run the no-op stub, then mark the card-trade UI object for deletion and clear its pointer. */
void port_SysInit_CardTrade_Term(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Stub_Nop_J);
    const u32 obj = g_u32(ctx, G_CARD_TRADE_INSTANCE);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        g_w32(ctx, G_CARD_TRADE_INSTANCE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/* Key-card data: 0x1C2 8-byte keys start at +0x450 */
enum {
    KEYCARD_TABLE        = 0x450,
    KEYCARD_ENTRY_COUNT  = 0x1C2,
    KEYCARD_ENTRY_SIZE   = 8,
};
#define KEYCARD_GRAPH_MASK  0xFFFu   /* 12-bit fields of the packed value */
#define KEYCARD_GRAPH_SHIFT 12


/** 802A1CCC PSO3_KeyCard_GraphStep (24 instructions). Takes a 64-bit-ish value in r5:r6; returns -1 when both are zero, else the low word of __mod2u((r5 & 0xFFF):r6, 0:((r5 >> 12) & 0xFFF)). */
void port_KeyCard_GraphStep(CPUState* ctx) {
    const u32 r5 = ctx->gpr[5], r6 = ctx->gpr[6];
    port_frame_enter(ctx, 0x10);
    u32 r4;
    ctx->gpr[9] = 0;
    /* zero value: -1; otherwise a 64-bit modulo of the two 12-bit fields */
    if (r6 == 0 && r5 == 0) {
        r4 = 0xFFFFFFFFu;
    } else {
        const u32 r7 = (u32)((s32)r5 >> KEYCARD_GRAPH_SHIFT);
        const u32 r0 = (u32)((s32)r5 >> 31);
        ctx->gpr[8] = KEYCARD_GRAPH_MASK;
        ctx->gpr[7] = r7;
        ctx->gpr[0] = r0;
        guest_call(ctx, SDK___mod2u, r5 & KEYCARD_GRAPH_MASK, r6, 0u, r7 & KEYCARD_GRAPH_MASK);    /* __mod2u(r3:r4, r5:r6) */
        r4 = ctx->gpr[4]; /* CHECK: relies on guest_call leaving the callee's r4 in ctx->gpr[4] */
    }
    ctx->gpr[4] = r4;
    ctx->gpr[3] = r4;
    port_frame_leave(ctx, 0x10);
}

/* Card_CheckSerialNo stack slots and table */
enum {
    STK_SERIAL_HI = 0x08,   /* u32 high word of the card serial (zeroed after the read) */
    STK_SERIAL_LO = 0x0C,   /* u32 low word */
    STK_KEY_HI    = 0x10,   /* high word of the result, top byte = byte sum */
    STK_KEY_LO    = 0x14,   /* low word of the result */
};
#define CARD_SERIAL_MULT_TABLE G_CARD_SERIAL_MULT_TABLE   /* s16 multipliers indexed by the second argument */


/** 802A1D2C PSO3_Card_CheckSerialNo (53 instructions). Reads the memory-card serial number (CARDGetSerialNo), mixes it with a table entry and the argument into a 64-bit value, puts the byte sum of 7 of its bytes in the top byte; returns the 64-bit result in r3:r4. */
void port_Card_CheckSerialNo(CPUState* ctx) {
    const u32 arg = ctx->gpr[4], idx = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* multiplier for this index */
    const s32 r30 = g_s16(ctx, CARD_SERIAL_MULT_TABLE + (idx << 1));   /* lhax */
    const u32 r31 = (u32)((s32)r30 >> 31);
    /* read the memory-card serial number */
    guest_call(ctx, SDK_CARDGetSerialNo, 0, sp + STK_SERIAL_HI);
    const u32 lo = g_u32(ctx, sp + STK_SERIAL_LO);
    (void)g_u32(ctx, sp + STK_SERIAL_HI);
    const s32 r10 = (s16)arg;
    const u32 r9 = (u32)(r10 >> 31);
    g_w32(ctx, sp + STK_SERIAL_LO, lo);
    g_w32(ctx, sp + STK_SERIAL_HI, 0);
    const u64 prod = (u64)lo * (u32)r30;
    const u32 mulhi = (u32)(prod >> 32);
    const u32 mullo = (u32)prod;
    const u32 r7 = mulhi + 0u;                                               /* mullw(0, r30) = 0 */
    const u32 r6 = lo * r31;
    const u64 lowsum = (u64)(u32)r10 + mullo;
    const u32 r5 = (u32)lowsum;
    const u32 carry = (u32)(lowsum >> 32);
    g_w32(ctx, sp + STK_KEY_LO, r5);
    g_w32(ctx, sp + STK_KEY_LO, r5);
    const u32 hi = r9 + (r7 + r6) + carry;                                   /* adde */
    g_w32(ctx, sp + STK_KEY_HI, hi);
    g_w32(ctx, sp + STK_KEY_HI, hi | ((u32)r30 << 12));
    /* the top byte gets the byte sum of the 7 bytes below it */
    u32 sum = 0;
    for (u32 i = 0; i < 7; i++) sum += g_u8(ctx, sp + STK_KEY_HI + 1 + i);
    g_w8(ctx, sp + STK_KEY_HI, sum);
    ctx->gpr[4] = g_u32(ctx, sp + STK_KEY_LO);
    ctx->gpr[3] = g_u32(ctx, sp + STK_KEY_HI);
    port_frame_leave(ctx, 0x30);
}

/** 802A1F0C PSO3_KeyCard_IsEmpty (19 instructions). Returns 1 when any of the 450 8-byte entries at +0x450 is all zero, else 0. */
void port_KeyCard_IsEmpty(CPUState* ctx) {
    const u32 base = ctx->gpr[3];
    /* any all-zero entry means the table has a free slot */
    for (u32 off = 0, n = 0; n < KEYCARD_ENTRY_COUNT; n++, off += KEYCARD_ENTRY_SIZE) {
        const u32 hi = g_u32(ctx, base + off + KEYCARD_TABLE), lo = g_u32(ctx, base + off + KEYCARD_TABLE + 4);
        if (((hi ^ 0) | (lo ^ 0)) == 0) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}

/** 802A1F58 PSO3_KeyCard_Find (23 instructions). Returns 1 if the 64-bit key (r5 high, r6 low) is in the 0x1C2-entry table at +0x450, 0 for a zero key or no match. */
void port_KeyCard_Find(CPUState* ctx) {
    const u32 self = ctx->gpr[3], hi = ctx->gpr[5], lo = ctx->gpr[6];
    if (hi == 0 && lo == 0) { ctx->gpr[3] = 0; return; }
    /* linear search for the 64-bit key */
    for (u32 i = 0, off = KEYCARD_TABLE; i < KEYCARD_ENTRY_COUNT; i++, off += KEYCARD_ENTRY_SIZE) {
        if (g_u32(ctx, self + off) == hi && g_u32(ctx, self + off + 4) == lo) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}

#define CARDOBJ_PAIR G_CTRADE_GLOBAL_WORD_0   /* two object pointers */
enum { CARDOBJ_FLAGS_SUBOBJ = 0x1C };   /* flag holder inside each object */


/** 802F82B8 PSO3_CardObjFlags_Set20AndClearAe (38 instructions). For the pair at 804F6AF8: flag 0 -> clear E0 on [0], set 20 on [1]; otherwise the reverse. */
void port_CardObjFlags_Set20AndClearAe(CPUState* ctx) {
    const s32 mode = (s32)ctx->gpr[3];
    const u32 pair = CARDOBJ_PAIR;
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 first = mode == 0 ? PSO3_AeFlags4_ClearE0 : PSO3_CardObjFlags_Set20_8024F244;    /* ClearE0 : Set20 */
    const u32 second = mode == 0 ? PSO3_CardObjFlags_Set20_8024F244 : PSO3_AeFlags4_ClearE0;
    /* apply the two handlers to the two objects of the pair */
    u32 p = g_u32(ctx, pair);
    ctx->gpr[3] = p;
    if (p != 0) guest_call(ctx, first, p + CARDOBJ_FLAGS_SUBOBJ);
    p = g_u32(ctx, pair + 4);
    ctx->gpr[3] = p;
    if (p != 0) guest_call(ctx, second, p + CARDOBJ_FLAGS_SUBOBJ);
    port_frame_leave(ctx, 0x10);
}

/* Card sin-texture media tables (G_MEDIA_TABLES) and small-data state */
enum {
    SINTEX_TEXLISTS      = 0x60,   /* 8 texture lists, 8 bytes each */
    SINTEX_OBJECTS       = 0xA0,   /* 8 object pointers */
    SINTEX_MOTIONS       = 0xC0,   /* 8 motion pointers */
    SINTEX_PLAYER_TEX    = 0xE0,   /* s8 texture index per player */
    SINTEX_PLAYER_MODEL  = 0x100,  /* s8 model index per player */
    SINTEX_PLAYER_MOTION = 0x120,  /* s8 motion index per player */
};
#define SINTEX_DEFAULT_NAME 0x8042D0E4u   /* default name string copied into the name buffer */
#define SINTEX_LOADED            G_NJ_MEDIA_ACTIVE   /* 1 once LoadAll has run */
#define SINTEX_NAME_BUF          G_SINTEX_NAME_BUF   /* 0x1C-byte name buffer */
#define SINTEX_TEX_LOADED_MASK   G_NJ_MEDIA_TEX_MASK   /* bit per loaded texture */
#define SINTEX_MODEL_LOADED_MASK G_NJ_MEDIA_OBJ_MASK_A   /* bit per loaded model */
#define SINTEX_MOTION_LOADED_MASK G_NJ_MEDIA_OBJ_MASK_B  /* bit per loaded motion */
#define SINTEX_PLAYER_TEX_MASK   G_SINTEX_PLAYER_TEX_MASK   /* bit per player with a texture */
#define SINTEX_PLAYER_MODEL_MASK G_SINTEX_PLAYER_MODEL_MASK   /* bit per player with a model */
#define SINTEX_PLAYER_MOTION_MASK G_SINTEX_PLAYER_MOTION_MASK  /* bit per player with a motion */


/** 8030996C PSO3_CardSinTex_LoadAll (64 instructions). On first call: allocate and fill the 0x1C-byte name buffer, init eight texture slots (0x8038BD44) and clear their state words, then load slots 1/2/3 for each of the 8 indices. */
void port_CardSinTex_LoadAll(CPUState* ctx) {
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x30);
    const u32 base = G_MEDIA_TABLES /* lis -0x7fb1; addi 0x6ed8 */;
    ctx->gpr[25] = base;
    ctx->gpr[3] = 0x804F0000u /* lis -0x7fb1 */;
    if (g_s32(ctx, SINTEX_LOADED) == 0) {
        g_w32(ctx, SINTEX_LOADED, 1);
        /* allocate and fill the name buffer */
        const u32 name = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x1C);
        g_w32(ctx, SINTEX_NAME_BUF, name);
        guest_call(ctx, SDK_strncpy, name, SINTEX_DEFAULT_NAME, 0x1C);
        ctx->gpr[26] = 0;
        ctx->gpr[27] = base + SINTEX_OBJECTS;
        ctx->gpr[28] = base + SINTEX_MOTIONS;
        g_w32(ctx, SINTEX_TEX_LOADED_MASK, 0);
        g_w32(ctx, SINTEX_MODEL_LOADED_MASK, 0);
        g_w32(ctx, SINTEX_MOTION_LOADED_MASK, 0);
        g_w32(ctx, SINTEX_PLAYER_TEX_MASK, 0);
        g_w32(ctx, SINTEX_PLAYER_MODEL_MASK, 0);
        g_w32(ctx, SINTEX_PLAYER_MOTION_MASK, 0);
        /* init the eight texture slots and clear their object / motion pointers */
        for (u32 i = 0; i < 8; i++) {
            ctx->gpr[24] = i; ctx->gpr[29] = i * 8; ctx->gpr[30] = i * 12; ctx->gpr[31] = i * 4;
            guest_call(ctx, 0x8038BD44u, base + SINTEX_TEXLISTS + i * 8, base + i * 12, g_u32(ctx, SINTEX_NAME_BUF), 1);
            g_w32(ctx, base + SINTEX_OBJECTS + i * 4, 0);
            g_w32(ctx, base + SINTEX_MOTIONS + i * 4, 0);
        }
        /* load slots 1, 2 and 3 for each index */
        for (u32 i = 0; i < 8; i++) {
            ctx->gpr[24] = i;
            guest_call(ctx, PSO3_DlAsset_LoadSlot, 1, i);
            guest_call(ctx, PSO3_DlAsset_LoadSlot, 2, i);
            guest_call(ctx, PSO3_DlAsset_LoadSlot, 3, i);
        }
    }
    ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TObjSinBoardCard object fields */
enum {
    SINBOARD_POS      = 0x38,   /* vec3 position */
    SINBOARD_ROT_X    = 0x5C,
    SINBOARD_ROT_Y    = 0x60,
    SINBOARD_ROT_Z    = 0x64,
    SINBOARD_SCALE    = 0x68,   /* vec3 scale */
    SINBOARD_PLAYER   = 0x90,   /* player index selecting the media slots */
    SINBOARD_SCALE2   = 0x94,   /* vec3 extra scale, applied when the billboard faces the camera */
    SINBOARD_TIME     = 0xA0,   /* motion time */
};
enum {   /* stack slots of the board render */
    SBSTK_VEC = 0x08,          /* vec3 facing vector (its z decides the billboard scale) */
    SBSTK_ATTR = 0x14,         /* 16 bytes: halfword attributes (colour 0xFF) of the quad */
    SBSTK_STRIP = 0x24,        /* strip descriptor: position / words / attr pointers, vertex count */
    SBSTK_WORDS = 0x34,        /* four words copied from SINBOARD_QUAD_WORDS */
    SBSTK_POSITIONS = 0x44,    /* four vec3 quad corners copied from SINBOARD_QUAD_POSITIONS */
    SBSTK_MAGIC_HI = 0x78,     /* int-to-double conversion pair (0x43300000 : value) */
};
#define SINBOARD_QUAD_POSITIONS 0x8042D0F4u   /* 12 words: the four corners of the billboard quad */
#define SINBOARD_QUAD_WORDS     0x8042D124u   /* 4 words of the quad descriptor */
#define SINBOARD_FACING_VEC     0x8042D134u   /* vec3 transformed by the view matrix to test the facing */
#define SINBOARD_F64_BIAS       0x8042D150u   /* f64 int-to-double bias */
#define SINBOARD_F32_0_0 (GUEST_R2 - 0x2CA8)   /* f32 0.0 */


/** 80309D7C PSO3_TObjSinBoardCard_Render (220 instructions). Draws a board card: as a motion/object model when the per-player model slot is set, else as a textured billboard quad. */
void port_TObjSinBoardCard_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    const u32 base = G_MEDIA_TABLES;   /* lis -0x7fb1; addi 0x6ED8 */
    s32 tex = -1, model = -1, motion = -1;
    u32 r3 = self;
    ctx->gpr[27] = self;
    ctx->gpr[31] = base;
    if (g_u32(ctx, SINTEX_LOADED) == 0) goto done;
    {
        /* look up this player's texture, model and motion slots (-1 = none) */
        const u32 player = g_u32(ctx, self + SINBOARD_PLAYER);
        const u32 bit = ci57_g2_slw(1, player);
        ctx->gpr[30] = (u32)tex; ctx->gpr[29] = (u32)model; ctx->gpr[28] = (u32)motion;
        if (g_u32(ctx, SINTEX_PLAYER_TEX_MASK) & bit) {
            r3 = g_u32(ctx, SINTEX_TEX_LOADED_MASK);
            tex = g_s8(ctx, base + SINTEX_PLAYER_TEX + player);
            if ((r3 & ci57_g2_slw(1, (u32)tex)) == 0) tex = -1;
        }
        if (g_u32(ctx, SINTEX_PLAYER_MODEL_MASK) & bit) {
            r3 = g_u32(ctx, SINTEX_MODEL_LOADED_MASK);
            model = g_s8(ctx, base + SINTEX_PLAYER_MODEL + player);
            if ((r3 & ci57_g2_slw(1, (u32)model)) == 0) model = -1;
        }
        if (g_u32(ctx, SINTEX_PLAYER_MOTION_MASK) & bit) {
            r3 = g_u32(ctx, SINTEX_MOTION_LOADED_MASK);
            motion = g_s8(ctx, base + SINTEX_PLAYER_MOTION + player);
            if ((r3 & ci57_g2_slw(1, (u32)motion)) == 0) motion = -1;
        }
        ctx->gpr[30] = (u32)tex; ctx->gpr[29] = (u32)model; ctx->gpr[28] = (u32)motion;
        ctx->gpr[3] = r3;
    }
    /* no texture: nothing to draw */
    if (tex < 0) goto done;

    /* model path: translate, rotate, scale and draw the object (with its motion if any) */
    if (model >= 0) {
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, base + SINTEX_TEXLISTS + (u32)tex * 8);
        guest_call(ctx, PSO3_Nj_SetTextureNum_80388E3C, 0);
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        set_fpr(ctx, 1, g_f32(ctx, self + SINBOARD_POS)); set_fpr(ctx, 2, g_f32(ctx, self + SINBOARD_POS + 4)); set_fpr(ctx, 3, g_f32(ctx, self + SINBOARD_POS + 8));
        guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, g_u32(ctx, self + SINBOARD_ROT_Z));
        guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0, g_u32(ctx, self + SINBOARD_ROT_X));
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + SINBOARD_ROT_Y));
        set_fpr(ctx, 1, g_f32(ctx, self + SINBOARD_SCALE)); set_fpr(ctx, 2, g_f32(ctx, self + SINBOARD_SCALE + 4)); set_fpr(ctx, 3, g_f32(ctx, self + SINBOARD_SCALE + 8));
        guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
        const u32 object = g_u32(ctx, base + SINTEX_OBJECTS + (u32)model * 4);
        ctx->gpr[3] = object;
        if (object != 0) {
            if (motion < 0) {
                guest_call(ctx, PSO3_Nj_DrawObject_80389B50, object);
            } else {
                const u32 motionRec = g_u32(ctx, base + SINTEX_MOTIONS + (u32)motion * 4);
                ctx->gpr[4] = motionRec;
                if (motionRec != 0) {
                    const u32 time = g_u32(ctx, self + SINBOARD_TIME), length = g_u32(ctx, motionRec + 4);
                    const u32 quot = length ? time / length : 0;
                    const u32 rem = time - quot * length;
                    g_w32(ctx, sp + SBSTK_MAGIC_HI, 0x43300000u);
                    g_w32(ctx, sp + SBSTK_MAGIC_HI + 4, rem ^ 0x80000000u);
                    const double f0 = read_f64(ctx, sp + SBSTK_MAGIC_HI);
                    const double f1 = read_f64(ctx, SINBOARD_F64_BIAS);
                    ctx->fpr[0] = f0; ctx->fpr[1] = f1;
                    set_fpr(ctx, 1, (float)(f0 - f1));
                    guest_call(ctx, PSO3_Nj_DrawMotion_8038AFF0, object, motionRec);
                }
            }
        }
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        goto done;
    }

    /* billboard quad: build the vertex / strip descriptor on the stack and draw it as a triangle strip */
    if (guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance) == 1) goto done;
    for (u32 k = 0; k < 12; k++) g_w32(ctx, sp + SBSTK_POSITIONS + k * 4, g_u32(ctx, SINBOARD_QUAD_POSITIONS + k * 4));   /* lis -0x7fbd; addi -0x2f0c */
    {
        const u32 w0 = g_u32(ctx, SINBOARD_QUAD_WORDS), w1 = g_u32(ctx, SINBOARD_QUAD_WORDS + 4), w2 = g_u32(ctx, SINBOARD_QUAD_WORDS + 8), w3 = g_u32(ctx, SINBOARD_QUAD_WORDS + 12);   /* lis -0x7fbd; addi -0x2edc */
        g_w32(ctx, sp + SBSTK_WORDS, w0); g_w32(ctx, sp + SBSTK_WORDS + 4, w1); g_w32(ctx, sp + SBSTK_WORDS + 8, w2); g_w32(ctx, sp + SBSTK_WORDS + 12, w3);
        g_w16(ctx, sp + SBSTK_ATTR, 0); g_w16(ctx, sp + SBSTK_ATTR + 2, 0); g_w16(ctx, sp + SBSTK_ATTR + 4, 0);
        g_w16(ctx, sp + SBSTK_ATTR + 6, 0xFF); g_w16(ctx, sp + SBSTK_ATTR + 8, 0xFF); g_w16(ctx, sp + SBSTK_ATTR + 10, 0xFF); g_w16(ctx, sp + SBSTK_ATTR + 12, 0xFF);
        g_w16(ctx, sp + SBSTK_ATTR + 14, 0);
        g_w32(ctx, sp + SBSTK_STRIP, sp + SBSTK_POSITIONS); g_w32(ctx, sp + SBSTK_STRIP + 4, sp + SBSTK_WORDS); g_w32(ctx, sp + SBSTK_STRIP + 8, sp + SBSTK_ATTR); g_w32(ctx, sp + SBSTK_STRIP + 12, 4);
        guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584, sp + SBSTK_ATTR, sp + SBSTK_WORDS, sp + SBSTK_POSITIONS, 0xFF, 0, w3, w2, w1);
    }
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, base + SINTEX_TEXLISTS + (u32)tex * 8);
    guest_call(ctx, PSO3_Nj_SetTextureNum_80388E3C, 0);
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    set_fpr(ctx, 1, g_f32(ctx, self + SINBOARD_POS)); set_fpr(ctx, 2, g_f32(ctx, self + SINBOARD_POS + 4)); set_fpr(ctx, 3, g_f32(ctx, self + SINBOARD_POS + 8));
    guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
    guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, g_u32(ctx, self + SINBOARD_ROT_Z));
    guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0, g_u32(ctx, self + SINBOARD_ROT_X));
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + SINBOARD_ROT_Y));
    {
        const u32 vec = SINBOARD_FACING_VEC;   /* lis -0x7fbd; addi -0x2ecc */
        g_w32(ctx, sp + SBSTK_VEC, g_u32(ctx, vec));
        g_w32(ctx, sp + SBSTK_VEC + 4, g_u32(ctx, vec + 4));
        g_w32(ctx, sp + SBSTK_VEC + 8, g_u32(ctx, vec + 8));
        guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, sp + SBSTK_VEC, sp + SBSTK_VEC, g_u32(ctx, vec + 4), g_u32(ctx, vec));
    }
    {
        const double f1 = g_f32(ctx, sp + SBSTK_VEC + 8), f0 = g_f32(ctx, SINBOARD_F32_0_0);
        set_fpr(ctx, 1, f1); set_fpr(ctx, 0, f0);
        if (f1 > f0) {
            const float sx = (float)((double)g_f32(ctx, self + SINBOARD_SCALE) * (double)g_f32(ctx, self + SINBOARD_SCALE2));
            const float sy = (float)((double)g_f32(ctx, self + SINBOARD_SCALE + 4) * (double)g_f32(ctx, self + SINBOARD_SCALE2 + 4));
            const float sz = (float)((double)g_f32(ctx, self + SINBOARD_SCALE + 8) * (double)g_f32(ctx, self + SINBOARD_SCALE2 + 8));
            set_fpr(ctx, 1, sx); set_fpr(ctx, 2, sy); set_fpr(ctx, 3, sz);
        } else {
            set_fpr(ctx, 1, g_f32(ctx, self + SINBOARD_SCALE)); set_fpr(ctx, 2, g_f32(ctx, self + SINBOARD_SCALE + 4)); set_fpr(ctx, 3, g_f32(ctx, self + SINBOARD_SCALE + 8));
        }
        guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);
    }
    guest_call(ctx, PSO3_Gfx_DrawTriStrip, sp + SBSTK_STRIP, 4, 0xE);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
done:
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xA0);
}
