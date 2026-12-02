/* Batch99 readable ports: 2026-11-10 recordings audit (loading, end of the list, first larger Modkit-useful functions) (pso_ep3_ports_batch99.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }


enum {
    /* Flatten walker object */
    FLATTEN_INDEX = 0x88,   /* running node index, compared with the cursor entry */
    FLATTEN_CURSOR = 0x8C,  /* pointer into the list of wanted node ids (stops at a negative id) */
    FLATTEN_OUT_PTR = 0x90, /* output pointer: next 3-float position slot */
    /* Item tree node */
    ITEMNODE_POS = 0x14,    /* 3-float position (+0x14/+0x18/+0x1C) */
    ITEMNODE_CHILD = 0x2C,  /* first child */
    ITEMNODE_SIBLING = 0x30 /* next sibling */
};

/** 8005A3B4 PSO3_ItemNode_Flatten (51 instructions). Walks a sibling/child item tree and copies the 3-float position of each node whose id matches the cursor into an output array. */
void port_ItemNode_Flatten(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 node = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 r3;
    ctx->gpr[30] = self;
    ctx->gpr[31] = node;
    for (;;) {
        r3 = g_u32(ctx, g_u32(ctx, self + FLATTEN_CURSOR));
        if ((s32)r3 < 0) break;
        if ((s32)r3 == g_s32(ctx, self + FLATTEN_INDEX)) {
            g_w32(ctx, node, g_u32(ctx, node) & ~2u);
            g_w32(ctx, g_u32(ctx, self + FLATTEN_OUT_PTR) + 0, g_u32(ctx, node + ITEMNODE_POS));
            g_w32(ctx, g_u32(ctx, self + FLATTEN_OUT_PTR) + 4, g_u32(ctx, node + ITEMNODE_POS + 4));
            g_w32(ctx, g_u32(ctx, self + FLATTEN_OUT_PTR) + 8, g_u32(ctx, node + ITEMNODE_POS + 8));
            g_w32(ctx, self + FLATTEN_OUT_PTR, g_u32(ctx, self + FLATTEN_OUT_PTR) + 0xC);
            g_w32(ctx, self + FLATTEN_CURSOR, g_u32(ctx, self + FLATTEN_CURSOR) + 0x10);
            r3 = g_u32(ctx, self + FLATTEN_CURSOR);
            if ((s32)g_u32(ctx, r3) < 0) break;
        }
        r3 = g_u32(ctx, self + FLATTEN_INDEX);
        g_w32(ctx, self + FLATTEN_INDEX, r3 + 1);
        const u32 child = g_u32(ctx, node + ITEMNODE_CHILD);
        if (child) {
            r3 = guest_call(ctx, PSO3_ItemNode_Flatten, self, child);
            ctx->gpr[30] = self;
            ctx->gpr[31] = node;
        }
        node = g_u32(ctx, node + ITEMNODE_SIBLING);
        ctx->gpr[31] = node;
        if (node == 0) break;
    }
    ctx->gpr[3] = r3;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#include "layout.h"

/* ---- Names shared by the functions below ---- */
enum {
    OBJ_CLASS = 0x00,   /* every game object: pointer to its class descriptor */
    OBJ_VTABLE = 0x18,  /* every game object: pointer to its vtable */
    VT_DELETE = 0x08,   /* vtable slot: destructor, called with delete flag 1 */
    VT_UPDATE = 0x18,   /* vtable slot: per-frame update */
    VT_INIT = 0x1C      /* vtable slot: init method the constructors call with the init record */
};

/* Item globals (small data, r13-relative) */
#define ITEM_MODE_FLAGS G_ITEM_MODE_FLAGS      /* u32 flags of the current mode (bit 0 and bit 1 choose parts of the file name) */
#define ITEM_MODE G_ITEM_MODE            /* u32 current item mode */
#define ITEM_MODE_INDEX G_ITEM_MODE_INDEX      /* s32 offset index of the mode (-1 = none, valid 0..0xA0) */
#define ITEM_FORMAT_SELECT G_NPC_DIFFICULTY   /* u32 index into the 4-entry name table */
#define ITEM_PT_ARG G_ITEM_PT_ARG          /* second argument of File_LoadCached for ItemPT */
#define ITEM_RT_ARG G_ITEM_RT_ARG          /* second argument of File_LoadCached for ItemRT */
#define ITEM_PT_FILE SMALL_DATA(-0x5AE8)         /* -> the loaded ItemPT file */
#define ITEM_RT_FILE SMALL_DATA(-0x5AE4)         /* -> the loaded ItemRT file */
#define ITEM_MODEL G_ITEM_MODEL           /* -> the item bin model */
#define ITEM_LIST_A G_ITEM_LIST_A          /* -> the first item list object */
#define ITEM_LIST_B G_PMT_FX_OWNER          /* -> the second item list object */
#define ITEM_ID_TABLE G_PMT_FX_SLOT_USED        /* -> the id table (12 words, 0 = free) */
#define ITEM_ID_TABLE_AUX G_ITEM_ID_TABLE_AUX    /* u32 cleared next to the id table */
#define ITEM_PMT_ENTRY_BASE G_ITEM_PMT_ENTRY_BASE  /* -> PMT entries of 0x2C bytes, indexed by a signed byte of the item entry */

#define REL_NAME_TABLE G_REL_NAME_TABLE    /* 4 string pointers: the name parts chosen by ITEM_FORMAT_SELECT */
#define REL_NAME_FORMAT G_REL_NAME_FORMAT   /* "%s%s%s%s%1d.rel" */
#define ITEM_PT_GSL G_ITEM_PT_GSL       /* "ItemPT.gsl" */
#define ITEM_PT_NAME G_ITEM_PT_NAME      /* "ItemPT" */
#define ITEM_RT_GSL G_ITEM_RT_GSL       /* "ItemRT.gsl" */
#define ITEM_RT_NAME G_ITEM_RT_NAME      /* "ItemRT" */
#define ITEM_LIST_INIT_PAIR G_ITEM_LIST_INIT_PAIR /* two words copied to the stack, then overwritten by the lists */
#define ITEM_MODEL_NAME G_ITEM_MODEL_NAME   /* name handed to TBinModel_LoadByName */
#define STR_C CONST_POOL_BELOW(0x7470)      /* the string "c" */
#define STR_EMPTY CONST_POOL_BELOW(0x746C)  /* the string "" */
#define STR_L CONST_POOL_BELOW(0x7468)      /* the string "l" */
#define F32_ZERO_72D8 CONST_POOL_BELOW(0x72D8)   /* f32 0.0 */
#define SHOOT_TIMER_STEP CONST_POOL_BELOW(0x72D0) /* f32 1.0: the shot timer drops this much per update */
#define RAYCAST_RAISE CONST_POOL_BELOW(0x6CC0)   /* f32 10.0: the probe point is raised by this much */
#define F32_36_0 CONST_POOL_BELOW(0x6BA8)        /* f32 36.0 */
#define F32_100_0 CONST_POOL_BELOW(0x6BA4)       /* f32 100.0 */
#define F32_6_0 CONST_POOL_BELOW(0x6BA0)         /* f32 6.0 */
#define F32_ZERO_6B9C CONST_POOL_BELOW(0x6B9C)   /* f32 0.0 */
#define F32_ZERO_3E44 G_AIPLAN_F32_ZERO   /* f32 0.0 */
#define F32_1_0_3E30 CONST_POOL_BELOW(0x3E30)    /* f32 1.0 */
#define F32_30200_0 CONST_POOL_BELOW(0x3968)     /* f32 30200.0: window priority */
#define F32_NEG_ZERO CONST_POOL_BELOW(0x3290)    /* f32 -0.0 */
#define F32_ZERO_328C CONST_POOL_BELOW(0x328C)   /* f32 0.0 */
#define F32_70_0 CONST_POOL_BELOW(0x3240)        /* f32 70.0 */
#define F32_1050_0 CONST_POOL_BELOW(0x3238)      /* f32 1050.0 */
#define F32_1100_0 CONST_POOL_BELOW(0x323C)      /* f32 1100.0 */
#define DOUBLE_2_52_HI 0x43300000u               /* high word of the int-to-double trick (2^52 + x) */

enum {
    EQUIP_OWNER = 0xF0,   /* the player object that wears the item */
    VT_58 = 0x58,         /* item vtable slots called with arg 0 */
    VT_5C = 0x5C,
    VT_124 = 0x124        /* owner vtable slot called without extra args */
};

/** 8005BE34 PSO3_TItemEquipBase_ReapplyOwnerStats (47 instructions). Re-applies the owner's HP and stat fields through the item vtable. */
void port_TItemEquipBase_ReapplyOwnerStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* nothing to do while nobody wears the item */
    const u32 owner = g_u32(ctx, self + EQUIP_OWNER);
    ctx->gpr[3] = owner;
    if (owner != 0) {
        /* keep the owner's two s16 fields (+0x32C, +0x32E) across the re-apply */
        ctx->gpr[31] = guest_call(ctx, PSO3_TObjEnemyBase_GetS16_32C, owner);
        ctx->gpr[30] = guest_call(ctx, PSO3_TObj_GetS16_32E, g_u32(ctx, self + EQUIP_OWNER));
        /* item vtable methods 0x5C and 0x58 (arg 0), then the owner's method 0x124: re-apply the item's effects */
        u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_5C);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 0);
        method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_58);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 0);
        const u32 own = g_u32(ctx, self + EQUIP_OWNER);
        method = g_u32(ctx, g_u32(ctx, own + OBJ_VTABLE) + VT_124);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, own);
        /* put the saved values back and clamp them */
        guest_call(ctx, PSO3_TObjPlayer_SetHP, g_u32(ctx, self + EQUIP_OWNER), ctx->gpr[31]);
        guest_call(ctx, PSO3_TItem_SetU16_32E, g_u32(ctx, self + EQUIP_OWNER), ctx->gpr[30]);
        guest_call(ctx, PSO3_TObjEnemyBase_ClampHP, g_u32(ctx, self + EQUIP_OWNER));
        guest_call(ctx, PSO3_ClampField32eToMax2ba, g_u32(ctx, self + EQUIP_OWNER));
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { STK_NAME_PARTS = 8 };   /* 4 name-part pointers copied from REL_NAME_TABLE */

/** 80061220 PSO3_Rel_BuildFilename (39 instructions). Builds a filename with sprintf from a 4-entry format table chosen by flags and a small-data index. */
void port_Rel_BuildFilename(CPUState* ctx) {
    const u32 dest = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 table = REL_NAME_TABLE;
    const u32 fmt = REL_NAME_FORMAT;
    /* copy the 4 name parts to the stack so the format table entry can be picked by index */
    const u32 flags = g_u32(ctx, ITEM_MODE_FLAGS);
    g_w32(ctx, sp + STK_NAME_PARTS, g_u32(ctx, table));
    g_w32(ctx, sp + STK_NAME_PARTS + 4, g_u32(ctx, table + 4));
    g_w32(ctx, sp + STK_NAME_PARTS + 8, g_u32(ctx, table + 8));
    g_w32(ctx, sp + STK_NAME_PARTS + 0xC, g_u32(ctx, table + 0xC));
    /* bit 0 of the mode flags selects "c" and no number, otherwise "" and the mode; bit 1 selects "l" */
    u32 a6, a9;
    if (flags & 1) { a6 = STR_C; a9 = 0; }
    else { a6 = STR_EMPTY; a9 = g_u32(ctx, ITEM_MODE); }
    const u32 a7 = (flags & 2) ? STR_L : STR_EMPTY;
    const u32 a8 = g_u32(ctx, sp + STK_NAME_PARTS + (g_u32(ctx, ITEM_FORMAT_SELECT) << 2));
    /* varargs call: no float arguments */
    ctx->cr &= ~0x02000000u; /* crclr cr1eq */
    guest_call(ctx, SDK_sprintf, dest, fmt, arg4, a6, a7, a8, a9, flags);
    port_frame_leave(ctx, 0x20);
}

enum {
    STK_FILENAME = 8,         /* file name buffer built by Rel_BuildFilename */
    ITEM_INDEX_LAST = 0xA0    /* highest valid ITEM_MODE_INDEX */
};

/** 800619AC PSO3_TItemDisconnectCtrl_LoadItemPTandRT (41 instructions). Loads the item PT and RT files for the current mode when its index is in 0..0xA0. */
void port_TItemDisconnectCtrl_LoadItemPTandRT(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x50);
    /* the mode decides the offset index and the mode flags */
    ctx->gpr[3] = guest_call(ctx, PSO3_TItemDisconnectCtrl_OffsetIndexForMode, g_u32(ctx, ITEM_MODE));
    g_w32(ctx, ITEM_MODE_INDEX, ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, PSO3_TItemDisconnectCtrl_GetModeFlags, ctx->gpr[3]);
    const s32 index = g_s32(ctx, ITEM_MODE_INDEX);
    g_w32(ctx, ITEM_MODE_FLAGS, ctx->gpr[3]);
    /* only a valid index has item files */
    if (index >= 0 && index <= ITEM_INDEX_LAST) {
        /* ItemPT: load the archive, build the .rel name, load it cached and close the dump */
        guest_call(ctx, PSO3_Adx_LoadFileBlocking, ITEM_PT_GSL);
        guest_call(ctx, PSO3_Rel_BuildFilename, sp + STK_FILENAME, ITEM_PT_NAME);
        ctx->gpr[3] = guest_call(ctx, PSO3_File_LoadCached, sp + STK_FILENAME, g_u32(ctx, ITEM_PT_ARG));
        g_w32(ctx, ITEM_PT_FILE, ctx->gpr[3]);
        guest_call(ctx, PSO3_BinModel_CloseOrDump, ctx->gpr[3]);
        /* ItemRT: the same steps */
        guest_call(ctx, PSO3_Adx_LoadFileBlocking, ITEM_RT_GSL);
        guest_call(ctx, PSO3_Rel_BuildFilename, sp + STK_FILENAME, ITEM_RT_NAME);
        ctx->gpr[3] = guest_call(ctx, PSO3_File_LoadCached, sp + STK_FILENAME, g_u32(ctx, ITEM_RT_ARG));
        g_w32(ctx, ITEM_RT_FILE, ctx->gpr[3]);
        guest_call(ctx, PSO3_BinModel_CloseOrDump, ctx->gpr[3]);
    }
    port_frame_leave(ctx, 0x50);
}

