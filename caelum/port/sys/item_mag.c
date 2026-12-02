/* Batch58 readable ports: items, mags, enemies, key cards, memory-card check, card text (temp/audit_1108/b58) (pso_ep3_ports_batch58.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


/* Field offsets shared by the game objects below (all are TObject-derived). */
enum {
    OBJ_VTABLE = 0x18,        /* -> the object's vtable */
    ENEMY_KIND = 0x1C,        /* u16: enemy record kind (0x1000..0x3FFF = has a record flag) */
    ENEMY_RECORD = 0x80,      /* -> record whose flag byte is cleared on destruction */
    EFFARMOR_CHILD = 0x1C,    /* -> UI child object, marked for delete in the dtor */
    EQUIP_SLOT = 0x178,       /* u8: equip slot */
    EQUIP_SLOT_KIND = 0x179,  /* u8: kind mapped from the slot (SetByte179) */
    EQUIP_FFFF = 0x17A,       /* u16: reset to 0xFFFF in the ctor */
    EQUIP_SUBEFFECT = 0x17C,  /* -> TItemSubEffBase object (0x1C bytes) */
    EQUIP_BITS = 0x180,       /* Bits32 object */
    EQUIP_ZERO_184 = 0x184,   /* u32 cleared in the ctor */
    EQUIP_ZERO_188 = 0x188,
    EQUIP_ZERO_18C = 0x18C,
    EQUIP_ZERO_190 = 0x190,
    ITEM_TYPE = 0x0, ITEM_GROUP = 0x1, ITEM_INDEX = 0x2, /* u8 bytes of the item id (type, group, index) */
    BOOST_KIND = 0x0, BOOST_VALUE = 0x2                  /* stat-boost entry: u8 kind, s16 value */
};

/** 800178AC PSO3_TObjEnemyBase_Dtor (22 instructions). Sets vtable, runs TObjMotion dtor, frees the object when delete flag > 0. */
void port_TObjEnemyBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_TOBJENEMYBASE /* lis -0x7fbd; addi 0x4590 */);
        guest_call(ctx, PSO3_TObjMotion_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8004AC4C PSO3_TObjEnemy_Dtor (37 instructions). Destroys enemy: sets vtable, unregisters, clears record flag, base dtor, optional free. */
void port_TObjEnemy_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjEnemy);
        guest_call(ctx, PSO3_TObjEnemy_UnregisterSelf, self);
        if (g_u32(ctx, self + ENEMY_RECORD) != 0) {
            const u32 kind = g_u16(ctx, self + ENEMY_KIND);
            if (kind >= 0x1000 && kind < 0x4000) {
                guest_call(ctx, PSO3_Record_AndFlag2B, self, 0xFFFFFFFDu);
                g_w32(ctx, self + ENEMY_RECORD, 0);
            }
        }
        guest_call(ctx, PSO3_TObjEnemyBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8005F78C PSO3_TItemPmtManager_ResetDropTables (52 instructions). Re-inits 0xD80 drop entries, zeroes u16 table, rebuilds pointer tables. */
void port_TItemPmtManager_ResetDropTables(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 i, off = 0;
    for (i = 0; i != 0xD80; i++) {
        const u32 base = g_u32(ctx, G_SD_DROP_TABLE_5B30);
        ctx->gpr[30] = i;
        ctx->gpr[31] = off;
        if (base != 0) guest_call(ctx, PSO3_TItem_DropInfo_Init, base + off);
        off += 0x24;
    }
    ctx->gpr[30] = 0xD80;
    ctx->gpr[31] = off;
    {
        u32 k;
        for (k = 0; k < 0x12; k++) {
            const u32 tbl = g_u32(ctx, G_DROP_TABLE_U16_ARRAY);
            if (tbl != 0) g_w16(ctx, tbl + k * 2, 0);
        }
    }
    {
        u32 k, off4 = 0;
        for (k = 0; k < 0x12; k++) {
            const u32 a = g_u32(ctx, G_DROP_TABLE_PTRS);
            if (a != 0) {
                const u32 b = g_u32(ctx, G_SD_DROP_TABLE_5B30);
                if (b != 0 && g_u32(ctx, G_DROP_TABLE_AUX_PTRS) != 0) {
                    g_w32(ctx, a + k * 4, b + off4);
                    g_w32(ctx, g_u32(ctx, G_DROP_TABLE_AUX_PTRS) + k * 4, 0);
                }
            }
            off4 += 0x1B00;
        }
        ctx->gpr[3] = 0x12 * 4;
        ctx->gpr[4] = off4;
    }
    guest_call(ctx, PSO3_Global_Clear5b20);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80063434 PSO3_TItemEffArmor_Dtor (25 instructions). Sets vtable, marks child for delete, calls base dtor, frees if flag > 0. */
void port_TItemEffArmor_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemEffArmor);
        guest_call(ctx, PSO3_UIObject_MarkForDeleteIfNotNull, g_u32(ctx, self + EFFARMOR_CHILD));
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TItemEquipBase fields (named in readability round 3). */
enum {
    VT_GET_EQUIP_SLOT = 0x84,   /* item vtable: slot the item sits in (s8) */
};

/** 8006620C PSO3_TItemEquipBase_SetEquipSlot (23 instructions). Stores slot byte, asks vtable[0x84] for a kind, maps it through an s16 table into SetByte179. */
void port_TItemEquipBase_SetEquipSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w8(ctx, self + EQUIP_SLOT, slot);
    u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_GET_EQUIP_SLOT);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    const u32 kind = guest_call(ctx, method, self);
    const u32 idx = (u32)((s32)(s8)kind << 1);
    const s16 mapped = g_s16(ctx, G_ITEM_EQUIP_SLOT_MAP /* lis -0x7fbb; addi 0x868 */ + idx);
    guest_call(ctx, PSO3_TItemEquipBase_SetByte179, self, (u32)(s32)(s8)mapped);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80066B90 PSO3_TItemEquipBase_Dtor (24 instructions). Destructor: sets vtable, removes pending effects, base dtor, optional free. */