enum {
    STK_LISTS = 8,        /* the two list pointers */
    ITEMLIST_FIRST = 0x14, /* list object: first node */
    ITEMLIST_NEXT = 0xC    /* node: next node */
};

/** 8006B73C PSO3_Item_ReleaseById (52 instructions). Looks the id up in two item lists, deletes the matching object through its vtable and clears its slot in the id table. */
void port_Item_ReleaseById(CPUState* ctx) {
    const u32 id = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 src = ITEM_LIST_INIT_PAIR;
    u32 r3 = 0;
    ctx->gpr[27] = id;
    ctx->gpr[30] = sp + STK_LISTS;
    {
        const u32 a = g_u32(ctx, src), b = g_u32(ctx, src + 4);
        const u32 c = g_u32(ctx, ITEM_LIST_A), d = g_u32(ctx, ITEM_LIST_B);
        g_w32(ctx, sp + STK_LISTS, a);
        g_w32(ctx, sp + STK_LISTS + 4, b);
        g_w32(ctx, sp + STK_LISTS, c);
        g_w32(ctx, sp + STK_LISTS + 4, d);
    }
    /* search both lists for the node whose id (Object_Get1c) matches */
    for (u32 i = 0; i != 2; i++) {
        ctx->gpr[29] = i;
        ctx->gpr[31] = i * 4;
        r3 = g_u32(ctx, sp + STK_LISTS + i * 4);
        if (r3 == 0) continue;
        u32 node = g_u32(ctx, r3 + ITEMLIST_FIRST);
        while (node != 0) {
            ctx->gpr[28] = node;
            r3 = guest_call(ctx, PSO3_Object_Get1cE, node);
            if ((s32)id == (s32)r3) {
                /* found: delete it through its vtable and free its id slot */
                /* node != 0 here */
                const u32 method = g_u32(ctx, g_u32(ctx, node + OBJ_VTABLE) + VT_DELETE);
                ctx->gpr[12] = method;
                ctx->ctr = method;
                guest_call(ctx, method, node, 1);
                r3 = g_u32(ctx, ITEM_ID_TABLE);
                g_w32(ctx, r3 + (id << 2), 0);
                ctx->gpr[3] = r3;
                goto done;
            }
            node = g_u32(ctx, node + ITEMLIST_NEXT);
        }
    }
    ctx->gpr[3] = r3;
done:
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

enum { ITEM_ID_SLOTS = 12 };   /* entries of the id table */

/** 8006B994 PSO3_TItemLoad_Init (53 instructions). Allocates the item model/texture caches, the bin model and two objects, and clears a 12-word table. */
void port_TItemLoad_Init(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TItemLoad_AllocModelCache);
    guest_call(ctx, PSO3_TItemLoad_AllocTexCaches);
    /* the item bin model (0x444 bytes) */
    u32 value = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (value != 0) {
        value = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, value, 5, ITEM_MODEL_NAME, 0, 0, 0, 0);
    }
    g_w32(ctx, ITEM_MODEL, value);
    /* first item list object */
    value = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (value != 0) value = guest_call(ctx, PSO3_TObject_Ctor_80134A60, value, 0);
    g_w32(ctx, ITEM_LIST_A, value);
    value = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (value != 0) value = guest_call(ctx, PSO3_TObject_Ctor_80134A60, value, 0);
    g_w32(ctx, ITEM_LIST_B, value);
    /* the id table: 12 words, all cleared */
    const u32 table = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x30);
    g_w32(ctx, ITEM_ID_TABLE, table);
    g_w32(ctx, ITEM_ID_TABLE_AUX, 0);
    if (table != 0) {
        u32 offset = 0;
        for (int i = 0; i < ITEM_ID_SLOTS; i++) {
            g_w32(ctx, g_u32(ctx, ITEM_ID_TABLE) + offset, 0);
            offset += 4;
        }
        ctx->gpr[3] = offset;
    }
    port_frame_leave(ctx, 0x10);
}

enum {
    SHIELD_PMT_ENTRY = 0x194,   /* -> the item's PMT entry */
    SHIELD_PMT_STATS = 0x198,   /* -> the PMT stats row picked by a signed byte of the entry */
    SHIELD_TECH_BOOST = 0x19C,  /* tech boost record from the PMT */
    SHIELD_BYTE_1A0 = 0x1A0,    /* stat bytes 0x1A0..0x1A3 */
    SHIELD_BYTE_1A1 = 0x1A1,
    SHIELD_BYTE_1A2 = 0x1A2,
    SHIELD_BYTE_1A3 = 0x1A3,
    SHIELD_WORD_1A4 = 0x1A4,
    PMTARM_BASE_1 = 0x16,       /* PMT entry of an armor / shield */
    PMTARM_BASE_2 = 0x17,
    PMTARM_FIELD_19 = 0x19,     /* u8 (scaled by 10) */
    VT_4C = 0x4C                /* item vtable slot called with 3 */
};

/* TItemProShield fields (named in readability round 3). */
enum {
    PMTARM_STATS_INDEX = 0xD,   /* s8 index of the stats row (rows of 0x2C) in the PMT armor table */
};

/** 800738D8 PSO3_TItemProShield_Ctor (57 instructions). Constructs a shield item: base ctor, vtable method 0x4C(3), PMT entry/tech boost, stat bytes, equip flags. */
void port_TItemProShield_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* base constructor, then this class's vtable and class descriptor */
    guest_call(ctx, PSO3_TItemEquipBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemProShield); /* lis -0x7fbc; addi -0x768 */
    g_w32(ctx, self + OBJ_CLASS, g_u32(ctx, G_CLASSNAME_TITEMPROSHIELD)); /* class descriptor of TItemProShield */
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_4C);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 3);
    }
    /* PMT data of the item type arg5 */
    g_w32(ctx, self + SHIELD_PMT_ENTRY, guest_call(ctx, PSO3_ItemPMT_GetEntry, arg5));
    {
        const u32 entry = g_u32(ctx, self + SHIELD_PMT_ENTRY);
        const u32 base = g_u32(ctx, ITEM_PMT_ENTRY_BASE);
        const s32 idx = (s8)g_u8(ctx, entry + PMTARM_STATS_INDEX);
        g_w32(ctx, self + SHIELD_PMT_STATS, base + (u32)(idx * 0x2C));
    }
    g_w32(ctx, self + SHIELD_TECH_BOOST, guest_call(ctx, PSO3_ItemPMT_GetTechBoost, g_u8(ctx, g_u32(ctx, self + SHIELD_PMT_ENTRY) + PMTARM_FIELD_19)));
    /* stat bytes copied from the PMT entry and the item id */
    g_w8(ctx, self + SHIELD_BYTE_1A2, g_u8(ctx, g_u32(ctx, self + SHIELD_PMT_ENTRY) + PMTARM_BASE_2));
    g_w8(ctx, self + SHIELD_BYTE_1A3, g_u8(ctx, g_u32(ctx, self + SHIELD_PMT_ENTRY) + PMTARM_BASE_1));
    g_w8(ctx, self + SHIELD_BYTE_1A0, guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk12, arg5));
    g_w8(ctx, self + SHIELD_BYTE_1A1, guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk13, arg5));
    g_w32(ctx, self + SHIELD_WORD_1A4, 0);
    /* equip flags */
    guest_call(ctx, PSO3_TItemEquipBase_SetByte179, self, 0x24);
    guest_call(ctx, PSO3_TItemProShield_ApplyEquipFlags, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    SHOOT_POS = 0x1C,        /* vec3: position of the shot */
    SHOOT_ANGLE_X = 0x28,      /* angle (65536 = full turn) from the direction vector's slope */
    SHOOT_VEL = 0x38,        /* vec3: direction/velocity (x +0x38, y +0x3C, z +0x40) */
    SHOOT_TIMER = 0x34,      /* f32 time left */
    SHOOT_ANGLE_Z = 0x30,    /* cleared */
    SHOOT_ROT2 = 0x60,       /* second XYZ rotation (+0x60/+0x64/+0x68), cleared */
    SHOOT_ROT2_Y = 0x64,
    SHOOT_ROT2_Z = 0x68,
    EQUIP_MODEL_190 = 0x190, /* item field copied into SHOOT_SRC_190 */
    SHOOT_LINK = 0x50,       /* -> an object that follows the shot's position */
    SHOOT_ITEM = 0x54,       /* the item that fired it */
    SHOOT_SRC_190 = 0x58,    /* copy of the item's field +0x190 */
    SHOOT_SRC_24F = 0x5C     /* the item's Object_Get24F value */
};
#define ANGLE16_PER_RAD G_ANGLE16_PER_RAD   /* f64 10430.38 = 65536 / (2 pi) */

/** 80076B6C PSO3_TItemShootModel_Ctor (55 instructions). Constructs the shoot-model item: base ctor, vtable, model/size fields and an angle from its direction vector. Layout: +0x1C position, +0x28 pitch angle, +0x34 time left, +0x38 direction vector. */
void port_TItemShootModel_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    /* base constructor, then this class's vtable */
    guest_call(ctx, PSO3_TItemShoot_Ctor, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TItemShootModel);
    g_w32(ctx, self + OBJ_CLASS, g_u32(ctx, G_CLASSNAME_TITEMSHOOTMODEL)); /* class descriptor of TItemShootModel */
    g_w32(ctx, self + SHOOT_SRC_190, g_u32(ctx, arg4 + EQUIP_MODEL_190));
    g_w32(ctx, self + SHOOT_SRC_24F, guest_call(ctx, PSO3_Object_Get24F, arg4));
    /* a shot with a flat (y = 0) direction keeps pitch 0 */
    set_fpr(ctx, 1, g_f32(ctx, F32_ZERO_72D8));
    set_fpr(ctx, 0, g_f32(ctx, self + SHOOT_VEL + 4));
    if (!(ctx->fpr[1] == ctx->fpr[0])) {            /* fcmpu / beq: NaN falls into the computation */
        /* pitch = atan2(y, sqrt(x*x + z*z)) in 16-bit angle units, negated */
        set_fpr(ctx, 1, g_f32(ctx, self + SHOOT_VEL));
        set_fpr(ctx, 0, g_f32(ctx, self + SHOOT_VEL + 8));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[1]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[0]));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
        guest_call(ctx, PSO3_sqrtf_80015100);
        ctx->fpr[0] = ctx->fpr[1];
        set_fpr(ctx, 1, g_f32(ctx, self + SHOOT_VEL + 4));
        ctx->fpr[2] = ctx->fpr[0];
        guest_call(ctx, PSO3_atan2f_8001594C);
        ctx->fpr[0] = read_f64(ctx, ANGLE16_PER_RAD) * ctx->fpr[1];
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
            union { u64 u; double d; } value = { converted }; ctx->fpr[0] = value.d;
        }
        union { double d; u64 u; } bits = { ctx->fpr[0] };
        g_w32(ctx, sp + 8, (u32)(bits.u >> 32)); g_w32(ctx, sp + 12, (u32)bits.u);
        ctx->gpr[3] = (u32)0 - (u32)bits.u;
        g_w32(ctx, self + SHOOT_ANGLE_X, ctx->gpr[3]);
        g_w32(ctx, self + SHOOT_ANGLE_Z, 0);
    } else {
        g_w32(ctx, self + SHOOT_ANGLE_Z, 0);
        g_w32(ctx, self + SHOOT_ANGLE_X, 0);
    }
    g_w32(ctx, self + SHOOT_ROT2_Z, 0);
    g_w32(ctx, self + SHOOT_ROT2_Y, 0);
    g_w32(ctx, self + SHOOT_ROT2, 0);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80076D20 PSO3_TItemShoot_Update (44 instructions). Deletes the shot when its item is gone, integrates position, runs the vtable update and deletes it when the timer at +0x34 runs out. */
void port_TItemShoot_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* the shot dies with its item */
    if (guest_call(ctx, PSO3_TItem_GetIfKind2, g_u32(ctx, self + SHOOT_ITEM)) == 0) {
        guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }
    guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10_80018220, self);
    /* move: position += direction; the linked object follows */
    guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, self + SHOOT_POS, self + SHOOT_VEL);
    {
        const u32 r3 = g_u32(ctx, self + SHOOT_LINK);
        ctx->gpr[3] = r3;
        if (r3) guest_call(ctx, PSO3_Vec3_Copy_ThunkAB, r3, self + SHOOT_POS);
    }
    {
        /* vtable update */
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_UPDATE);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self);
    }
    {
        /* count the timer down; delete the shot at zero or below */
        const float f2 = g_f32(ctx, self + SHOOT_TIMER);
        const float c1 = g_f32(ctx, SHOOT_TIMER_STEP);
        const float limit = g_f32(ctx, F32_ZERO_72D8);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 1, c1);
        set_fpr(ctx, 0, limit);
        set_fpr(ctx, 1, (float)(f2 - c1));
        write_f32(ctx, self + SHOOT_TIMER, ctx->fpr[1]);
        set_fpr(ctx, 1, g_f32(ctx, self + SHOOT_TIMER));
        if (ctx->fpr[1] <= ctx->fpr[0]) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    ENEMY_FLAGS = 0x1C,       /* u16 */
    ENEMY_FLOOR_BUFFER = 0x90, /* -> a collision buffer, or 0 */
    STK_PROBE = 8,            /* vec3: the probe point (y at +4) */
    HIT_RECORD_PTR = 4,       /* hit: -> the hit record (point at +0, normal at +0xC) */
    HITREC_NORMAL = 0xC
};

/** 800B2818 PSO3_TObjEnemyBase_RaycastFloor (49 instructions). Copies a position raised by a constant, casts down to the floor and copies the hit point (and optional normal) out; returns 1 on a hit. */
void port_TObjEnemyBase_RaycastFloor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self; ctx->gpr[29] = arg4; ctx->gpr[30] = arg5;
    /* probe point = the position, raised by RAYCAST_RAISE */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_PROBE, arg4);
    const double y = g_f32(ctx, sp + STK_PROBE + 4);
    set_fpr(ctx, 1, y);
    const float raised = (float)(y + g_f32(ctx, RAYCAST_RAISE));
    set_fpr(ctx, 0, raised);
    write_f32(ctx, sp + STK_PROBE + 4, raised);
    /* collision group mask depends on the enemy flags */
    const u32 flags = guest_call(ctx, PSO3_MaskFlags5000OrSentinel, g_u16(ctx, self + ENEMY_FLAGS));
    u32 r5 = 0x15;
    if ((flags & 0xFFFF) == 0) r5 = 0x55;
    /* cast down: with the enemy's own buffer when it has one */
    const u32 buf = g_u32(ctx, self + ENEMY_FLOOR_BUFFER);
    u32 hit;
    if (buf != 0) hit = guest_call(ctx, PSO3_csnVectorUnderUseBuffer, sp + STK_PROBE, buf, r5);
    else hit = guest_call(ctx, PSO3_csnVecterUnder, sp + STK_PROBE, r5, r5);
    ctx->gpr[31] = hit;
    /* no floor: return 0; otherwise copy out the hit point (and the normal if wanted) */
    if (hit == 0) {
        ctx->gpr[3] = 0;
    } else {
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, arg4, g_u32(ctx, hit + HIT_RECORD_PTR));
        if (arg5 != 0) guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, arg5, g_u32(ctx, hit + HIT_RECORD_PTR) + HITREC_NORMAL);
        ctx->gpr[3] = 1;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

enum {
    CLOSED_FLAGS = 0x30,         /* flag word */
    CLOSED_FLAG_40000000 = 0x40000000,
    CLOSED_ARG6 = 0xAC,          /* constructor arg 6 */
    CLOSED_MAPCSN = 0xB0,        /* -> the map-collision object */
    STK_RECORD = 8,              /* copy of the 15-word init record */
    STK_RECORD_VEC = 0x2C,       /* patched vec3 inside the copy */
    STK_RECORD_END = 0x3C        /* the copy's last words (+0x40 is the final word) */
};
#define DOOR_VOLUME_TABLE G_DOOR_VOLUME_TABLE   /* volume table handed to AllocVolumes */

/** 800B8D60 PSO3_TObjCardCityDoor_Closed_Ctor (56 instructions). Builds the closed card-city door: base ctor, vtable and flags, volumes, id registration, then a map-collision object created from a copy of the 15-word init record with a patched 3-float vector. */
void port_TObjCardCityDoor_Closed_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 arg7 = ctx->gpr[7], arg8 = ctx->gpr[8], arg9 = ctx->gpr[9], arg10 = ctx->gpr[10];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    /* base constructor, then vtable, class descriptor and the init method */
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, arg5, arg6, arg7, arg8, arg9, arg10);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjCardCityDoor_Closed); /* lis -0x7fbb; addi -0x1fd4 */
    g_w32(ctx, self + OBJ_CLASS, g_u32(ctx, G_PTR_CLASSNAME_TOBJCARDCITYDOOR_CLOSED)); /* class descriptor of TObjCardCityDoor_Closed */
    g_w32(ctx, self + CLOSED_ARG6, arg6);
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_INIT);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, self, arg5);
    }
    g_w32(ctx, self + CLOSED_FLAGS, g_u32(ctx, self + CLOSED_FLAGS) | CLOSED_FLAG_40000000);
    /* volumes and id registration */
    guest_call(ctx, PSO3_TObjFieldBase_AllocVolumes, self, DOOR_VOLUME_TABLE, 1);
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);
    /* copy the init record (arg5, 15 words) to the stack */
    for (u32 k = 0; k < 7; k++) {
        const u32 w0 = g_u32(ctx, arg5 + 8 * k);
        const u32 w1 = g_u32(ctx, arg5 + 8 * k + 4);
        g_w32(ctx, sp + STK_RECORD + 8 * k, w0);
        g_w32(ctx, sp + STK_RECORD + 4 + 8 * k, w1);
    }
    g_w32(ctx, sp + STK_RECORD_END + 4, g_u32(ctx, arg5 + 0x38));
    ctx->gpr[4] = arg5 + 0x34;
    ctx->gpr[5] = sp + STK_RECORD_END;
    /* patch a vec3 inside the copy to (36, 100, 6) */
    set_fpr(ctx, 2, g_f32(ctx, F32_36_0));
    write_f32(ctx, sp + STK_RECORD_VEC, ctx->fpr[2]);
    set_fpr(ctx, 1, g_f32(ctx, F32_100_0));
    set_fpr(ctx, 0, g_f32(ctx, F32_6_0));
    write_f32(ctx, sp + STK_RECORD_VEC + 4, ctx->fpr[1]);
    write_f32(ctx, sp + STK_RECORD_VEC + 8, ctx->fpr[0]);
    /* create the map-collision object from the copy */
    g_w32(ctx, self + CLOSED_MAPCSN, guest_call(ctx, PSO3_TObjMapCsn_Create, sp + STK_RECORD, arg5 + 0x34, sp + STK_RECORD_END));
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

enum {
    DOORBASE_AC = 0xAC,       /* cleared */
    DOORBASE_B0 = 0xB0,       /* f32 0.0 */
    DOORBASE_B4 = 0xB4,       /* f32 0.0 */
    DOORBASE_INFO = 0xB8,     /* constructor arg 6: the door info record (floats at +0xC and +0x10) */
    DOORINFO_F0C = 0xC,
    DOORINFO_F10 = 0x10,
    STK_TEMPLATE = 8,         /* copy of the 12-word template */
    STK_TEMPLATE_F0C = 0x14,  /* template words patched from the info record */
    STK_TEMPLATE_F10 = 0x18
};
#define VTABLE_CITYDOOR_BASE G_VTABLE_CITYDOOR_BASE   /* vtable set by the base constructor */
#define CITYDOOR_TEMPLATE G_CITYDOOR_TEMPLATE      /* 12-word volume template */

/** 800B95E4 PSO3_TObjCardCityDoor_CtorBase (53 instructions). Base constructor for card-city door objects: sets vtable, copies a 12-word template and passes it to AllocVolumes. */
void port_TObjCardCityDoor_CtorBase(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    /* base constructor and vtable, then the init method */
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, arg5, arg6);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_CITYDOOR_BASE);
    u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_INIT);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self, arg5);
    g_w32(ctx, self + DOORBASE_AC, 0);
    const float f0 = g_f32(ctx, F32_ZERO_6B9C);
    write_f32(ctx, self + DOORBASE_B0, f0);
    write_f32(ctx, self + DOORBASE_B4, f0);
    g_w32(ctx, self + DOORBASE_INFO, arg6);
    /* copy the 12-word volume template to the stack */
    u32 src = CITYDOOR_TEMPLATE - 4;
    u32 dst = sp + STK_TEMPLATE - 4;
    for (int i = 0; i < 5; i++) {
        const u32 a = g_u32(ctx, src + 4);
        src += 8;
        const u32 b = g_u32(ctx, src);
        g_w32(ctx, dst + 4, a);
        dst += 8;
        g_w32(ctx, dst, b);
    }
    g_w32(ctx, dst + 4, g_u32(ctx, src + 4));
    /* patch two template floats from the door info, then allocate the volumes */
    const u32 info = g_u32(ctx, self + DOORBASE_INFO);
    write_f32(ctx, sp + STK_TEMPLATE_F0C, g_f32(ctx, info + DOORINFO_F0C));
    write_f32(ctx, sp + STK_TEMPLATE_F10, g_f32(ctx, info + DOORINFO_F10));
    guest_call(ctx, PSO3_TObjFieldBase_AllocVolumes, self, sp + STK_TEMPLATE, 1, info);
    guest_call(ctx, PSO3_TObjFieldBase_AssignIdAndRegister, self);
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

enum {
    QCOL_SERIAL = 6,       /* u16 serial number (from a global counter) */
    QCOL_ID = 0x1C,        /* u16 id, 0xFFFF = none yet */
    QCOL_SRC_F32 = 0x68,   /* f32 copied to +0xAC */
    QCOL_SRC_WORD = 0x84,  /* word copied to +0xB0 */
    QCOL_COPY_F32 = 0xAC,
    QCOL_COPY_WORD = 0xB0,
    QCOL_ONE = 0xB4,       /* set to 1 */
    QCOL_ZERO = 0xB8       /* cleared */
};
#define QCOL_SERIAL_COUNTER SMALL_DATA(-0x5638)   /* u16 next serial number */
#define QCOL_INSTANCE_COUNT G_QCOL_INSTANCE_COUNT   /* u32 live instances */

/** 800BF9A8 PSO3_TObjQuestColBase_Ctor (45 instructions). Constructs a quest collision object: base ctor, vtable method 0x1C(arg5), reserves an id if unset, copies position fields, counts instances. */
void port_TObjQuestColBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* base constructor, vtable, class descriptor and init method */
    guest_call(ctx, PSO3_TObjFieldBase_Ctor, self, arg4, arg5);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TObjQuestColBase); /* lis -0x7fbb; addi -0xd70 */
    g_w32(ctx, self + OBJ_CLASS, g_u32(ctx, G_PTR_CLASSNAME_TOBJQUESTCOLBASE)); /* class descriptor of TObjQuestColBase */
    {
        const u32 method = g_u32(ctx, g_u32(ctx, self + OBJ_VTABLE) + VT_INIT);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, arg5);
    }
    /* reserve an id when the init method left none */
    if (g_u16(ctx, self + QCOL_ID) == 0xFFFF)
        g_w16(ctx, self + QCOL_ID, guest_call(ctx, PSO3_IdAlloc_Reserve, 0));
    {
        /* hand out the next serial number */
        const u32 serial = g_u16(ctx, QCOL_SERIAL_COUNTER);
        g_w16(ctx, QCOL_SERIAL_COUNTER, serial + 1);
        g_w16(ctx, self + QCOL_SERIAL, serial);
    }
    /* copy position fields, then count the instance */
    set_fpr(ctx, 0, g_f32(ctx, self + QCOL_SRC_F32));
    write_f32(ctx, self + QCOL_COPY_F32, ctx->fpr[0]);
    g_w32(ctx, self + QCOL_COPY_WORD, g_u32(ctx, self + QCOL_SRC_WORD));
    g_w32(ctx, self + QCOL_ONE, 1);
    g_w32(ctx, self + QCOL_ZERO, 0);
    g_w32(ctx, QCOL_INSTANCE_COUNT, g_u32(ctx, QCOL_INSTANCE_COUNT) + 1);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    PLAYER_EQUIP_SLOTS = 0xD04,   /* the player's equip slot table */
    VT_GET_EQUIP_SLOT = 0x84,     /* item vtable: slot the item sits in (s8) */
    VT_NOTIFY_UNEQUIP = 0x54      /* item vtable: tells the item it is no longer equipped */
};

/** 800D6E74 PSO3_TObjPlayer_UnequipItem (47 instructions). Clears the item's equip slot, notifies it through its vtable, unequips units when the item is a kind-1 unit and refreshes the player motion when the action mask allows. */
void port_TObjPlayer_UnequipItem(CPUState* ctx) {
    const u32 self = ctx->gpr[3], item = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 method;
    ctx->gpr[30] = self;
    ctx->gpr[31] = item;
    /* clear the slot the item sits in */
    method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + VT_GET_EQUIP_SLOT);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    {
        const u32 slot = guest_call(ctx, method, item);
        guest_call(ctx, PSO3_TObjPlayer_SetEquipSlot, self + PLAYER_EQUIP_SLOTS, (u32)(s32)(s8)slot, 0);
    }
    /* tell the item */
    method = g_u32(ctx, g_u32(ctx, item + OBJ_VTABLE) + VT_NOTIFY_UNEQUIP);
    ctx->gpr[12] = method;
    ctx->ctr = method;
    guest_call(ctx, method, item);
    /* a kind-1 unit item: unequip the units as well */
    if ((guest_call(ctx, PSO3_TItem_GetKind, item) & 0xFF) == 1) {
        if ((guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, item) & 0xFF) == 1)
            guest_call(ctx, PSO3_TObjPlayer_UnequipUnits, self);
    }
    /* when the action mask allows, refresh the player motion */
    if ((s32)guest_call(ctx, PSO3_TObjPlayer_ActionMaskTest, self, 2) != 0) {
        const u32 input = guest_call(ctx, PSO3_TObjPlayer_GetInputForDevice326, self);
        guest_call(ctx, PSO3_TObjMotion_SetMotionImmediate, self, input);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define DATABUF_521C G_SETDATA_TABLE_D   /* buffer, freed with SysFreeIfNotNull */
#define DATABUF_5220 G_SETDATA_TABLE_C   /* buffer */
#define DATAHEAP_5258 G_PRIO_HEAP  /* sub-heap object */
#define DATAHEAP_525C G_PRIO_POOL  /* system heap object */
#define DATABUF_5224 G_SETDATA_TABLE_B   /* buffer */
#define DATABUF_5228 G_SETDATA_TABLE_A   /* buffer */

/** 80125F20 PSO3_SysInit_SetDataBuffers_Term (45 instructions). Frees the six data buffers/heaps held in small-data globals and nulls each pointer. */
void port_SysInit_SetDataBuffers_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    u32 p;
    /* each global: free the object if set, then null the pointer (r3 keeps the last pointer read) */
    p = g_u32(ctx, DATABUF_521C);
    ctx->gpr[3] = p;
    if (p) { guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p); g_w32(ctx, DATABUF_521C, 0); }
    p = g_u32(ctx, DATABUF_5220);
    ctx->gpr[3] = p;
    if (p) { guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p); g_w32(ctx, DATABUF_5220, 0); }
    /* the two heap objects are destroyed with their own functions (delete flag 1) */
    p = g_u32(ctx, DATAHEAP_5258);
    ctx->gpr[3] = p;
    if (p) { guest_call(ctx, PSO3_SubHeap_Dtor, p, 1); g_w32(ctx, DATAHEAP_5258, 0); }
    p = g_u32(ctx, DATAHEAP_525C);
    ctx->gpr[3] = p;
    if (p) { guest_call(ctx, PSO3_SysHeap_FreeAndFree, p, 1); g_w32(ctx, DATAHEAP_525C, 0); }
    p = g_u32(ctx, DATABUF_5224);
    ctx->gpr[3] = p;
    if (p) { guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p); g_w32(ctx, DATABUF_5224, 0); }
    p = g_u32(ctx, DATABUF_5228);
    ctx->gpr[3] = p;
    if (p) { guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p); g_w32(ctx, DATABUF_5228, 0); }
    port_frame_leave(ctx, 0x10);
}