void port_TItemEquipBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemEquipBase);
        guest_call(ctx, PSO3_TItemEquipBase_RemovePendingEffects, self);
        guest_call(ctx, PSO3_TItem_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80066BF0 PSO3_TItemEquipBase_Ctor (44 instructions). Constructs equip base item: vtable, bit set, stat blocks, sub-effect object. */
void port_TItemEquipBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TItem_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemEquipBase);
    guest_call(ctx, PSO3_Bits32_Ctor, self + EQUIP_BITS);
    g_w32(ctx, self, g_u32(ctx, G_VTBL_PTR_TITEMEQUIPBASE));
    g_w8(ctx, self + EQUIP_SLOT, 0);
    g_w8(ctx, self + EQUIP_SLOT_KIND, 0);
    guest_call(ctx, PSO3_TItemEquipBase_ClearStatBlocks, self);
    g_w16(ctx, self + EQUIP_FFFF, 0xFFFF);
    guest_call(ctx, PSO3_Bits32_Clear_80019AAC, self + EQUIP_BITS);
    guest_call(ctx, PSO3_TItem_OrFlagsDC, self, 4);
    u32 sub = guest_call(ctx, PSO3_Heap_AllocGame58B0, 0x1C);
    if (sub) sub = guest_call(ctx, PSO3_TItemSubEffBase_Ctor, sub, self);
    g_w32(ctx, self + EQUIP_SUBEFFECT, sub);
    g_w32(ctx, self + EQUIP_ZERO_184, 0);
    g_w32(ctx, self + EQUIP_ZERO_190, 0);
    g_w32(ctx, self + EQUIP_ZERO_188, 0);
    g_w32(ctx, self + EQUIP_ZERO_18C, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TItemEquipBase fields (named in readability round 3). */
enum {
    EQUIP_DELTA_LCK = 0xC,   /* s16 LCK delta in the item's +0x100 stat delta block */
};

/** 80066F68 PSO3_TItemEquipBase_ApplyStatBoost (162 instructions). Looks up the item's stat-boost entry and adds/subtracts it on the stat blocks. */
void port_TItemEquipBase_ApplyStatBoost(CPUState* ctx) {
    const u32 self = ctx->gpr[3], statA = ctx->gpr[5], objB = ctx->gpr[6], blkC = ctx->gpr[7];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = statA;
    ctx->gpr[29] = objB;
    ctx->gpr[30] = blkC;
    /* item type (< 2: weapon/armor classes that carry stat boosts) */
    const u32 type = g_u8(ctx, self + ITEM_TYPE);
    ctx->gpr[3] = type;
    if ((s32)type < 2) {
        /* look up the boost entry for (type, group, index) */
        const u32 boost = guest_call(ctx, PSO3_ItemPMT_GetStatBoost, type, g_u8(ctx, self + ITEM_GROUP), g_u8(ctx, self + ITEM_INDEX));
        ctx->gpr[31] = boost;
        if (boost && statA && objB && blkC) {
            /* boost kind selects the handler: 0..7 add, 8..0xF subtract, 0x10 no-op */
            const u32 kind = g_u8(ctx, boost + BOOST_KIND);
            if (kind <= 0x10) {
                const s32 delta = g_s16(ctx, boost + BOOST_VALUE);
                /* CHECK: jump table at 0x8043E9B8 (lis -0x7fbc; addi -0x1648) read from guest memory; handlers dispatched by target address */
                const u32 target = g_u32(ctx, G_SWITCHDATA_D_E9B8 + kind * 4);
                ctx->gpr[3] = G_SWITCHDATA_D_E9B8;
                switch (target) {
                case 0x80066FF0u:
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt0, statA, (u32)delta);
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt2, statA, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    break;
                case 0x8006700Cu:
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt4, statA, (u32)(s32)(s16)(g_s16(ctx, boost + BOOST_VALUE) * 10));
                    break;
                case 0x80067024u:
                    guest_call(ctx, PSO3_Object_AddHalf0, objB, (u32)delta);
                    break;
                case 0x80067034u:
                    guest_call(ctx, PSO3_Object_Add1c, objB, (u32)delta);
                    break;
                case 0x80067044u: {
                    const s32 v = g_s16(ctx, blkC + 2);
                    ctx->gpr[3] = (u32)v;
                    g_w16(ctx, blkC + 2, (u16)(v + g_s16(ctx, boost + BOOST_VALUE)));
                    break;
                }
                case 0x80067058u: {
                    const s32 v = g_s16(ctx, blkC + 6);
                    ctx->gpr[3] = (u32)v;
                    g_w16(ctx, blkC + 6, (u16)(v + g_s16(ctx, boost + BOOST_VALUE)));
                    break;
                }
                case 0x8006706Cu: {
                    const s32 v = g_s16(ctx, blkC + EQUIP_DELTA_LCK);
                    ctx->gpr[3] = (u32)v;
                    g_w16(ctx, blkC + EQUIP_DELTA_LCK, (u16)(v + g_s16(ctx, boost + BOOST_VALUE)));
                    break;
                }
                case 0x80067080u: {
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt0, statA, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt2, statA, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_AddAt4, statA, (u32)(s32)(s16)(g_s16(ctx, boost + BOOST_VALUE) * 10));
                    guest_call(ctx, PSO3_Object_AddHalf0, objB, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    guest_call(ctx, PSO3_Object_Add1c, objB, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    s32 v = g_s16(ctx, blkC + 2);
                    ctx->gpr[3] = (u32)v;
                    g_w16(ctx, blkC + 2, (u16)(v + g_s16(ctx, boost + BOOST_VALUE)));
                    v = g_s16(ctx, blkC + EQUIP_DELTA_LCK);
                    ctx->gpr[3] = (u32)v;
                    g_w16(ctx, blkC + EQUIP_DELTA_LCK, (u16)(v + g_s16(ctx, boost + BOOST_VALUE)));
                    break;
                }
                case 0x800670E8u:
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_SubAt0, statA, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_SubAt2, statA, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    break;
                case 0x80067104u:
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_SubAt4, statA, (u32)(s32)(s16)(g_s16(ctx, boost + BOOST_VALUE) * 10));
                    break;
                case 0x8006711Cu:
                    guest_call(ctx, PSO3_Object_SubHalf0, objB, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    break;
                case 0x8006712Cu:
                    guest_call(ctx, PSO3_Object_Sub1c, objB, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    break;
                case 0x8006713Cu: {
                    const s32 d = g_s16(ctx, boost + BOOST_VALUE);
                    ctx->gpr[3] = (u32)d;
                    g_w16(ctx, blkC + 2, (u16)(g_s16(ctx, blkC + 2) - d));
                    break;
                }
                case 0x80067150u: {
                    const s32 d = g_s16(ctx, boost + BOOST_VALUE);
                    ctx->gpr[3] = (u32)d;
                    g_w16(ctx, blkC + 6, (u16)(g_s16(ctx, blkC + 6) - d));
                    break;
                }
                case 0x80067164u: {
                    const s32 d = g_s16(ctx, boost + BOOST_VALUE);
                    ctx->gpr[3] = (u32)d;
                    g_w16(ctx, blkC + EQUIP_DELTA_LCK, (u16)(g_s16(ctx, blkC + EQUIP_DELTA_LCK) - d));
                    break;
                }
                case 0x80067178u: {
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_SubAt0, statA, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_SubAt2, statA, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    guest_call(ctx, PSO3_TItemEquipBase_Stat_SubAt4, statA, (u32)(s32)(s16)(g_s16(ctx, boost + BOOST_VALUE) * 10));
                    guest_call(ctx, PSO3_Object_SubHalf0, objB, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    guest_call(ctx, PSO3_Object_Sub1c, objB, (u32)(s32)g_s16(ctx, boost + BOOST_VALUE));
                    s32 d = g_s16(ctx, boost + BOOST_VALUE);
                    ctx->gpr[3] = (u32)d;
                    g_w16(ctx, blkC + 2, (u16)(g_s16(ctx, blkC + 2) - d));
                    d = g_s16(ctx, boost + BOOST_VALUE);
                    ctx->gpr[3] = (u32)d;
                    g_w16(ctx, blkC + EQUIP_DELTA_LCK, (u16)(g_s16(ctx, blkC + EQUIP_DELTA_LCK) - d));
                    break;
                }
                default: /* 0x800671DC: no-op */ break;
                }
            }
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}


/* Field offsets of the item objects, item records and PMT entries used by the functions below. */
enum {
    ITEM_OWNER = 0xF0,            /* -> owner object (the player the item belongs to) */
    ITEMREC_ID = 0xC,             /* u32: item id searched with TItem_FindById */
    ITEMREC_AMOUNT = 0x10,        /* s32: amount (meseta-type records; valid when non-zero) */
    ITEMREC_BYTE4 = 4,            /* u8 copied into TItemObject +0x108 */
    PMTENTRY_MODEL_KIND = 4,      /* s16: floor model kind (0 = none) */
    PMTENTRY_FLAGS = 0x10,        /* u32 flags (bit 0 and bit 7 are tested) */
    PMTENTRY_ARMOR_KIND = 0x1A,   /* u8: 2 = particle armor, <2 = plain armor */
    MAG_STATE = 0x194,            /* u32: low nibble = state, bits 4..7 kept by SetState */
    MAG_STATS = 0x1A0,            /* mag stats block (photon blast slots) */
    MAG_PARTS = 0x1B0,            /* -> 2 part sub-objects (array of pointers) */
    MAG_PART_TABLES = 0x1B8,      /* -> 2 per-part byte tables (array of pointers) */
    MAG_PMT_VALUE = 0x1C0,        /* s32 from PMT mag entry +8 */
    MAG_PMT_BYTE = 0x1C4,         /* u8 from PMT mag entry +0xB */
    MAG_TIMER = 0x1D0,            /* f32 timer (reset by SetState) */
    MAG_TIMER_AUX = 0x1D4,        /* u32 cleared by SetState */
    MAGPMT_VALUE = 8, MAGPMT_BYTE = 0xB, MAGPMT_TRIGGERS_A = 0xC, MAGPMT_TRIGGERS_B = 0x10,
    OWNER_PB_LEVELS = 0x4AC,      /* owner: photon blast level table */
    OWNER_LOAD_FORM = 0x500,      /* owner: sub-object receiving the three entries / load form */
    PARTS_FLASH_FRAMES = 0x1E,    /* timer length for the parts flash */
    TITEMOBJ_PMT_ENTRY = 0x100,   /* -> PMT entry of the record */
    TITEMOBJ_BYTE108 = 0x108,     /* u8 copied from record +4 */
    WEAPON_SPECIAL_BYTE = 0x1DA,  /* u8: low 6 bits = special id */
    WEAPON_STATS = 0x1AC,         /* 3 s16 stat entries */
    WEAPON_INFO = 0x1E4,          /* -> weapon info block */
    WEAPONINFO_FLAGS = 0x27,      /* u8 flags (bit 3 = skip the stat table) */
    STK_SPECIAL_B = 8, STK_SPECIAL_A = 0xA,   /* s16 outputs of ItemPMT_GetSpecial */
    ITEMENTRY_ID = 0x14,          /* u32 id of an equipped-item record */
    ITEMENTRY_SIZE = 0x1C,        /* bytes per equipped-item record */
    VSLOT_DELETE = 8,             /* vtable slot: destructor with delete flag */
    PLYITEM_HALF_1C = 0x1C, PLYITEM_HALF_1E = 0x1E,   /* halfwords zeroed by the ctor */
    PLYITEM_INNER = 0x20,         /* embedded inner object (own vtable at +0x24) */
    PLYITEM_INNER_VTABLE = 0x24,
    PLYITEM_ENTRIES = 0xA8,       /* 9 drop entries of 0x1C bytes */
    MEMCARD_ARG7 = 0x1C, MEMCARD_STATE_ID = 0x20, MEMCARD_FIELD_24 = 0x24,
    MEMCARD_CHECK_RESULT = 0x28,  /* u32 result of CheckMemCard (bit 0 = reset) */
    MEMCARD_FIELD_2C = 0x2C,
    MEMCARD_CHILD = 0x30,         /* -> child object, deleted by the dtor */
    MEMCARD_WINDOW = 0x34,        /* -> window, closed by the dtor */
    MEMCARD_WAIT = 0x38,          /* s32 countdown, clamped at 0 */
    MEMCARD_RETRY_FLAG = 0x3C,    /* u32 set when the check failed */
    MEMCARD_FIELD_40 = 0x40, MEMCARD_FIELD_44 = 0x44,
    MEMCARD_ARG5 = 0x48, MEMCARD_ARG6 = 0x4C,
    MEMCARD_ENTRY_PTMF = 0xC,     /* state table entry: 12-byte pointer-to-member-function at +0xC */
    STK_PTMF = 8, STK_PTMF_W1 = 0xC, STK_PTMF_W2 = 0x10,
    KEYCARD_SLOTS = 0x450,        /* 0x1C2 slots of 8 bytes (64-bit values) */
    KEYCARD_COUNTS = 4,           /* byte counts indexed by key card id, from self + id + 4 */
    CARDTEXT_CHILDREN = 0x1C,     /* 16 child object pointers */
    MAG_OBJECT_SIZE = 0x1E8, ITEMOBJECT_SIZE = 0x10C, PROARMOR_SIZE = 0x1A0, PROARMOR_PARTICLE_SIZE = 0x1AC,
    TYPE01_SIZE = 0x200, MEMCARD_OBJECT_SIZE = 0x250   /* heap allocation sizes */
};
#define KEYCARD_SLOT_COUNT 0x1C2
#define MEMCARD_STATE_TABLE G_MEMCARD_STATE_TABLE   /* state table, 0x18 bytes per state */
#define MEMCARD_STATE_STRIDE 0x18u
#define VTABLE_TItemMagSub G_VTABLE_TITEM_MAG_SUB
#define VTABLE_TItemEquipSub G_VTABLE_TITEM_EQUIP_SUB
#define VTABLE_TItemType01 G_VTABLE_TITEM_TYPE01
#define VTABLE_TPlyItemInnerA G_VTABLE_TPLY_ITEM_INNER_A
#define VTABLE_TPlyItemInnerB G_VTABLE_TPLY_ITEM_INNER_B
#define CARD_REMOVE_KIND_LIST G_CARD_REMOVE_KIND_LIST /* s16 list, ends at first value <= 0 */
#define CARD_GLOBAL_FLAG_LIST G_CARD_GLOBAL_FLAG_LIST /* s16 list, ends at first negative value */
#define MAG_STATE_KEEP_MASK 0x000000F0u
#define MAG_STATE_MASK 0xF
#define CONST_MAG_TIMER_START (GUEST_R2 - 0x7384)  /* f32 30.0 */
#define CONST_F32_ZERO (GUEST_R2 - 0x7394)         /* f32 0.0 */

/** 80067E80 PSO3_ItemRec_IsValid (50 instructions). Item record is valid when no live item has its id and type-specific check passes. */
void port_ItemRec_IsValid(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result;
    ctx->gpr[31] = self;
    /* A live item with this id makes the record invalid. */
    if (guest_call(ctx, PSO3_TItem_FindById, g_u32(ctx, self + ITEMREC_ID)) != 0) {
        result = 0;
    } else {
        /* Otherwise check by record type: 2 always valid, 4 needs an amount, 0/3 need a PMT entry, 1 checks the group. */
        const u32 type = g_u8(ctx, self + ITEM_TYPE);
        if (type == 2) {
            result = 1;
        } else if (type == 4) {
            result = g_s32(ctx, self + ITEMREC_AMOUNT) != 0 ? 1 : 0;
        } else if (type == 0 || type == 3) {   /* type 3 falls through to the PMT entry check (cmpwi 4; bge only above 4) */
            result = guest_call(ctx, PSO3_ItemPMT_GetEntry, self) != 0 ? 1 : 0;
        } else if (type == 1) {
            const u32 sub = g_u8(ctx, self + ITEM_GROUP);
            ctx->gpr[0] = sub;
            result = (sub != 0 || sub < 4) ? 1 : 0;
        } else {
            result = 0;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80069EE4 PSO3_ItemPMT_GetStarValueIfValid (37 instructions). By record type byte: 0/1 star value of PMT entry, 2 constant 12 if byte1>=0x28, 3 constant 12 if entry flag 0x80, else 0. */
void port_ItemPMT_GetStarValueIfValid(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 type = g_u8(ctx, rec + ITEM_TYPE);
    u32 result = 0;
    if (type == 2) {
        if (g_u8(ctx, rec + ITEM_GROUP) >= 0x28) result = 0xC;
    } else if (type < 2) {
        const u32 entry = guest_call(ctx, PSO3_ItemPMT_GetEntry, rec);
        if (entry) result = guest_call(ctx, PSO3_ItemPMT_GetStarValue, g_u32(ctx, entry));
    } else if (type < 4) {
        const u32 entry = guest_call(ctx, PSO3_ItemPMT_GetEntry, rec);
        if (entry && (g_u32(ctx, entry + PMTENTRY_FLAGS) & 0x80)) result = 0xC;
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

/** 8006BE2C PSO3_TItemMag_StartPartsFlash (28 instructions). For each of the 2 sub-objects at +0x1B0: OrFlags64(obj,2) then ItemTimer_New(obj, 0x8006FCE8, 0x1E). */
void port_TItemMag_StartPartsFlash(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    ctx->gpr[30] = PSO3_TItemMagGrowEff_ClearFlags64_Thunk /* lis -0x7ff9; addi -0x318 */;
    /* For both part sub-objects: set flag 2, then start a timer that clears it. */
    for (u32 i = 0; i < 2; i++) {
        const u32 off = MAG_PARTS + i * 4;
        ctx->gpr[28] = i;
        ctx->gpr[31] = i * 4;
        ctx->gpr[29] = off;
        const u32 obj = g_u32(ctx, self + off);
        ctx->gpr[3] = obj;
        if (obj) {
            guest_call(ctx, PSO3_TItemMag_OrFlags64, obj, 2);
            guest_call(ctx, PSO3_TItemTimer_New, g_u32(ctx, self + off), PSO3_TItemMagGrowEff_ClearFlags64_Thunk, PARTS_FLASH_FRAMES);
        }
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8006C168 PSO3_TItemMag_LoadPmtParams (23 instructions). Looks up the Mag PMT entry for the item's byte and copies its fields, then sets trigger tables. */
void port_TItemMag_LoadPmtParams(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* Look up the PMT entry for the mag type byte. */
    u32 idx = guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, self);
    const u32 pmt = guest_call(ctx, PSO3_ItemPMT_GetMag, idx & 0xFF);
    if (pmt) {
        const u32 v = (u32)(s32)g_s16(ctx, pmt + MAGPMT_VALUE);
        g_w32(ctx, self + MAG_PMT_VALUE, v);
        g_w8(ctx, self + MAG_PMT_BYTE, g_u8(ctx, pmt + MAGPMT_BYTE));
        guest_call(ctx, PSO3_TItemMag_SetTriggerTables, self, pmt + MAGPMT_TRIGGERS_A, pmt + MAGPMT_TRIGGERS_B);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006C1C4 PSO3_TItemMag_ApplyPhotonBlastsToOwner (34 instructions). For 3 slots, pushes the photon blast level/id to the owner object. */
void port_TItemMag_ApplyPhotonBlastsToOwner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 i;
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_Object_SetThreeEntries, g_u32(ctx, self + ITEM_OWNER) + OWNER_LOAD_FORM);
    for (i = 0; i != 3; i++) {
        u32 pb;
        ctx->gpr[30] = i;
        pb = guest_call(ctx, PSO3_TItemMag_Stats_GetPhotonBlastInSlot, self + MAG_STATS, i);
        ctx->gpr[31] = pb;
        if ((s32)pb != -1) {
            const u32 lvl = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, self);
            const u32 owner = g_u32(ctx, self + ITEM_OWNER);
            guest_call(ctx, PSO3_TItemMag_OwnerSetPbLevelByte44, owner + OWNER_PB_LEVELS, (u32)(s32)(s16)pb, (u32)(s32)(s8)lvl);
            guest_call(ctx, PSO3_Vehicle_PrintLoadForm, g_u32(ctx, self + ITEM_OWNER) + OWNER_LOAD_FORM, (u32)(s32)(s16)pb);
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8006C61C PSO3_TItemMag_UpdateSubObjectsForState (49 instructions). For each sub-object at +0x1B0, OrFlags64_Thunk2(obj, byte from table at +0x1B8 chosen by the state in +0x194 low nibble). */
void port_TItemMag_UpdateSubObjectsForState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    for (u32 i = 0; i < 2; i++) {
        const u32 off = i * 4;
        const u32 slot = self + off;
        ctx->gpr[30] = i;
        ctx->gpr[31] = off;
        const u32 obj = g_u32(ctx, slot + MAG_PARTS);
        ctx->gpr[3] = obj;
        if (!obj) continue;
        const u32 state = g_u32(ctx, self + MAG_STATE) & MAG_STATE_MASK;
        const s32 st = (s16)state;
        if (state > 0 && st < 6) {
            const u32 tbl = g_u32(ctx, slot + MAG_PART_TABLES);
            const s32 b = (s8)g_u8(ctx, tbl + (u32)(st - 1));
            guest_call(ctx, PSO3_TItemMag_OrFlags64_Thunk2, obj, (u32)b);
        } else if (st >= 6 && st < 8) {
            const u32 tbl = g_u32(ctx, slot + MAG_PART_TABLES);
            const s32 b = (s8)g_u8(ctx, tbl + 5);
            guest_call(ctx, PSO3_TItemMag_OrFlags64_Thunk2, obj, (u32)b);
        } else if (st == 8) {
            const u32 tbl = g_u32(ctx, slot + MAG_PART_TABLES);
            const s32 b = (s8)g_u8(ctx, tbl + 3);
            guest_call(ctx, PSO3_TItemMag_OrFlags64_Thunk2, obj, (u32)b);
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8006E230 PSO3_TItemMag_SetState (27 instructions). Consumes full PB gauge, replaces state bits (mask 0xF0), resets timer, updates sub-objects. */
void port_TItemMag_SetState(CPUState* ctx) {
    const u32 self = ctx->gpr[3], state = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = state;
    guest_call(ctx, PSO3_TItemMag_PbGauge_ConsumeIfFull, self, state);
    {
        /* Keep only the high state bits, merge in the new state, restart the timer at 30.0. */
        const float f0 = g_f32(ctx, CONST_MAG_TIMER_START);
        u32 v = g_u32(ctx, self + MAG_STATE);
        v &= MAG_STATE_KEEP_MASK;
        g_w32(ctx, self + MAG_STATE, v);
        v = g_u32(ctx, self + MAG_STATE);
        g_w32(ctx, self + MAG_STATE, v | state);
        set_fpr(ctx, 0, f0);
        write_f32(ctx, self + MAG_TIMER, f0);
        g_w32(ctx, self + MAG_TIMER_AUX, 0);
    }
    /* Refresh the part sub-objects for the new state and make them visible. */
    guest_call(ctx, PSO3_TItemMag_UpdateSubObjectsForState, self);
    guest_call(ctx, PSO3_TItemMag_SetSubObjectsVisible, self, 1);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006E29C PSO3_TItemMag_Activate (30 instructions). arg==1 -> SetState; else if in state 10, timer ok and owner HP condition holds, send use packet. */
void port_TItemMag_Activate(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    ctx->gpr[30] = self;
    if ((s32)arg == 1) {
        guest_call(ctx, PSO3_TItemMag_SetState, self, arg);
    } else if (guest_call(ctx, PSO3_TItemMag_IsState10, self, arg) != 0) {
        const float f1 = g_f32(ctx, CONST_F32_ZERO);
        const float f0 = g_f32(ctx, self + MAG_TIMER);
        set_fpr(ctx, 1, f1);
        set_fpr(ctx, 0, f0);
        if (!(f1 < f0)) { /* fcmpo f1,f0; blt skips */
            if (guest_call(ctx, PSO3_TItemMag_OwnerHpCondition, self, arg) != 0)
                guest_call(ctx, PSO3_TItem_SendUsePacket, self, arg);
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006EE90 PSO3_TItemMag_Dtor (22 instructions). Sets vtable, calls EquipBase dtor, frees if flag > 0. */
void port_TItemMag_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemMag);
        guest_call(ctx, PSO3_TItemEquipBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006EFC8 PSO3_TItemMag_Create (22 instructions). Allocates 0x1E8 bytes and constructs a mag; returns 0 if arg null or alloc fails. */
void port_TItemMag_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (arg != 0) {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, MAG_OBJECT_SIZE);
        if (obj != 0) obj = guest_call(ctx, PSO3_TItemMag_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
        ctx->gpr[3] = obj;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80070AD8 PSO3_TItemMagSub_DestroyBase (22 instructions). Destructor: set vtable, run TObject dtor, free when delete flag > 0, return self. */
void port_TItemMagSub_DestroyBase(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    /* Destructor: set this class's vtable, run the base dtor, free when the delete flag is positive. */
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemMagSub /* lis -0x7fbc; addi -0x1310 */);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_TempHeap_FreeTo, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80071040 PSO3_TItemObject_Dtor (26 instructions). Destructor: sets vtable, TItem dtor, optional free. */
void port_TItemObject_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemObject);
        guest_call(ctx, PSO3_TItem_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007166C PSO3_TItemObject_Ctor (47 instructions). Base ctor, vtable, PMT entry from record, flags and floor model kind from entry. */
void port_TItemObject_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], rec = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = rec;
    /* Base ctor first, then this class's vtable and PMT entry. */
    guest_call(ctx, PSO3_TItem_Ctor, self, arg4, rec);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemObject);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TITEMOBJECT));
    const u32 entry = guest_call(ctx, PSO3_ItemPMT_GetEntry, rec);
    g_w32(ctx, self + TITEMOBJ_PMT_ENTRY, entry);
    g_w8(ctx, self + TITEMOBJ_BYTE108, g_u8(ctx, rec + ITEMREC_BYTE4));
    const u32 byte5 = guest_call(ctx, PSO3_Record_GetByte5, rec);
    guest_call(ctx, PSO3_TItemObject_SetObfuscatedField104, self, byte5);
    const u32 e2 = g_u32(ctx, self + TITEMOBJ_PMT_ENTRY);
    if (g_u32(ctx, e2 + PMTENTRY_FLAGS) & 1) guest_call(ctx, PSO3_TItem_OrFlagsDC, self, 0x10);
    else guest_call(ctx, PSO3_TItem_ClearFlagsDC, self, 0x10);
    const s16 kind = g_s16(ctx, g_u32(ctx, self + TITEMOBJ_PMT_ENTRY) + PMTENTRY_MODEL_KIND);
    ctx->gpr[3] = (u32)(s32)kind;
    if (kind != 0) guest_call(ctx, PSO3_TItem_SetFloorModelKind, self, ((u32)(s32)kind + 4) & 0xFF);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800718DC PSO3_TItemObject_CreateHeapA (22 instructions). If arg non-null: alloc 0x10C bytes and construct via CreateThunkA(obj, [r13-0x5054], arg); returns obj or 0. */
void port_TItemObject_CreateHeapA(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (arg) {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, ITEMOBJECT_SIZE);
        if (obj) obj = guest_call(ctx, PSO3_TItemObject_CreateThunkA, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
        ctx->gpr[3] = obj;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80072594 PSO3_TItemObject_CreateHeapJ (22 instructions). If arg non-null: alloc 0x10C bytes and construct via CreateThunkJ; returns object or 0. */
void port_TItemObject_CreateHeapJ(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (arg) {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, ITEMOBJECT_SIZE);
        if (obj) obj = guest_call(ctx, PSO3_TItemObject_CreateThunkJ, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
        ctx->gpr[3] = obj;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800729B4 PSO3_TItemProArmor_Dtor (22 instructions). Sets vtable, base dtor, optional free; returns this. */
void port_TItemProArmor_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemProArmor);
        guest_call(ctx, PSO3_TItemEquipBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80072F40 PSO3_TItemProArmor_Create (42 instructions). Allocates and constructs a ProArmor (or Particle variant) item for the given record, or 0. */
void port_TItemProArmor_Create(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 result = 0;
    ctx->gpr[31] = rec;
    if (rec) {
        const u32 entry = guest_call(ctx, PSO3_ItemPMT_GetEntry, rec);
        /* Armor kind 2 builds the particle variant, kind 0/1 the plain one. */
    const u32 kind = g_u8(ctx, entry + PMTENTRY_ARMOR_KIND);
        if (kind == 2) {
            u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, PROARMOR_PARTICLE_SIZE);
            if (obj) obj = guest_call(ctx, PSO3_TItemProArmorParticle_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), rec);
            result = obj;
        } else if (kind < 2) {
            u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, PROARMOR_SIZE);
            if (obj) obj = guest_call(ctx, PSO3_TItemProArmor_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), rec);
            result = obj;
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80078E68 PSO3_TItem_OrFlags1C0_Thunk (20 instructions). Calls virtual +0x80 on self; OrFlags1C0(self, bit0 ? 0x20000 : 0x10000). */
void port_TItem_OrFlags1C0_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + 0x80);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    const u32 r = guest_call(ctx, method, self);
    const u32 mask = (r & 1) ? 0x20000u : 0x10000u;
    guest_call(ctx, PSO3_TItem_OrFlags1C0, self, mask);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800793A8 PSO3_ItemPMT_GetSpecial_Thunk (26 instructions). Looks up special (two halves) for item byte&0x3F, sets them on child object, then calls child vtable[0x124]. */
void port_ItemPMT_GetSpecial_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ItemPMT_GetSpecial, g_u8(ctx, self + WEAPON_SPECIAL_BYTE) & 0x3F, sp + STK_SPECIAL_A, sp + STK_SPECIAL_B);
    guest_call(ctx, PSO3_Object_SetHalf116, g_u32(ctx, self + ITEM_OWNER), (u32)(s32)g_s16(ctx, sp + STK_SPECIAL_A));
    guest_call(ctx, PSO3_Object_SetHalf118, g_u32(ctx, self + ITEM_OWNER), (u32)(s32)g_s16(ctx, sp + STK_SPECIAL_B));
    const u32 obj = g_u32(ctx, self + ITEM_OWNER);
    const u32 method = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + 0x124);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, obj);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8007B358 PSO3_TItemWeaponBase_ApplyOwnerWeaponStats (26 instructions). Calls the PMT special thunk, then (unless flag 8 set) processes 3 table entries. */
void port_TItemWeaponBase_ApplyOwnerWeaponStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ItemPMT_GetSpecial_Thunk, self);
    const u32 info = g_u32(ctx, self + WEAPON_INFO);
    ctx->gpr[3] = info;
    if (!(g_u8(ctx, info + WEAPONINFO_FLAGS) & 0x8)) {
        u32 i = 0, off = 0;
        ctx->gpr[30] = 0;
        ctx->gpr[31] = 0;
        do {
            guest_call(ctx, PSO3_Table_Process3, g_u32(ctx, self + ITEM_OWNER), i, self + off + WEAPON_STATS);
            i++;
            off += 2;
            ctx->gpr[30] = i;
            ctx->gpr[31] = off;
        } while (i != 3);
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8007BAAC PSO3_TItemEquipSub_Dtor (22 instructions). Destructor: set vtable, run EquipBase dtor, free when delete flag > 0, return self. */
void port_TItemEquipSub_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemEquipSub /* lis -0x7fbc; addi -0x220 */);
        guest_call(ctx, PSO3_TItemEquipBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8007BDD4 PSO3_Item_GetClassFactory_Thunk (19 instructions). If self non-null: get factory function from GetClassFactory(self) and call it with self; else 0. */
void port_Item_GetClassFactory_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (self) {
        const u32 method = guest_call(ctx, PSO3_Item_GetClassFactory, self);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self);
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800877CC PSO3_TItemType01_Dtor (22 instructions). Destructor: sets vtable, TItemEquipSub dtor, optional free. */
void port_TItemType01_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemType01 /* lis -0x7fbc; addi 0x4e48 */);
        guest_call(ctx, PSO3_TItemEquipSub_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap58B0_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80087824 PSO3_TItemType01_Ctor (22 instructions). Base ctor, set vtable 0x80444E48, and if byte arg5[2] >= 5 call SetHalf1d4(self, -1). Returns self. */
void port_TItemType01_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TItemEquipSub_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemType01 /* lis -0x7fbc; addi 0x4e48 */);
    if (g_u8(ctx, arg5 + ITEM_INDEX) >= 5) guest_call(ctx, PSO3_Object_SetHalf1d4, self, 0xFFFFFFFFu);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8008787C PSO3_TItemType01_New (22 instructions). If arg non-null: alloc 0x200 bytes and construct via TItemType01_Ctor; returns object or 0. */
void port_TItemType01_New(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    if (arg) {
        u32 obj = guest_call(ctx, PSO3_Heap58B0_Alloc, TYPE01_SIZE);
        if (obj) obj = guest_call(ctx, PSO3_TItemType01_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
        ctx->gpr[3] = obj;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800D53C4 PSO3_TObjPlayer_AssignNewItemIds (23 instructions). Gives each of count 0x1C-byte entries a fresh id from the stats counter (stored at +0x14). */
void port_TObjPlayer_AssignNewItemIds(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 entry = ctx->gpr[4];
    const u32 count = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = entry;
    ctx->gpr[29] = count;
    if (entry != 0) {
        u32 i = 0;
        const u32 counter = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
        ctx->gpr[30] = counter;
        ctx->gpr[31] = 0;
        while ((s32)i < (s32)count) {
            const u32 id = guest_call(ctx, PSO3_Stats_IncrementCounter, counter);
            g_w32(ctx, entry + ITEMENTRY_ID, id);
            entry += ITEMENTRY_SIZE;
            i++;
            ctx->gpr[28] = entry;
            ctx->gpr[31] = i;
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800D54F8 PSO3_TObjPlayer_RestoreEquippedItems (33 instructions). Restores `count` 0x1C-byte equipped item records, syncing controller value around it. */
void port_TObjPlayer_RestoreEquippedItems(CPUState* ctx) {
    const u32 self = ctx->gpr[3], items = ctx->gpr[4], count = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 cur = items;
    ctx->gpr[29] = items;
    ctx->gpr[28] = self;
    ctx->gpr[30] = count;
    if (items) {
        u32 v = guest_call(ctx, PSO3_TObjPlayer_ReturnZero_b, self);
        guest_call(ctx, PSO3_TObjPlayer_Controller_SetValueAndSync, self, (u32)(s32)(s16)v);
        for (s32 i = 0; i < (s32)count; i++) {
            ctx->gpr[31] = (u32)i;
            ctx->gpr[29] = cur;
            guest_call(ctx, PSO3_TObjPlayer_RestoreEquippedItem, self, cur);
            cur += ITEMENTRY_SIZE;
            ctx->gpr[29] = cur;
            ctx->gpr[31] = (u32)(i + 1);
        }
        if (guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList) == 0) {
            v = guest_call(ctx, PSO3_TObjPlayer_ReturnZero_b);
            guest_call(ctx, PSO3_TObjPlayer_Controller_SetValueAndSync, self, (u32)(s32)(s16)v);
        }
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800EB49C PSO3_TPlyItem_Dtor (26 instructions). Sets vtable, runs TPlyItem_Dtor2(self+0x20,-1), TObject_Dtor(self,0), frees when delete flag > 0. Returns self. */
void port_TPlyItem_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TPlyItem);
        guest_call(ctx, PSO3_TPlyItem_Dtor2, self + PLYITEM_INNER, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EB504 PSO3_TPlyItem_Dtor2 (22 instructions). Sets vtable, runs Dtor1, optional SysFree; returns this. */
void port_TPlyItem_Dtor2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + PLYITEM_INNER_VTABLE, VTABLE_TPlyItemInnerA /* lis -0x7fbb; addi 0x1004 */);
        guest_call(ctx, PSO3_TPlyItem_Dtor1, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EB55C PSO3_TPlyItem_Dtor1 (22 instructions). Destructor: sets vtable at +0x24, base dtor, optional SysFree. */
void port_TPlyItem_Dtor1(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + PLYITEM_INNER_VTABLE, VTABLE_TPlyItemInnerB /* lis -0x7fbb; addi 0xff8 */);
        guest_call(ctx, PSO3_TPlyItem_DtorBase, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EB5FC PSO3_TPlyItem_Ctor (22 instructions). Constructs TPlyItem: TObject ctor, vtable, inner ctor at +0x20, zero halfwords. */
void port_TPlyItem_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TPlyItem);
    guest_call(ctx, PSO3_TPlyItem_CtorInner, self + PLYITEM_INNER);
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TPLYITEM));
    g_w16(ctx, self + PLYITEM_HALF_1C, 0);
    g_w16(ctx, self + PLYITEM_HALF_1E, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EB654 PSO3_TPlyItem_CtorInner (22 instructions). Constructs base array thunk, sets vtable at +0x24, constructs 9 elements of 0x1C bytes at +0xA8. */
void port_TPlyItem_CtorInner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ConstructArray_Thunk19, self);
    g_w32(ctx, self + PLYITEM_INNER_VTABLE, VTABLE_TPlyItemInnerA /* lis -0x7fbb; addi 0x1004 */);
    guest_call(ctx, SDK___construct_array, self + PLYITEM_ENTRIES, PSO3_TObjPlayer_DropEntry_CtorRet /* lis -0x7ff3; addi 0x5c08 */, 0, 0x1C, 9);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BFB88 PSO3_TCheckMemoryCard_Init (25 instructions). Zeroes fields, stores CheckMemCard result at +0x28, sets state 0. */
void port_TCheckMemoryCard_Init(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[0] = 0;
    g_w32(ctx, self + MEMCARD_CHILD, 0);
    g_w32(ctx, self + MEMCARD_WINDOW, 0);
    g_w32(ctx, self + MEMCARD_WAIT, 0);
    g_w32(ctx, self + MEMCARD_FIELD_2C, 0);
    g_w32(ctx, self + MEMCARD_FIELD_24, 0);
    g_w32(ctx, self + MEMCARD_CHECK_RESULT, guest_call(ctx, PSO3_TCheckMemoryCard_CheckMemCard, self));
    g_w32(ctx, self + MEMCARD_RETRY_FLAG, 0);
    g_w32(ctx, self + MEMCARD_FIELD_40, 0);
    g_w32(ctx, self + MEMCARD_FIELD_44, 0);
    guest_call(ctx, PSO3_TCheckMemoryCard_SetState, self, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BFBEC PSO3_TCheckMemoryCard_CheckAndSetState (27 instructions). Clears +0x3C; if +0x38 <= 0 runs the memcard check and sets state 1 or flags +0x3C. */
void port_TCheckMemoryCard_CheckAndSetState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[4] = 0;
    g_w32(ctx, self + MEMCARD_RETRY_FLAG, 0);
    ctx->gpr[0] = g_u32(ctx, self + MEMCARD_WAIT);
    if (g_s32(ctx, self + MEMCARD_WAIT) <= 0) {
        g_w32(ctx, self + MEMCARD_FIELD_2C, 0);
        g_w32(ctx, self + MEMCARD_CHECK_RESULT, guest_call(ctx, PSO3_TCheckMemoryCard_CheckMemCard, self, 0));
        if (g_s32(ctx, self + MEMCARD_CHECK_RESULT) != 0) {
            guest_call(ctx, PSO3_TCheckMemoryCard_SetState, self, 1);
        } else {
            g_w32(ctx, self + MEMCARD_RETRY_FLAG, 1);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801BFF14 PSO3_TCheckMemoryCard_Update (47 instructions). Clears +0x3C, runs CheckMemCard into +0x28, resets state if bit 0, calls the PTMF from the state table (24-byte entries) and decrements +0x38 clamped at 0. */
void port_TCheckMemoryCard_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    g_w32(ctx, self + MEMCARD_RETRY_FLAG, 0);
    g_w32(ctx, self + MEMCARD_CHECK_RESULT, guest_call(ctx, PSO3_TCheckMemoryCard_CheckMemCard, self));
    if (g_u32(ctx, self + MEMCARD_CHECK_RESULT) & 1) guest_call(ctx, PSO3_TCheckMemoryCard_SetState, self, 0);
    const u32 ent = MEMCARD_STATE_TABLE /* lis -0x7fb9; addi -0x5bd0 */ + g_u32(ctx, self + MEMCARD_STATE_ID) * MEMCARD_STATE_STRIDE;
    const u32 w0 = g_u32(ctx, ent + MEMCARD_ENTRY_PTMF), w1 = g_u32(ctx, ent + MEMCARD_ENTRY_PTMF + 4), w2 = g_u32(ctx, ent + MEMCARD_ENTRY_PTMF + 8);
    g_w32(ctx, sp + STK_PTMF, w0);
    g_w32(ctx, sp + STK_PTMF_W1, w1);
    g_w32(ctx, sp + STK_PTMF_W2, w2);
    if (guest_call(ctx, SDK___ptmf_test, sp + 8)) {
        ctx->gpr[12] = sp + 8;
        /* CHECK: __ptmf_scall (0x803406B0) takes ptmf pointer in r12; set gpr[12] before guest_call, assumed preserved */
        guest_call(ctx, SDK___ptmf_scall, self);
    }
    g_w32(ctx, self + MEMCARD_WAIT, g_u32(ctx, self + MEMCARD_WAIT) - 1);
    if ((s32)g_u32(ctx, self + MEMCARD_WAIT) < 0) g_w32(ctx, self + MEMCARD_WAIT, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801BFFD0 PSO3_TCheckMemoryCard_Dtor (40 instructions). Sets vtable, deletes child at +0x30 via virtual +8(1), closes window at +0x34, TObject_Dtor, free if flag > 0. Returns self. */
void port_TCheckMemoryCard_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCheckMemoryCard);
        u32 child = g_u32(ctx, self + MEMCARD_CHILD);
        if (child) {
            u32 method = g_u32(ctx, g_u32(ctx, child + 0x18) + 8);
            ctx->gpr[12] = method;
            ctx->ctr = method;
            guest_call(ctx, method, child, 1);
            g_w32(ctx, self + MEMCARD_CHILD, 0);
        }
        u32 win = g_u32(ctx, self + MEMCARD_WINDOW);
        if (win) {
            guest_call(ctx, PSO3_Window_Close, win);
            g_w32(ctx, self + MEMCARD_WINDOW, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801C0070 PSO3_TCheckMemoryCard_Ctor (25 instructions). Constructs TCheckMemoryCard: TObject ctor, vtable, stores args, runs Init, returns self. */
void port_TCheckMemoryCard_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = arg5;
    ctx->gpr[30] = arg6;
    ctx->gpr[31] = arg7;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCheckMemoryCard);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TCHECKMEMORYCARD));
    g_w32(ctx, self + MEMCARD_ARG5, arg5);
    g_w32(ctx, self + MEMCARD_ARG7, arg7);
    g_w32(ctx, self + MEMCARD_ARG6, arg6);
    guest_call(ctx, PSO3_TCheckMemoryCard_Init, self);
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801C00D4 PSO3_TCheckMemoryCard_CreateWithAlloc (23 instructions). Allocates 0x250 bytes and constructs a TCheckMemoryCard in it (delete flag 1), or returns 0. */
void port_TCheckMemoryCard_CreateWithAlloc(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a3;
    ctx->gpr[30] = a4;
    ctx->gpr[31] = a5;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, MEMCARD_OBJECT_SIZE);
    if (obj) obj = guest_call(ctx, PSO3_TCheckMemoryCard_Ctor, obj, a3, a4, a5, 1);
    ctx->gpr[3] = obj;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802A1B24 PSO3_KeyCard_Insert (45 instructions). If not empty, picks a 64-bit value (r3 lo / r4 hi) via Rand_SelectValueAlt and stores it in the first zero 8-byte slot at +0x450 (0x1C2 slots). Returns 1 on insert, else 0. */
void port_KeyCard_Insert(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    u32 result = 0;
    if (guest_call(ctx, PSO3_KeyCard_IsEmpty, self, arg4) != 0) {
        const u32 lo = guest_call(ctx, PSO3_Rand_SelectValueAlt, self, arg4);
        const u32 hi = ctx->gpr[4];
        if ((hi | lo) != 0) {
            u32 off = 0;
            for (u32 n = 0; n < KEYCARD_SLOT_COUNT; n++, off += 8) {
                const u32 a = g_u32(ctx, self + off + KEYCARD_SLOTS);
                const u32 b = g_u32(ctx, self + off + KEYCARD_SLOTS + 4);
                if ((a | b) == 0) {
                    g_w32(ctx, self + off + KEYCARD_SLOTS + 4, hi);
                    g_w32(ctx, self + off + KEYCARD_SLOTS, lo);
                    result = 1;
                    break;
                }
            }
        }
    }
    ctx->gpr[3] = result;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802A1BD8 PSO3_KeyCard_Recount (36 instructions). If id is a key card, counts 0x1C2 graph entries whose GraphStep result equals id and stores the count byte at self+id+4. */
void port_KeyCard_Recount(CPUState* ctx) {
    const u32 self = ctx->gpr[3], id = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = id;
    ctx->gpr[26] = self;
    if (guest_call(ctx, PSO3_IsKeyCard, id) != 0) {
        u32 count = 0;
        u32 off = 0;
        s32 i;
        ctx->gpr[30] = (u32)(s32)(s16)id;
        for (i = 0; i < KEYCARD_SLOT_COUNT; i++, off += 8) {
            ctx->gpr[29] = count;
            ctx->gpr[28] = (u32)i;
            ctx->gpr[31] = off;
            const u32 p = self + off + KEYCARD_SLOTS;
            const u32 r = guest_call(ctx, PSO3_KeyCard_GraphStep, self, id, g_u32(ctx, p), g_u32(ctx, p + 4));
            if ((s16)r == (s16)id) count++;
        }
        ctx->gpr[3] = self + (u32)(s32)(s16)id;
        g_w8(ctx, ctx->gpr[3] + KEYCARD_COUNTS, count);
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802CB26C PSO3_Card_RemoveOrReturnByKind_Thunk (29 instructions). Removes cards for each positive s16 in a list at 0x8042206C, then assigns flags for each non-negative s16 in a list at 0x80422074. */
void port_Card_RemoveOrReturnByKind_Thunk(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p = CARD_REMOVE_KIND_LIST; /* lis -0x7fbe; addi 0x206c */
    ctx->gpr[31] = p;
    for (;;) {
        const s32 v = g_s16(ctx, p);
        ctx->gpr[3] = (u32)v;
        if (!(v > 0)) break;
        guest_call(ctx, PSO3_Card_RemoveOrReturnByKind, (u32)v, 0, 1);
        p += 2;
        ctx->gpr[31] = p;
    }
    p = CARD_GLOBAL_FLAG_LIST; /* lis -0x7fbe; addi 0x2074 */
    ctx->gpr[31] = p;
    for (;;) {
        const s32 v = g_s16(ctx, p);
        ctx->gpr[3] = (u32)v;
        if (!(v >= 0)) break;
        guest_call(ctx, PSO3_GlobalFlag_Assign_Thunk5, (u32)v, 1);
        p += 2;
        ctx->gpr[31] = p;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802E6FC0 PSO3_TCardTextMan_Dtor (44 instructions). Sets vtable, clears global singleton, deletes 16 child objects via vtable slot 2, base dtor, optional free. */
void port_TCardTextMan_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    ctx->gpr[29] = flags;
    if (self != 0) {
        u32 i;
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardTextMan);
        if (g_u32(ctx, G_CARD_TEXT_MAN) == self) g_w32(ctx, G_CARD_TEXT_MAN, 0);
        for (i = 0; i < 0x10; i++) {
            const u32 child = g_u32(ctx, self + CARDTEXT_CHILDREN + i * 4);
            ctx->gpr[30] = i;
            ctx->gpr[31] = i * 4;
            if (child != 0) {
                const u32 vt = g_u32(ctx, child + OBJ_VTABLE);
                const u32 method = g_u32(ctx, vt + VSLOT_DELETE);
                ctx->gpr[12] = method;
                ctx->ctr = method;
                guest_call(ctx, method, child, 1);
            }
        }
        ctx->gpr[30] = 0x10;
        ctx->gpr[31] = 0x40;
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}