enum {
    SHOP_ZERO_90 = 0x90,    /* cleared */
    SHOP_FIVE_94 = 0x94,    /* set to 5 */
    SHOP_KIND = 0x84,       /* s32 set by the init method; valid 0..SHOP_KIND_MAX */
    SHOP_KIND_MAX = 0xD
};

/** 8012DB70 PSO3_TShopGenerator_Ctor (42 instructions). Base ctor, sets vtable, calls vtable method 0x1C, clears/sets fields and marks the object for deletion when the value at +0x84 is outside 0..13. Returns self. */
void port_TShopGenerator_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg4; ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TObjRootBase_Ctor, self, g_u32(ctx, G_WEIGHT_OWNER_PTR));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TShopGenerator);
    g_w32(ctx, self + OBJ_CLASS, g_u32(ctx, G_TSHOPGENERATOR_CLASS_PTR)); /* class descriptor of TShopGenerator */
    /* init method (arg4), then the fixed fields */
    const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
    const u32 method = g_u32(ctx, vt + VT_INIT);
    ctx->gpr[12] = method; ctx->ctr = method;
    guest_call(ctx, method, self, arg4);
    g_w32(ctx, self + SHOP_ZERO_90, 0);
    g_w32(ctx, self + SHOP_FIVE_94, 5);
    /* an out-of-range kind deletes the object again */
    const s32 kind = (s32)g_u32(ctx, self + SHOP_KIND);
    if (kind < 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    else if (kind > SHOP_KIND_MAX) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    MAKETEAM_MODE = 0x20,        /* s32 mode: 3 and 4 have no field 4 */
    MAKETEAM_FIELD_COUNT = 6     /* entries of the info counter window */
};

/** 8016AE48 PSO3_TWindowMakeTeam_CreateFieldList (47 instructions). Creates the 6-entry info counter window and fills the field label strings. */
void port_TWindowMakeTeam_CreateFieldList(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    const u32 win = guest_call(ctx, PSO3_Window_CreateInformationCounter, MAKETEAM_FIELD_COUNT);
    ctx->gpr[31] = win;
    /* fields 0 and 1: label strings from text group 2 */
    u32 text = guest_call(ctx, PSO3_Text_GetGroup2, 0x81);
    guest_call(ctx, PSO3_TWindow_CopyEntryStrAllocAlt, win, text, 0, 0);
    text = guest_call(ctx, PSO3_Text_GetGroup2, 0x82);
    guest_call(ctx, PSO3_TWindow_CopyEntryStrAllocAlt, win, text, 0, 1);
    /* field 4 only in the modes that have it */
    const s32 mode = g_s32(ctx, self + MAKETEAM_MODE);
    if (mode != 3 && mode != 4) {
        text = guest_call(ctx, PSO3_Text_GetGroup2, 0x85);
        guest_call(ctx, PSO3_TWindow_CopyEntryStrAllocAlt, win, text, 0, 4);
    }
    /* field 5 */
    text = guest_call(ctx, PSO3_Text_GetGroup2, 0x88);
    guest_call(ctx, PSO3_TWindow_GetEntry_Thunk10, win, text, 5);
    ctx->gpr[3] = win;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { QUESTWINDOW_SIZE = 0x90 };   /* bytes of a TWindowShop */
#define QUESTWINDOW_PARAMS G_QUESTWINDOW_PARAMS   /* window parameter records (0x8 apart per mode) */

/** 8017388C PSO3_QuestWindow_New (48 instructions). Sets the window params by global 5DA4 mode, allocates 0x90 bytes and builds a TWindowShop around it. */
void port_QuestWindow_New(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = arg3; ctx->gpr[30] = arg4; ctx->gpr[31] = arg5;
    /* the window parameters depend on the mode global (1: first record, 2: +8, 3..4: +0x10) */
    const s32 mode = (s32)guest_call(ctx, PSO3_GetGlobal5DA4_8001E1CC);
    const u32 params = QUESTWINDOW_PARAMS;
    if (mode == 2) guest_call(ctx, PSO3_Params8045bbdc_Set, params + 8, arg4);
    else if (mode < 2) { if (mode >= 1) guest_call(ctx, PSO3_Params8045bbdc_Set, params, arg4); }
    else if (mode < 5) guest_call(ctx, PSO3_Params8045bbdc_Set, params + 0x10, arg4);
    /* allocate the window and build the shop window with its layout */
    u32 result = guest_call(ctx, PSO3_Heap_Alloc_80134514, QUESTWINDOW_SIZE);
    if (result) result = guest_call(ctx, PSO3_TWindowShop_CreateWithLayout, result, arg3, arg4, arg5);
    ctx->gpr[3] = result;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {
    RELCHUNK_SIZE = 0x8,    /* file size passed to the read */
    RELCHUNK_BUFFER = 0xC,  /* read buffer */
    RELCHUNK_VTABLE = 0x3C  /* vtable pointer */
};

enum { RELCHUNK_ERR_NO_HEADER = 7 };   /* error code: nothing loaded */

/** 80194C5C PSO3_RelChunkFile_GetChunkCount (16 instructions). Returns the chunk count of the header at *self, or -1 (and sets error 7) when there is none. */
void port_RelChunkFile_GetChunkCount(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the header pointer is the first word of the file object */
    const u32 header = g_u32(ctx, self);
    ctx->gpr[0] = header;
    /* no header: report the error and return -1; otherwise return the header's count */
    if (header == 0) {
        guest_call(ctx, PSO3_RelChunkFile_SetError, self, RELCHUNK_ERR_NO_HEADER);
        ctx->gpr[3] = 0xFFFFFFFFu;
    } else {
        guest_call(ctx, PSO3_RelChunkHdr_GetCount, header);
    }
    port_frame_leave(ctx, 0x10);
}

/** 80194DF8 PSO3_RelChunkFile_ReadAll (26 instructions). Reads the file into the buffer at +0xC; on a failed check sets error 2 and frees the buffer. Returns 1 on success, 0 on failure. */
void port_RelChunkFile_ReadAll(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    g_w32(ctx, self + RELCHUNK_BUFFER, guest_call(ctx, PSO3_File_ReadImpl, arg4, g_u32(ctx, self + RELCHUNK_SIZE)));
    if (guest_call(ctx, PSO3_Object_TestC, self) == 0) {
        guest_call(ctx, PSO3_RelChunkFile_SetError, self, 2);
        guest_call(ctx, PSO3_RelChunkFile_FreeBuffer, self);
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[3] = 1;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80194F70 PSO3_RelChunkFile_Ctor (15 instructions). Sets the vtable and resets the chunk file; returns self. */
void port_RelChunkFile_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, self + RELCHUNK_VTABLE, G_RELCHUNK_VTABLE_VALUE /* lis -0x7fba; addi 0x5eb8 */);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_RelChunkFile_Reset, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80194FBC PSO3_RelChunkFile_Unload (13 instructions). Frees the buffer then resets the file object. */
void port_RelChunkFile_Unload(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* free the read buffer, then reset the object */
    guest_call(ctx, PSO3_RelChunkFile_FreeBuffer, self);
    guest_call(ctx, PSO3_RelChunkFile_Reset, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    SCENEBASE_VT = 0xC,        /* this class has its vtable at +0xC */
    SCENEBASE_OBJ_B = 0x10,    /* second object (TObject, 0x1C bytes) */
    SCENEBASE_OBJ_A = 0x14,    /* first object */
    VT_SCENE_28 = 0x28         /* vtable slot called when arg5 is set */
};
#define VTABLE_SCENEBASE G_VTABLE_SCENEBASE
#define SCENEBASE_INSTANCE_COUNT G_SCENEBASE_INSTANCE_COUNT   /* u32 live instances */

/** 801F44AC PSO3_StageComp_SceneBase_Ctor (42 instructions). Constructs the prop base, allocates two objects, optionally calls vtable slot 0x28, bumps a counter; returns self. */
void port_StageComp_SceneBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    /* prop base constructor, then this class's vtable */
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self, arg4, arg5);
    g_w32(ctx, self + SCENEBASE_VT, VTABLE_SCENEBASE);
    /* two helper objects */
    u32 value = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (value != 0) value = guest_call(ctx, PSO3_TObject_Ctor_80134A60, value, 0);
    g_w32(ctx, self + SCENEBASE_OBJ_A, value);
    value = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (value != 0) value = guest_call(ctx, PSO3_TObject_Ctor_80134A60, value, 0);
    g_w32(ctx, self + SCENEBASE_OBJ_B, value);
    /* a non-zero arg5 runs vtable slot 0x28 */
    if ((s32)arg5 != 0) {
        const u32 method = g_u32(ctx, g_u32(ctx, self + SCENEBASE_VT) + VT_SCENE_28);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
    }
    g_w32(ctx, SCENEBASE_INSTANCE_COUNT, g_u32(ctx, SCENEBASE_INSTANCE_COUNT) + 1);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    CFIG_OWNER = 0x14,           /* the player object the figure belongs to */
    FIG_HEAD_POS = 0x174,        /* f32[3] head / effect anchor position */
    CFIG_PLAYER_SLOT = 0x538,    /* slot number of the player */
    STK_ATTACK_OUT = 8,          /* attack record found by NextAttackRecord */
    STK_SFX_REC = 0xC            /* 17-byte sound record (cleared first) */
};

/** 80200788 PSO3_TCFigureHumor_PlayWeaponHitSfx (55 instructions). Walks the card figure's attack records for the player in slot +0x538 and plays the weapon hit sound for each. */
void port_TCFigureHumor_PlayWeaponHitSfx(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[28] = self;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, self + CFIG_PLAYER_SLOT));
    ctx->gpr[31] = player;
    /* only for the figure's own player */
    if (player != 0 && g_u32(ctx, self + CFIG_OWNER) == player) {
        u32 rec;
        g_w32(ctx, sp + STK_ATTACK_OUT, 0);
        rec = guest_call(ctx, PSO3_CardFigure_NextAttackRecord, self, sp + STK_ATTACK_OUT, 0);
        ctx->gpr[30] = rec;
        /* for each attack record: build a sound record from the player's slot-6 item and play its hit sound */
        while (g_u32(ctx, sp + STK_ATTACK_OUT) != 0) {
            guest_call(ctx, PSO3_Struct_Clear17Bytes, sp + STK_SFX_REC);
            const u32 slot = guest_call(ctx, PSO3_Item_GetSlotKind6, player);
            ctx->gpr[29] = slot;
            if (slot != 0) {
                g_w8(ctx, sp + STK_SFX_REC, guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, slot));
                g_w8(ctx, sp + STK_SFX_REC + 1, guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, slot));
                g_w32(ctx, sp + STK_SFX_REC + 4, player);
                g_w32(ctx, sp + STK_SFX_REC + 0xC, 0);
                g_w32(ctx, sp + STK_SFX_REC + 0x10, 0);
                g_w32(ctx, sp + STK_SFX_REC + 0x14, guest_call(ctx, PSO3_Object_Get1ec, g_u32(ctx, sp + STK_ATTACK_OUT)));
                guest_call(ctx, PSO3_ItemPMT_PlayWeaponSfx1, sp + STK_SFX_REC);
            }
            if (rec == 0) break;
            rec = guest_call(ctx, PSO3_CardFigure_NextAttackRecord, self, sp + STK_ATTACK_OUT, 1);
            ctx->gpr[30] = rec;
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

enum {
    DEMO_STAGE = 0x112,         /* s8 in the live demo record: the current stage */
    FOOTSTEP_STAGE_MAX = 0xE    /* stages 0..14 have a case */
};
#define FOOTSTEP_JUMP_TABLE G_FOOTSTEP_JUMP_TABLE   /* the switch's jump table (code addresses) */
#define SE_FOOTSTEP_DEFAULT 0x40002404u
#define SE_FOOTSTEP_9402 0x40049402u
#define SE_FOOTSTEP_9E08 0x40049E08u
#define SE_FOOTSTEP_9404 0x40049404u      /* +1 while the battle clock is in the phase window */
#define SE_FOOTSTEP_9104 0x40049104u

/** 8020C5B0 PSO3_TCFigureCreatureBase_GetFootstepSEByStage (45 instructions). Maps the current stage byte (switch of 15) to a footstep sound id. */
void port_TCFigureCreatureBase_GetFootstepSEByStage(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* the stage byte picks the case of the original switch (jump table) */
    const u32 stage = (u32)(s32)g_s8(ctx, G_LIVE_TCARD_DEMO_RECORD + DEMO_STAGE);
    u32 result = SE_FOOTSTEP_DEFAULT;
    ctx->gpr[4] = G_LIVE_TCARD_DEMO_RECORD;
    if (stage <= FOOTSTEP_STAGE_MAX) {
        const u32 target = g_u32(ctx, FOOTSTEP_JUMP_TABLE + stage * 4);
        ctx->gpr[0] = target;
        ctx->ctr = target;
        switch (target) {
        case 0x8020C5ECu: result = SE_FOOTSTEP_9402; break;
        case 0x8020C5F8u: result = SE_FOOTSTEP_9E08; break;
        case 0x8020C604u: {
            const u32 inPhase = guest_call(ctx, PSO3_BattleTime_IsInPhaseWindow, 7, 0, self + FIG_HEAD_POS, 0, 0);
            result = (inPhase != 0 ? 1u : 0u) + SE_FOOTSTEP_9404;
            break;
        }
        case 0x8020C634u: result = SE_FOOTSTEP_9402; break;
        case 0x8020C640u: result = SE_FOOTSTEP_9104; break;
        default: result = SE_FOOTSTEP_DEFAULT; break;   /* 0x8020C64C */
        }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x10);
}

enum {
    SESSION_ACTIVE_CARD = 0x1C,     /* the player's current card */
    SESSION_MODE = 0x44,            /* s32: 1 = every slot is processed */
    SESSION_STATUS_TABLE = 0x1ED8   /* -> table whose +0x20 part receives flag 10 */
};

/* CardRules fields (named in readability round 3). */
enum {
    RULES_CELL_FLAGS = 0x20,   /* board cell flag grid (16x16), arg of CardStatus_SetFlag10 */
};

/* Session fields (named in readability round 3). */
enum {
    SESSION_CARD_SLOTS = 0x20,   /* u32[8] live card object per field slot */
};

/** 8023B694 PSO3_Card_ProcessStatusPairs (49 instructions). Applies status flag 10 and swaps status pairs for the current card and, in mode 1, for all 8 slots. */
void port_Card_ProcessStatusPairs(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    /* the current card, unless it is flagged (flag 2) */
    u32 card = g_u32(ctx, self + SESSION_ACTIVE_CARD);
    if (card != 0 && (g_u32(ctx, card + CARD_FLAGS) & 2) == 0) {
        guest_call(ctx, PSO3_CardStatus_SetFlag10, g_u32(ctx, self + SESSION_STATUS_TABLE) + RULES_CELL_FLAGS,
                   (u32)(s32)g_s8(ctx, card + CARD_POS_X), (u32)(s32)g_s8(ctx, card + CARD_POS_X + 1));
        guest_call(ctx, PSO3_Card_SwapStatusPairs, self, g_u32(ctx, self + SESSION_ACTIVE_CARD));
    }
    /* mode 1: the same for the 8 slot cards */
    if (g_s32(ctx, self + SESSION_MODE) == 1) {
        s32 i = 0;
        ctx->gpr[29] = 0;
        ctx->gpr[31] = 0;
        do {
            ctx->gpr[30] = ctx->gpr[31] + SESSION_CARD_SLOTS;
            card = g_u32(ctx, self + ctx->gpr[30]);
            if (card != 0) {
                guest_call(ctx, PSO3_CardStatus_SetFlag10, g_u32(ctx, self + SESSION_STATUS_TABLE) + RULES_CELL_FLAGS,
                           (u32)(s32)g_s8(ctx, card + CARD_POS_X), (u32)(s32)g_s8(ctx, card + CARD_POS_X + 1));
                guest_call(ctx, PSO3_Card_SwapStatusPairs, self, g_u32(ctx, self + ctx->gpr[30]));
            }
            i++;
            ctx->gpr[29] = (u32)i;
            ctx->gpr[31] += 4;
        } while (i < 8);
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {
    DICE_RNG = 0x1ED4,       /* value handed to RandBelow */
    DICE_VALUES = 0x58,      /* s8[2]: the rolled dice */
    DICE_SIDES = 0x5B        /* s8: the die size */
};

/** 8023C6A4 PSO3_Dice_Roll (42 instructions). Rolls arg4 dice (RandBelow(+0x1ED4 value, die size +0x5B) + 1) into bytes at +0x58, zero-fills up to 2 slots, and returns the sum of the two signed bytes. */
void port_Dice_Roll(CPUState* ctx) {
    const u32 self = ctx->gpr[3], count = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    s32 i = 0;
    ctx->gpr[29] = self; ctx->gpr[30] = count; ctx->gpr[31] = 0;
    /* roll the requested dice: 1 + RandBelow(die size) */
    while (i < (s32)count) {
        const u32 r = guest_call(ctx, PSO3_RandBelow_80240B18, g_u32(ctx, self + DICE_RNG), (u32)(s32)(s8)g_u8(ctx, self + DICE_SIDES));
        g_w8(ctx, self + DICE_VALUES + (u32)i, r + 1);
        i++;
        ctx->gpr[31] = (u32)i;
    }
    /* clear the unused die slots */
    if (i < 2) {
        const s32 n = 2 - i;
        for (s32 k = 0; k < n; k++) {
            g_w8(ctx, self + DICE_VALUES + (u32)i, 0);
            i++;
        }
        ctx->gpr[31] = (u32)i;
    }
    /* return the sum of the two dice */
    s32 sum = 0;
    for (u32 k = 0; k < 2; k++) sum += (s8)g_u8(ctx, self + DICE_VALUES + k);
    ctx->gpr[3] = (u32)sum;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023E1A8 PSO3_Battle_DestroyStoryCardAndPublish (53 instructions). For each of the 4 players, destroys any card (story character + 8 slots) with HP <= 0 and publishes the player state. */
void port_Battle_DestroyStoryCardAndPublish(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_regs[7];
    for (unsigned i = 0; i < 7; i++) saved_regs[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[25] = self;
    s32 player = 0;
    u32 offset = 0;
    ctx->gpr[29] = 0; ctx->gpr[31] = 0;
    do {
        u32 destroyed = 0;
        ctx->gpr[28] = 0;
        /* the player's session (0 = empty seat) */
        const u32 owner = g_u32(ctx, self + offset + SERVER_SESSIONS);
        ctx->gpr[27] = owner;
        if (owner != 0) {
            s32 slot = -1;
            ctx->gpr[26] = (u32)slot;
            do {
                u32 card;
                /* slot -1 is the Story Character, 0..7 the card slots */
                if (slot == -1) card = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, owner);
                else card = guest_call(ctx, PSO3_Session_GetCardAt_8023C014, owner, (u32)slot);
                ctx->gpr[30] = card;
                if (card != 0 && (g_u32(ctx, card + CARD_FLAGS) & 2) == 0) {
                    /* a live card with no HP left is destroyed */
                    if ((s32)guest_call(ctx, PSO3_Card_GetHP_80238DA0, card) <= 0) {
                        guest_call(ctx, PSO3_Card_OnDestroyed_802384B0, card, g_u32(ctx, card + CARD_SAVED_BY));
                        destroyed = 1; ctx->gpr[28] = 1;
                    }
                }
                slot++;
                ctx->gpr[26] = (u32)slot;
            } while (slot < 8);
            /* tell the player's state about the destruction */
            if (destroyed != 0) guest_call(ctx, PSO3_Player_PublishState_8023BD98, owner, 0);
        }
        player++; offset += 4;
        ctx->gpr[29] = (u32)player; ctx->gpr[31] = offset;
    } while (player < 4);
    for (unsigned i = 0; i < 7; i++) ctx->gpr[25 + i] = saved_regs[i];
    port_frame_leave(ctx, 0x30);
}

enum {
    HANDLELIST_FIRST = 4,    /* s16: handle of the first card */
    HANDLELIST_REST = 8,     /* s16[0x24]: more handles, -1 ends the list */
    HANDLELIST_MAX = 0x24
};

/** 8023F60C PSO3_Ctx_GetCardByHandle_Thunk (41 instructions). Looks up the card of a handle list's first entry; returns 1 if a later listed card is alive (flag 2 clear), else 0. */
void port_Ctx_GetCardByHandle_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], list = ctx->gpr[4];
    u32 saved_regs[4];
    for (unsigned i = 0; i < 4; i++) saved_regs[i] = ctx->gpr[28 + i];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = list; ctx->gpr[28] = self;
    /* the first card must exist and be unflagged */
    u32 card = guest_call(ctx, PSO3_Ctx_GetCardByHandle_8023FC50, self, (u32)(s32)g_s16(ctx, list + HANDLELIST_FIRST));
    u32 result = 0;
    if (card != 0 && (g_u32(ctx, card + CARD_FLAGS) & 2) == 0) {
        s32 i = 0; u32 offset = 0;
        ctx->gpr[30] = 0; ctx->gpr[31] = 0;
        /* then look for a later listed card that is unflagged: result 1 */
        for (;;) {
            if (i >= HANDLELIST_MAX) break;
            const s32 handle = g_s16(ctx, list + offset + HANDLELIST_REST);
            ctx->gpr[4] = (u32)handle;
            if (handle == -1) break;
            card = guest_call(ctx, PSO3_Ctx_GetCardByHandle_8023FC50, self, (u32)handle);
            if (card == 0) break;
            if ((g_u32(ctx, card + CARD_FLAGS) & 2) == 0) { result = 1; break; }
            i++; offset += 2;
            ctx->gpr[30] = (u32)i; ctx->gpr[31] = offset;
        }
    }
    ctx->gpr[3] = result;
    for (unsigned i = 0; i < 4; i++) ctx->gpr[28 + i] = saved_regs[i];
    port_frame_leave(ctx, 0x20);
}

enum {
    SERVER_ARRAY_48 = 0x48,       /* 0x64 elements of 0x20 bytes */
    SERVER_CRYPT = 0xCE0,         /* V2 crypt state, zero-initialised */
    SERVER_NOP_OBJ = 0xDE8,
    SERVER_ARRAY_EA4 = 0xEA4,     /* 0x64 elements of 0x20 bytes */
    SERVER_BYTE_1B94 = 0x1B94,    /* cleared */
    SERVER_ARRAY_1C10 = 0x1C10,   /* 0x64 elements of 4 bytes */
    SERVER_CTX_1DC4 = 0x1DC4,     /* four action contexts, 0x64 bytes apart */
    SERVER_CTX_1E28 = 0x1E28,
    SERVER_CTX_1E8C = 0x1E8C,
    SERVER_CTX_1EF0 = 0x1EF0
};

/** 80242DA8 PSO3_TCardServer_CtorFull (52 instructions). Constructs the card server object and its member arrays, then runs the inner ctor. */
void port_TCardServer_CtorFull(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, G_VT_SERVER); /* lis -0x7fb8; addi -0x4df8 */
    /* member arrays and sub-objects */
    guest_call(ctx, SDK___construct_array, self + SERVER_ARRAY_48, PSO3_ActionCtx_PrepareExec_801E50A4 /* lis -0x7fe2; addi 0x50a4 */, 0, 0x64, 0x20);
    guest_call(ctx, PSO3_V2Crypt_InitZero, self + SERVER_CRYPT);
    guest_call(ctx, PSO3_Stub_Nop_X, self + SERVER_NOP_OBJ);
    guest_call(ctx, SDK___construct_array, self + SERVER_ARRAY_EA4, PSO3_ActionCtx_PrepareExec_801E50A4, 0, 0x64, 0x20);
    guest_call(ctx, SDK___construct_array, self + SERVER_ARRAY_1C10, PSO3_ActionCtx_PrepareExec_801E50A4, 0, 0x64, 4);
    guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, self + SERVER_CTX_1DC4);
    guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, self + SERVER_CTX_1E28);
    guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, self + SERVER_CTX_1E8C);
    guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, self + SERVER_CTX_1EF0);
    g_w8(ctx, self + SERVER_BYTE_1B94, 0);
    /* the inner constructor */
    guest_call(ctx, PSO3_TCardServer_Ctor, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* HUDE fields (named in readability round 3). */
enum {
    HUDE_CARD = 0x1C,   /* u16 card id shown by the element (0xFFFF = none) */
    HUDE_EXTRA_SHOWN = 0x38,   /* f32 displayed extra value */
    HUDE_AP_SHOWN = 0x30,   /* f32 displayed AP value */
    HUDE_TP_SHOWN = 0x2C,   /* f32 displayed TP value */
    HUDE_HP_SHOWN = 0x34,   /* f32 displayed HP value */
    HUDE_EXTRA_FRAC = 0x48,   /* f32 extra value fraction */
    HUDE_AP_FRAC = 0x40,   /* f32 AP value fraction */
    HUDE_TP_FRAC = 0x3C,   /* f32 TP value fraction */
    HUDE_HP_FRAC = 0x44,   /* f32 HP value fraction */
    HUDE_EXTRA_TIMER = 0x68,   /* u32 extra value animation timer */
    HUDE_AP_TIMER = 0x60,   /* u32 AP value animation timer */
    HUDE_TP_TIMER = 0x5C,   /* u32 TP value animation timer */
    HUDE_HP_TIMER = 0x64,   /* u32 HP value animation timer */
    HUDE_SPRING_VEL = 0x74,   /* f32 spring velocity */
    HUDE_SPRING_POS = 0x70,   /* f32 spring position */
    HUDE_ID_MAIN = 0xC,   /* u32 main layout id (-1 = none) */
    HUDE_ID_FRAME = 0x14,   /* u32 frame layout id (-1 = none) */
    HUDE_EXTRA_RAW = 0x58,   /* u32 raw extra value */
    HUDE_AP_RAW = 0x50,   /* u32 raw AP value */
    HUDE_TP_RAW = 0x4C,   /* u32 raw TP value */
    HUDE_HP_RAW = 0x54,   /* u32 raw HP value */
    HUDE_SCALE = 0x18,   /* f32 element scale (reset to 1.0) */
    HUDE_SE_DONE = 0x6C,   /* u32 flag: sound effect already played */
    HUDE_EDGE_FADE = 0xAC,   /* f32 edge fade amount */
    HUDE_ALPHA = 0xA8,   /* f32 element alpha */
};

/** 802655DC PSO3_AiPlan_Reset_Thunk (45 instructions). Resets the AI plan fields to their default values (-1, 0, float constants), then calls AiPlan_Reset. Returns self. */
void port_AiPlan_Reset_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 minus_one = 0xFFFFFFFFu;
    const double zero = g_f32(ctx, F32_ZERO_3E44);
    const double one = g_f32(ctx, F32_1_0_3E30);
    set_fpr(ctx, 1, zero); set_fpr(ctx, 0, one);
    ctx->gpr[31] = self;
    /* the plan fields back to their defaults: ids -1, floats 0.0, one float 1.0 (+0x18), the rest 0 */
    g_w16(ctx, self + 0x1E, 0xFFFF);
    g_w16(ctx, self + HUDE_CARD, 0xFFFF);
    write_f32(ctx, self + HUDE_EXTRA_SHOWN, zero); write_f32(ctx, self + HUDE_AP_SHOWN, zero); write_f32(ctx, self + HUDE_TP_SHOWN, zero); write_f32(ctx, self + HUDE_HP_SHOWN, zero);
    write_f32(ctx, self + HUDE_EXTRA_FRAC, zero); write_f32(ctx, self + HUDE_AP_FRAC, zero); write_f32(ctx, self + HUDE_TP_FRAC, zero); write_f32(ctx, self + HUDE_HP_FRAC, zero);
    g_w32(ctx, self + HUDE_EXTRA_TIMER, 0); g_w32(ctx, self + HUDE_AP_TIMER, 0); g_w32(ctx, self + HUDE_TP_TIMER, 0); g_w32(ctx, self + HUDE_HP_TIMER, 0);
    write_f32(ctx, self + HUDE_SPRING_VEL, zero); write_f32(ctx, self + HUDE_SPRING_POS, zero);
    g_w32(ctx, self + HUDE_ID_MAIN, minus_one); g_w32(ctx, self + HUDE_ID_FRAME, minus_one);
    g_w32(ctx, self + HUDE_EXTRA_RAW, 0); g_w32(ctx, self + HUDE_AP_RAW, 0); g_w32(ctx, self + HUDE_TP_RAW, 0); g_w32(ctx, self + HUDE_HP_RAW, 0);
    g_w32(ctx, self, 0); g_w32(ctx, self + 4, 0); g_w32(ctx, self + 8, 0);
    write_f32(ctx, self + HUDE_SCALE, one);
    g_w32(ctx, self + HUDE_SE_DONE, 0);
    write_f32(ctx, self + HUDE_EDGE_FADE, zero); write_f32(ctx, self + HUDE_ALPHA, zero);
    /* then the common reset */
    guest_call(ctx, PSO3_AiPlan_Reset_80265454, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define CARDMODE14_INIT_TABLE G_CARDMODE14_INIT_TABLE            /* init table run forward with 8 entries */
#define TUTORIAL_SCRIPT_OBJ SMALL_DATA(-0x4228)      /* -> the tutorial script object */
#define TOBJECT_PARENT G_TOBJECT_PARENT           /* parent object handed to TObject constructors */

/** 802914D0 PSO3_CardMode14_Scenario_Start (46 instructions). Runs init table and movie, replaces the tutorial script object with a freshly built one. */
void port_CardMode14_Scenario_Start(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* init table and the movie */
    guest_call(ctx, PSO3_InitTable_RunForward, CARDMODE14_INIT_TABLE, 8);
    guest_call(ctx, PSO3_Movie_PlayBlocking, 0xFFFFFFFEu);
    ctx->gpr[3] = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_TWindowCtrlMain_Ctor, ctx->gpr[3]);
    /* delete the old tutorial script object */
    ctx->gpr[3] = g_u32(ctx, TUTORIAL_SCRIPT_OBJ);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
        g_w32(ctx, TUTORIAL_SCRIPT_OBJ, 0);
    }
    /* file and tag names of the scene */
    ctx->gpr[31] = guest_call(ctx, PSO3_MapData_BuildBinFilenameForScene, ctx->gpr[3]);
    ctx->gpr[30] = guest_call(ctx, PSO3_Scenario_GetTagName, ctx->gpr[3]);
    /* build the new tutorial script object and start the chapter flow */
    u32 object = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xA0);
    if (object != 0) {
        object = guest_call(ctx, PSO3_TTutorialScript_Ctor, object, g_u32(ctx, TOBJECT_PARENT), ctx->gpr[31], ctx->gpr[30], 1);
    }
    g_w32(ctx, TUTORIAL_SCRIPT_OBJ, object);
    guest_call(ctx, PSO3_Object_Set1c, object, PSO3_Story_RunChapterFlow /* lis -0x7fd7; addi 0x13f0 */);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    FILEOBJ_BUFFER = 0x1C,      /* -> the buffer for the file */
    FILEOBJ_READ_NOW = 0x20,    /* 1 = file read straight away, 0 = registered with ADXF */
    FILEOBJ_ADXF_24 = 0x24,     /* ADXF_RegisterFile outputs, cleared first */
    FILEOBJ_ADXF_28 = 0x28
};
#define VTABLE_FILEOBJ G_VTABLE_TRELEASEWHENIDLE

/** 80292264 PSO3_Object_CreateWithRegisteredFile (39 instructions). Constructs the object, allocates a buffer for the file and either reads it or registers it with ADXF; returns self. */
void port_Object_CreateWithRegisteredFile(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg6;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_FILEOBJ);
    /* buffer sized for the file */
    ctx->gpr[3] = guest_call(ctx, PSO3_File_GetSize_8004D4B4, arg5);
    ctx->gpr[3] = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, ctx->gpr[3]);
    g_w32(ctx, self + FILEOBJ_BUFFER, ctx->gpr[3]);
    g_w32(ctx, self + FILEOBJ_ADXF_28, 0);
    g_w32(ctx, self + FILEOBJ_ADXF_24, 0);
    /* arg6 set: read the file now; otherwise register it with ADXF */
    if ((s32)arg6 != 0) {
        guest_call(ctx, PSO3_File_Read_8004D528, arg5, g_u32(ctx, self + FILEOBJ_BUFFER));
        g_w32(ctx, self + FILEOBJ_READ_NOW, 1);
    } else {
        guest_call(ctx, PSO3_ADXF_RegisterFile_8004DAD4, arg5, g_u32(ctx, self + FILEOBJ_BUFFER), self + FILEOBJ_ADXF_28, self + FILEOBJ_ADXF_24);
        g_w32(ctx, self + FILEOBJ_READ_NOW, 0);
    }
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {
    EVSCRIPT_OBJECTS = 0x20,    /* -> the object table the commands act on */
    EVCMD_ID = 4,               /* s16 object id */
    EVCMD_ARG6 = 6,             /* s16 */
    EVCMD_CREATE = 8,           /* s16: non-zero = create/position, 0 = delete */
    EVCMD_ARGA = 0xA,           /* s16 */
    EVCMD_X = 0xC,              /* s16 x */
    EVCMD_Y = 0xE,              /* s16 y */
    EVCMD_ARG10 = 0x10,         /* s16 */
    STK_X_CONV = 8,             /* int-to-double staging: high word, then low word */
    STK_Y_CONV = 0x10
};
#define INT_TO_DOUBLE_BIAS G_INT_TO_DOUBLE_BIAS_8041E430    /* f64 2^52 + 2^31: the bias of the int-to-double trick */

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element / card object */
};

/** 80292FCC PSO3_CardObj_SetXYFromEventScript (52 instructions). Reads the current event-script command: creates/positions a card object (int16 x,y as floats) or marks one for deletion. */
void port_CardObj_SetXYFromEventScript(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self;
    const u32 cmd = guest_call(ctx, PSO3_EventScript_CurCmd, self);
    ctx->gpr[31] = cmd;
    /* create command: make the object, then place it at (x, y) converted from int16 to float */
    if (g_s16(ctx, cmd + EVCMD_CREATE) != 0) {
        guest_call(ctx, PSO3_Object_AllocAndCreate, g_u32(ctx, self + EVSCRIPT_OBJECTS), (u32)(s32)g_s16(ctx, cmd + EVCMD_ID),
                   (u32)(s32)g_s16(ctx, cmd + EVCMD_ARGA), (u32)(s32)g_s16(ctx, cmd + EVCMD_ARG6), 0x10);
        const u32 slot = guest_call(ctx, PSO3_Table_GetSlot24, g_u32(ctx, self + EVSCRIPT_OBJECTS), (u32)(s32)g_s16(ctx, cmd + EVCMD_ID));
        ctx->gpr[30] = slot;
        /* int16 -> double via the 2^52 bias trick, then rounded to f32 */
        const u32 xs = (u32)(s32)g_s16(ctx, cmd + EVCMD_X) ^ 0x80000000u;
        const u32 ys = (u32)(s32)g_s16(ctx, cmd + EVCMD_Y) ^ 0x80000000u;
        const double bias = read_f64(ctx, INT_TO_DOUBLE_BIAS);
        g_w32(ctx, sp + STK_X_CONV + 4, xs);
        g_w32(ctx, sp + STK_X_CONV, DOUBLE_2_52_HI);
        const double dx = read_f64(ctx, sp + STK_X_CONV);
        g_w32(ctx, sp + STK_Y_CONV + 4, ys);
        g_w32(ctx, sp + STK_Y_CONV, DOUBLE_2_52_HI);
        const double dy = read_f64(ctx, sp + STK_Y_CONV);
        set_fpr(ctx, 1, (float)(dx - bias));
        set_fpr(ctx, 2, (float)(dy - bias));
        guest_call(ctx, PSO3_CardObj_SetXY18_8024F2E0, slot + AELAYER_ELEM);
        const s32 count = g_s16(ctx, cmd + EVCMD_ARG10);               /* lha r4, 0x10(r31): the thunk's second argument */
        if (count > 0) guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_ThunkB, slot, (u32)count);
    /* delete command */
    } else {
        guest_call(ctx, PSO3_Object_MarkForDelete_Thunk17, g_u32(ctx, self + EVSCRIPT_OBJECTS), (u32)(s32)g_s16(ctx, cmd + EVCMD_ID),
                   (u32)(s32)g_s16(ctx, cmd + EVCMD_ARG10));
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define GLOBAL_OBJ_4220 SMALL_DATA(-0x4220)   /* -> an object released by this function */

/** 802954C0 PSO3_Object_ReleaseGlobal4220 (18 instructions). Deletes the global object at -0x4220(r13) through its vtable (delete flag 1) and nulls the pointer. */
void port_Object_ReleaseGlobal4220(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 obj = g_u32(ctx, GLOBAL_OBJ_4220);
    ctx->gpr[3] = obj;
    if (obj != 0) {
        /* delete through the vtable with delete flag 1, then forget the object */
        const u32 method = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_DELETE);
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, obj, 1);
        g_w32(ctx, GLOBAL_OBJ_4220, 0);
    }
    port_frame_leave(ctx, 0x10);
}

#define YESNO_WINDOW G_YESNO_WINDOW    /* -> the Yes/No message window */
#define F32_250_0_ADDR G_F32_250_0_ADDR          /* f32 250.0 */
#define YESNO_POPUP_DATA G_YESNO_POPUP_DATA        /* popup description */

/** 802A9BC4 PSO3_TCardEntryMenu_ShowYesNo (43 instructions). Opens the Yes/No message window (stored at -0x4198(r13)) with its popup, cursor and priority. */
void port_TCardEntryMenu_ShowYesNo(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = arg4;
    guest_call(ctx, PSO3_Object_DeleteWrap_Thunk, self, arg4);
    /* the window is created with the local player's value when there is a local player */
    u32 win;
    if (guest_call(ctx, PSO3_TObjPlayer_GetLocalPlayer) == 0) {
        win = guest_call(ctx, PSO3_TWindowMessageYesNo_Create, self, 0);
    } else {
        const u32 value = guest_call(ctx, PSO3_Get3CC);
        win = guest_call(ctx, PSO3_TWindowMessageYesNo_Create, self, value);
    }
    g_w32(ctx, YESNO_WINDOW, win);
    /* popup, cursor on entry 1 and priority 30200; the remote side of a card battle also gets flag 0x40 */
    if (win != 0) {
        set_fpr(ctx, 1, g_f32(ctx, F32_250_0_ADDR));
        guest_call(ctx, PSO3_Popup_CreateYesNo0, win, arg4, YESNO_POPUP_DATA);
        guest_call(ctx, PSO3_TWindowSub_SetMenuCursor, g_u32(ctx, YESNO_WINDOW), 1);
        set_fpr(ctx, 1, g_f32(ctx, F32_30200_0));
        guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsertViaThunk, g_u32(ctx, YESNO_WINDOW));
        if (guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide) != 0)
            guest_call(ctx, PSO3_TWindowBase_SetFlag40_Thunk, g_u32(ctx, YESNO_WINDOW));
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    MAPLOAD_STATE = 0x4C,
    MAPLOAD_START = 1,           /* start the map-info load */
    MAPLOAD_WAIT_INFO = 2,       /* wait for the map-info load */
    MAPLOAD_WAIT_DOWNLOAD = 3,   /* wait for the download, then build the list */
    MAPLOAD_DONE = 4
};

/** 802BBC2C PSO3_TMapListLoader_Update (41 instructions). State machine on +0x4c: 1 start map-info load, 2 wait for it, 3 wait for download then build the map list; always updates downloaded maps. */
void port_TMapListLoader_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const s32 state = g_s32(ctx, self + MAPLOAD_STATE);
    ctx->gpr[31] = self;
    if (state == MAPLOAD_WAIT_INFO) {
        if (guest_call(ctx, PSO3_TMapListLoader_WaitForMapInfoLoad, self) != 0) g_w32(ctx, self + MAPLOAD_STATE, MAPLOAD_WAIT_DOWNLOAD);
    } else if (state < MAPLOAD_WAIT_INFO) {
        if (state >= MAPLOAD_START) {
            if (guest_call(ctx, PSO3_TMapListLoader_StartMapInfoLoad, self) != 0) g_w32(ctx, self + MAPLOAD_STATE, MAPLOAD_WAIT_INFO);
        }
    } else if (state < MAPLOAD_DONE) {
        if (guest_call(ctx, PSO3_TMapListLoader_IsDownloadDone, self) != 0) {
            guest_call(ctx, PSO3_TMapListLoader_BuildMapList, self);
            g_w32(ctx, self + MAPLOAD_STATE, MAPLOAD_DONE);
        }
    }
    /* always keep the downloaded maps up to date */
    guest_call(ctx, PSO3_TMapListLoader_UpdateDownloadedMaps, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    MAPLOAD_BUFFER_A = 0x1C,     /* buffers freed here */
    MAPLOAD_BUFFER_B = 0x20,
    MAPLOAD_ZERO_28 = 0x28,
    MAPLOAD_ZERO_24 = 0x24,
    MAPLOAD_ENTRIES = 0x88       /* entry array destroyed here */
};
#define VTABLE_MAPLISTLOADER G_CARDMAP_VTABLE
#define MAPLOAD_INSTANCE G_CARDMAP_FIRST_INSTANCE   /* -> the live loader */

/** 802BBCF0 PSO3_TMapListLoader_Dtor (48 instructions). Resets the vtable, clears the global instance pointer if it is self, releases the downloader and two buffers, destroys the entry array, runs the base dtor and frees self when arg4 > 0. Returns self. */
void port_TMapListLoader_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_MAPLISTLOADER);
        /* leave the singleton, release the downloader and the two buffers */
        if (g_u32(ctx, MAPLOAD_INSTANCE) == self) g_w32(ctx, MAPLOAD_INSTANCE, 0);
        guest_call(ctx, PSO3_TMapListLoader_ReleaseDownloader, self);
        u32 p = g_u32(ctx, self + MAPLOAD_BUFFER_A);
        if (p != 0) { guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p); g_w32(ctx, self + MAPLOAD_BUFFER_A, 0); }
        p = g_u32(ctx, self + MAPLOAD_BUFFER_B);
        if (p != 0) { guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p); g_w32(ctx, self + MAPLOAD_BUFFER_B, 0); }
        g_w32(ctx, self + MAPLOAD_ZERO_28, 0);
        g_w32(ctx, self + MAPLOAD_ZERO_24, 0);
        /* destroy the entries, run the base destructor, free self when asked */
        guest_call(ctx, PSO3_TMapListLoader_DestroyEntryArray, self + MAPLOAD_ENTRIES, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    AMEM_MODE = 0x1C,          /* 6 for the seat >= 4 layout, else 0 */
    AMEM_FILE_COUNT = 0x20,    /* number of names in the list */
    AMEM_TOTAL_SIZE = 0x24,    /* bytes of all listed files */
    AMEM_ZERO_48 = 0x48,
    AMEM_NAMES = 0x4C,         /* 0x80 names of 0x40 bytes */
    AMEM_NAME_SIZE = 0x40,
    AMEM_MAX_FILES = 0x80,
    AMEM_MAX_BYTES = 0x360000,
    AMEM_HANDLE_A = 0x204C,    /* ADXF handle and its buffer */
    AMEM_BUFFER_A = 0x2050,
    AMEM_ZERO_205C = 0x205C,
    AMEM_ZERO_2060 = 0x2060,
    AMEM_ZERO_2064 = 0x2064,
    AMEM_ZERO_2260 = 0x2260,
    AMEM_BUFFER_B = 0x2264,    /* second handle and buffer */
    AMEM_HANDLE_B = 0x2268
};
#define AMEM_INSTANCE SMALL_DATA(-0x4050)   /* -> the live cache reader */
#define AMEM_ZERO_GLOBAL SMALL_DATA(-0x404C)

/** 802CAAEC PSO3_TAmemCacheRead_AddFile (49 instructions). Adds a file name to the cache list (max 0x80 files, 0x360000 bytes total) unless it is already present. */
void port_TAmemCacheRead_AddFile(CPUState* ctx) {
    const u32 self = ctx->gpr[3], name = ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self; ctx->gpr[28] = name;
    /* room left in the list */
    if ((s32)g_u32(ctx, self + AMEM_FILE_COUNT) < AMEM_MAX_FILES) {
        /* the file must exist and the total must stay within AMEM_MAX_BYTES */
        const s32 size = (s32)guest_call(ctx, PSO3_File_GetSizeByName2, name);
        ctx->gpr[30] = (u32)size;
        if (size > 0) {
            const s32 total = (s32)(g_u32(ctx, self + AMEM_TOTAL_SIZE) + (u32)size);
            ctx->gpr[3] = (u32)total;
            if (!(total > AMEM_MAX_BYTES)) {
                s32 i = 0;
                u32 off = 0;
                /* already listed: nothing to do */
                while (i < (s32)g_u32(ctx, self + AMEM_FILE_COUNT)) {
                    if (guest_call(ctx, SDK_strcmp, name, self + off + AMEM_NAMES) == 0) goto done; /* r3 = 0 */
                    i++;
                    off += AMEM_NAME_SIZE;
                }
                /* append the name and its size */
                guest_call(ctx, SDK_strncpy, self + (g_u32(ctx, self + AMEM_FILE_COUNT) << 6) + AMEM_NAMES, name, AMEM_NAME_SIZE);
                ctx->gpr[3] = g_u32(ctx, self + AMEM_FILE_COUNT);
                g_w32(ctx, self + AMEM_FILE_COUNT, g_u32(ctx, self + AMEM_FILE_COUNT) + 1);
                g_w32(ctx, self + AMEM_TOTAL_SIZE, g_u32(ctx, self + AMEM_TOTAL_SIZE) + (u32)size);
            }
        }
    }
done:
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802CAF94 PSO3_TAmemCacheRead_Dtor (49 instructions). Closes/frees the ADX file handles and buffers, runs the object dtor and frees self if arg4 > 0. */
void port_TAmemCacheRead_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = arg4;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAmemCacheRead); /* lis -0x7fb8; addi 0x1170 */
        g_w32(ctx, AMEM_INSTANCE, 0);
        /* close each ADXF handle and free each buffer that is set */
        if (g_u32(ctx, self + AMEM_HANDLE_A)) {
            guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, self + AMEM_HANDLE_A));
            g_w32(ctx, self + AMEM_HANDLE_A, 0);
        }
        if (g_u32(ctx, self + AMEM_BUFFER_A)) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, self + AMEM_BUFFER_A));
            g_w32(ctx, self + AMEM_BUFFER_A, 0);
        }
        if (g_u32(ctx, self + AMEM_HANDLE_B)) {
            guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, self + AMEM_HANDLE_B));
            g_w32(ctx, self + AMEM_HANDLE_B, 0);
        }
        if (g_u32(ctx, self + AMEM_BUFFER_B)) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, self + AMEM_BUFFER_B));
            g_w32(ctx, self + AMEM_BUFFER_B, 0);
        }
        /* base destructor, then free self when asked */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802CB058 PSO3_TAmemCacheRead_Ctor (39 instructions). Constructs the cache reader: base ctor, vtable, singleton pointer, zeroed fields, mode from global. */
void port_TAmemCacheRead_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* base constructor, vtable, class descriptor and singleton pointer */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, TOBJECT_PARENT));
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAmemCacheRead); /* lis -0x7fb8; addi 0x1170 */
    g_w32(ctx, self + OBJ_CLASS, g_u32(ctx, G_TAMEMCACHEREAD_CLASS_PTR)); /* class descriptor of TAmemCacheRead */
    g_w32(ctx, AMEM_INSTANCE, self);
    /* empty file list, no handles or buffers */
    g_w32(ctx, self + AMEM_FILE_COUNT, 0);
    g_w32(ctx, self + AMEM_TOTAL_SIZE, 0);
    g_w32(ctx, AMEM_ZERO_GLOBAL, 0);
    g_w32(ctx, self + AMEM_BUFFER_A, 0);
    g_w32(ctx, self + AMEM_HANDLE_A, 0);
    g_w32(ctx, self + AMEM_HANDLE_B, 0);
    g_w32(ctx, self + AMEM_BUFFER_B, 0);
    g_w32(ctx, self + AMEM_ZERO_205C, 0);
    g_w32(ctx, self + AMEM_ZERO_48, 0);
    g_w32(ctx, self + AMEM_ZERO_2060, 0);
    g_w32(ctx, self + AMEM_ZERO_2064, 0);
    g_w32(ctx, self + AMEM_ZERO_2260, 0);
    /* the mode depends on the HUD seat */
    if ((s32)g_u32(ctx, G_GAME_HUD_SEAT) >= 4) g_w32(ctx, self + AMEM_MODE, 6);
    else g_w32(ctx, self + AMEM_MODE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    UNLOCKED_MAP_MAX = 0x2A,      /* entries of the id table */
    FIXED_MAP_COUNT = 0x18,       /* entries of the fixed table used outside the battle */
    MAP_ID_MASK = 0x7FFFFFFF,
    SCENARIO_MAP_LIST = 0x84,     /* scenario: -> the map list */
    STK_LIST_CURSOR = 8           /* the list walker's cursor */
};
#define UNLOCKED_MAP_TABLE G_UNLOCKED_MAP_TABLE   /* u32[0x2A]: ids of the unlocked maps */
#define FIXED_MAP_TABLE G_FIXED_MAP_TABLE      /* fixed table of 0x18 maps */

/** 802CBD54 PSO3_Scenario_ListUnlockedMaps (51 instructions). Fills a 0x2A-entry id table with the current scenario's unlocked maps and stores its address to *out; returns the count (0x18 with a fixed table outside the battle). */
void port_Scenario_ListUnlockedMaps(CPUState* ctx) {
    const u32 out = ctx->gpr[3];
    u32 saved_regs[7];
    for (unsigned i = 0; i < 7; i++) saved_regs[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[25] = out;
    u32 count = 0, offset = 0;
    ctx->gpr[27] = 0; ctx->gpr[31] = 0;
    /* in the battle: collect the scenario's unlocked map ids; otherwise return the fixed table */
    if (guest_call(ctx, PSO3_Battle_Is440cEq2) != 0) {
        const u32 scenario = guest_call(ctx, PSO3_Scenario_GetCurrent);
        const u32 total = guest_call(ctx, PSO3_List_GetNodePointerAndValue, g_u32(ctx, scenario + SCENARIO_MAP_LIST), sp + STK_LIST_CURSOR);
        const u32 table = UNLOCKED_MAP_TABLE;
        ctx->gpr[29] = total; ctx->gpr[30] = table; ctx->gpr[26] = 0;
        for (s32 i = 0; i < (s32)total; ) {
            /* keep the id when its unlock card is held */
            const u32 id = g_u32(ctx, g_u32(ctx, sp + STK_LIST_CURSOR)) & MAP_ID_MASK;
            ctx->gpr[28] = id;
            if (guest_call(ctx, PSO3_HasUnlockCard6000, id) != 0) {
                if ((s32)count >= UNLOCKED_MAP_MAX) break;
                g_w32(ctx, table + offset, id);
                count++; offset += 4;
                ctx->gpr[27] = count; ctx->gpr[31] = offset;
            }
            ctx->gpr[3] = g_u32(ctx, sp + STK_LIST_CURSOR);
            i++; ctx->gpr[26] = (u32)i;
            g_w32(ctx, sp + STK_LIST_CURSOR, ctx->gpr[3] + 4);
        }
        ctx->gpr[3] = 0x804F0000u;                   /* lis -0x7fb1 */
        g_w32(ctx, out, UNLOCKED_MAP_TABLE);
    } else {
        count = FIXED_MAP_COUNT;
        ctx->gpr[3] = 0x80420000u;                   /* lis -0x7fbe */
        g_w32(ctx, out, FIXED_MAP_TABLE);
    }
    ctx->gpr[3] = count;
    for (unsigned i = 0; i < 7; i++) ctx->gpr[25 + i] = saved_regs[i];
    port_frame_leave(ctx, 0x30);
}

enum {
    CHAPTER_DATA = 0x1C,           /* -> the chapter file data */
    DECKID_STORY_HERO = 0x2E,      /* deck id used for the hero side */
    DECKID_STORY_DARK = 0x2F       /* deck id used for the dark side */
};
#define VTABLE_SCENARIO_CHAPTER G_VTABLE_SCENARIO_CHAPTER
#define CHAPTER_PATH_BUF G_CHAPTER_PATH_BUF      /* the path built here */
#define CHAPTER_DIR_HERO G_CHAPTER_DIR_HERO      /* "hero_" */
#define CHAPTER_DIR_DARK G_CHAPTER_DIR_DARK      /* "dark_" */
#define CHAPTER_PATH_FORMAT G_CHAPTER_PATH_FORMAT   /* "%s\%s%02d.bin" */

/** 802CC5F4 PSO3_ScenarioChapter_Ctor (53 instructions). Base ctor, sets vtable, builds the chapter file path with sprintf, and if the file exists allocates a buffer, reads it and relocates. Returns self. */
void port_ScenarioChapter_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_SCENARIO_CHAPTER);
    /* chapter path: <dir> + hero_/dark_ + deck number + ".bin" */
    const u32 pathBuf = CHAPTER_PATH_BUF;
    const u32 mode = g_u32(ctx, G_STORY_SIDE_WORD);
    u32 dirStr = CHAPTER_DIR_DARK;
    ctx->gpr[30] = pathBuf;
    if ((s32)mode == 0) dirStr = CHAPTER_DIR_HERO;
    ctx->gpr[31] = dirStr;
    const u32 deck = guest_call(ctx, PSO3_DeckID_Get, (s32)mode == 0 ? DECKID_STORY_HERO : DECKID_STORY_DARK);
    const u32 deckNo = deck + 1;
    ctx->gpr[29] = deckNo;
    const u32 dirName = guest_call(ctx, PSO3_Scenario_GetDirName, deck);
    ctx->cr &= ~0x02000000u;
    guest_call(ctx, SDK_sprintf, pathBuf, CHAPTER_PATH_FORMAT, dirName, dirStr, deckNo);
    /* when the file exists: allocate, read and relocate it */
    const s32 size = (s32)guest_call(ctx, PSO3_File_GetSize_8004D4B4, pathBuf);
    if (size > 0) {
        g_w32(ctx, self + CHAPTER_DATA, guest_call(ctx, PSO3_SysAlloc2_8002C6BC, (u32)size));
        guest_call(ctx, PSO3_File_Read_8004D528, pathBuf, g_u32(ctx, self + CHAPTER_DATA));
        guest_call(ctx, PSO3_ScenarioChapter_Relocate, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum {
    STORYFLAG_PENDING_HERO = 0x1F44,   /* global flags: pending deck id bump, hero side */
    STORYFLAG_PENDING_DARK = 0x1F45,
    STORYFLAG_B_HERO = 0x1F46,         /* cleared together with the pending flag */
    STORYFLAG_B_DARK = 0x1F47
};

/** 802D29C4 PSO3_Deck_AssignIdIfBattleMode2 (49 instructions). In battle mode 2, if the pending global flag is set, clears both flags, bumps the deck id and reassigns it; returns 1 if it did, else 0. */
void port_Deck_AssignIdIfBattleMode2(CPUState* ctx) {
    const u32 entry3 = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (guest_call(ctx, PSO3_Battle_Is440cEq2, entry3) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 side = g_u32(ctx, G_STORY_SIDE_WORD);
        const u32 pending_flag = side == 0 ? STORYFLAG_PENDING_HERO : STORYFLAG_PENDING_DARK;
        const u32 other_flag = side == 0 ? STORYFLAG_B_HERO : STORYFLAG_B_DARK;
        const u32 deck_id = side == 0 ? DECKID_STORY_HERO : DECKID_STORY_DARK;
        ctx->gpr[30] = pending_flag;
        ctx->gpr[29] = other_flag;
        ctx->gpr[31] = deck_id;
        /* only when the pending flag is set */
        if (guest_call(ctx, PSO3_GlobalFlag_TestBool, pending_flag) == 0) {
            ctx->gpr[3] = 0;
        } else {
            /* clear both flags, bump the deck id and reassign it */
            guest_call(ctx, PSO3_GlobalFlag_Assign, pending_flag, 0);
            guest_call(ctx, PSO3_GlobalFlag_Assign, other_flag, 0);
            const u32 cur = guest_call(ctx, PSO3_DeckID_Get, deck_id);
            const u32 next = guest_call(ctx, PSO3_DeckID_Set, deck_id, cur + 1);
            (void)next;
            guest_call(ctx, PSO3_GlobalFlag_AssignDeckId);
            ctx->gpr[3] = 1;
        }
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { DBOSS_STATE = 0xBA, DBOSS_STATE_HIDDEN = 6 };   /* s16 state: 6 = drawn only when Global_Test3fbc says so */
#define DBOSS_SCALE_SRC G_DBOSS_SCALE_SRC           /* vec3 copied to DBOSS_SCALE_VEC once */
#define DBOSS_SCALE_VEC G_DBOSS_SCALE_VEC           /* vec3: the model scale */
#define DBOSS_SCALE_READY SMALL_DATA(-0x3D43) /* byte: DBOSS_SCALE_VEC is set */
#define DBOSS_Y_READY SMALL_DATA(-0x3D3C)     /* byte: DBOSS_Y_OFFSET is set */
#define DBOSS_Y_OFFSET SMALL_DATA(-0x3D40)    /* f32 y offset (-0.0) */

/** 802E13F4 PSO3_TCFigureDBoss_DrawModel (49 instructions). One-time init of a scale vector and Y offset, then draws the creature model translated and scaled. */
void port_TCFigureDBoss_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* one-time init of the scale vector */
    if ((s8)g_u8(ctx, DBOSS_SCALE_READY) == 0) {
        const u32 src = DBOSS_SCALE_SRC;
        const u32 x = g_u32(ctx, src), y = g_u32(ctx, src + 4), z = g_u32(ctx, src + 8);
        g_w32(ctx, DBOSS_SCALE_VEC, x);
        g_w32(ctx, DBOSS_SCALE_VEC + 4, y);
        g_w32(ctx, DBOSS_SCALE_VEC + 8, z);
        g_w8(ctx, DBOSS_SCALE_READY, 1);
    }
    /* one-time init of the y offset */
    if ((s8)g_u8(ctx, DBOSS_Y_READY) == 0) {
        const float value = g_f32(ctx, F32_NEG_ZERO);
        set_fpr(ctx, 0, value);
        g_w8(ctx, DBOSS_Y_READY, 1);
        write_f32(ctx, DBOSS_Y_OFFSET, ctx->fpr[0]);
    }
    /* state 6 is drawn only when the global test passes */
    int skip = 0;
    if (g_s16(ctx, self + DBOSS_STATE) == DBOSS_STATE_HIDDEN) {
        if (guest_call(ctx, PSO3_Global_Test3fbc) == 0) skip = 1;
    }
    /* draw: push matrix, translate by (0, y offset, 0), scale, draw the motion, pop */
    if (!skip) {
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        set_fpr(ctx, 1, g_f32(ctx, F32_ZERO_328C));
        set_fpr(ctx, 2, g_f32(ctx, DBOSS_Y_OFFSET));
        ctx->fpr[3] = ctx->fpr[1];
        guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        guest_call(ctx, PSO3_Nj_ScaleV_80388228, DBOSS_SCALE_VEC);
        guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionWithTexlist, self);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum {
    SEPROP_TIMER = 0x10,       /* f32 timer */
    SEPROP_PERIOD = 0x20D0,    /* the timer wraps every 8400 ticks for the second sound */
    STK_FCTIW = 8,             /* fctiwz result (high word, then low word at +4) */
    STK_CONV = 0x10            /* int-to-double staging */
};
#define SE_SEPROP_KEYED 0x40049400u
#define SE_SEPROP_BEAT 0x40049401u
#define INT_TO_DOUBLE_BIAS_B G_INT_TO_DOUBLE_BIAS_B   /* f64 2^52 + 2^31 */

/** 802E2B78 PSO3_StageComp_SEProp_Update (50 instructions). Advances the timer at +0x10, plays a keyed sound, and plays a second sound when the timer (as an int) modulo 0x20D0 is below a threshold. */
void port_StageComp_SEProp_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* advance the timer by 70.0 and play the keyed sound */
    double f0 = g_f32(ctx, F32_70_0);
    const double t0 = g_f32(ctx, self + SEPROP_TIMER);
    set_fpr(ctx, 1, t0);
    f0 = (float)(t0 + f0);
    set_fpr(ctx, 0, f0);
    write_f32(ctx, self + SEPROP_TIMER, f0);
    guest_call(ctx, PSO3_SE_PlayKeyed_80130424, SE_SEPROP_KEYED, self, 0, 0, 0);
    /* (timer + 1050 + 1100) as an int, modulo SEPROP_PERIOD, converted back to a float */
    const double c1 = g_f32(ctx, F32_1050_0);
    f0 = g_f32(ctx, self + SEPROP_TIMER);
    const double c2 = g_f32(ctx, F32_1100_0);
    f0 = (float)(c1 + f0);
    const double bias = read_f64(ctx, INT_TO_DOUBLE_BIAS_B);
    set_fpr(ctx, 1, c1); ctx->fpr[1] = bias; ctx->fpr[2] = c2;
    g_w32(ctx, sp + STK_CONV, DOUBLE_2_52_HI);
    f0 = (float)(c2 + f0);
    const double thr = g_f32(ctx, F32_70_0);
    set_fpr(ctx, 2, thr);
    u64 bits = 0;
    if (!ppc_fctiw(ctx, f0, true, &bits)) bits = 0; /* CHECK: fctiwz refused case (invalid-operation path) not modelled */
    g_w32(ctx, sp + STK_FCTIW, (u32)(bits >> 32));
    g_w32(ctx, sp + STK_FCTIW + 4, (u32)bits);
    const u32 val = g_u32(ctx, sp + STK_FCTIW + 4);
    ctx->gpr[3] = val;
    ctx->gpr[4] = SEPROP_PERIOD;
    const s32 q = port_div((s32)val, SEPROP_PERIOD);
    const s32 rem = (s32)val - (s32)((u32)q * (u32)SEPROP_PERIOD);
    ctx->gpr[0] = (u32)rem ^ 0x80000000u;
    g_w32(ctx, sp + STK_CONV + 4, ctx->gpr[0]);
    const double cur = read_f64(ctx, sp + STK_CONV);
    const double diff = (float)(cur - bias);
    set_fpr(ctx, 0, diff);
    /* play the second sound while the remainder is below 70.0 */
    if (thr > diff) {
        guest_call(ctx, PSO3_SE_Play_80130608, SE_SEPROP_BEAT, 0, 0, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { STK_BLOCKREC = 8 };   /* record: s16 id at +0, field at +4 */
#define BLOCK_FILE_HANDLE G_BLOCK_FILE_HANDLE   /* -> the file handle used for the read */

/** 802E55B0 PSO3_File_ReadBlockToAram_ThunkB (29 instructions). Builds a small record on the stack (sentinels, 16-bit id, field) and calls File_ReadBlockToAram with the global handle; returns 0 when there is no handle. */
void port_File_ReadBlockToAram_ThunkB(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[27] = a3; ctx->gpr[28] = a4; ctx->gpr[29] = a5; ctx->gpr[30] = a6; ctx->gpr[31] = a7;
    /* no handle: nothing to read */
    if (g_u32(ctx, BLOCK_FILE_HANDLE) == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* fill the record (sentinels, 16-bit id, field) and read the block */
        guest_call(ctx, PSO3_Record_InitSentinels2, sp + STK_BLOCKREC);
        g_w16(ctx, sp + STK_BLOCKREC, a3);
        const u32 handle = g_u32(ctx, BLOCK_FILE_HANDLE);
        g_w32(ctx, sp + STK_BLOCKREC + 4, a4);
        guest_call(ctx, PSO3_File_ReadBlockToAram, handle, sp + STK_BLOCKREC, a5, a6, a7);
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

enum { AICHAIN_DATA = 0x1C, AICHAIN_COUNT = 4 };   /* file object: -> loaded data; data: s16 chain count */
#define VTABLE_AICHAINFILE G_VTABLE_AICHAINFILE

/** 8030EC68 PSO3_TAIChainFile_Dtor (29 instructions). Sets the vtable, frees the buffer at +0x1c, runs the base TObject dtor and frees the object when the delete flag is positive; returns self. */
void port_TAIChainFile_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_AICHAINFILE); /* lis -0x7fb7; addi -0x5dd0 */
        /* free the loaded data, then the base destructor; free self when asked */
        const u32 buf = g_u32(ctx, self + AICHAIN_DATA);
        if (buf) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buf);
            g_w32(ctx, self + AICHAIN_DATA, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030ECDC PSO3_TAIChainFile_CtorLoad (31 instructions). Constructs the object, then loads and relocates the AI chain file given as arg 5 (when it has data). */
void port_TAIChainFile_CtorLoad(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], file = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = file;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4, file);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_AICHAINFILE);
    g_w32(ctx, self + AICHAIN_DATA, 0);
    /* an existing file is read into a new buffer and relocated */
    const s32 size = (s32)guest_call(ctx, PSO3_File_GetSize_8004D4B4, file);
    if (size <= 0) {
        ctx->gpr[3] = self;
    } else {
        const u32 buffer = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, (u32)size);
        g_w32(ctx, self + AICHAIN_DATA, buffer);
        guest_call(ctx, PSO3_File_Read_8004D528, file, g_u32(ctx, self + AICHAIN_DATA));
        guest_call(ctx, PSO3_AIChainFile_Relocate, g_u32(ctx, self + AICHAIN_DATA));
        ctx->gpr[3] = self;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030EEC8 PSO3_AIChainFile_Relocate (45 instructions). Turns the offset table into pointers (0xFFFFFFFF -> 0), then relocates each non-null chain. */
void port_AIChainFile_Relocate(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* the chains follow the offset table (count * 4 + 8 bytes) */
    const u32 base = self + (u32)((s32)(s16)g_u16(ctx, self + AICHAIN_COUNT) * 4) + 8;
    ctx->gpr[31] = base;
    /* offset table -> pointers */
    u32 p = guest_call(ctx, PSO3_Object_GetAt8C, self);
    for (s32 i = 0; i < (s32)(s16)g_u16(ctx, self + AICHAIN_COUNT); i++) {
        const u32 v = g_u32(ctx, p);
        if (v + 0x10000u == 0xFFFFu) g_w32(ctx, p, 0);
        else g_w32(ctx, p, v + base);
        p += 4;
    }
    /* relocate every chain that exists */
    p = guest_call(ctx, PSO3_Object_InitDefault, self);
    ctx->gpr[30] = p;
    for (s32 j = 0; j < (s32)(s16)g_u16(ctx, self + AICHAIN_COUNT); j++) {
        const u32 chain = g_u32(ctx, p);
        ctx->gpr[3] = chain;
        if (chain) guest_call(ctx, PSO3_AIChain_Relocate, chain);
        p += 4;
        ctx->gpr[30] = p;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}
