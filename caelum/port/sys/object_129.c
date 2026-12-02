/* Hot-function batch129 (2026-11-27 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch129.md). */
#include "port.h"
#include "layout.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* guest addresses spelled out (tables and vtables of the ported classes) */
#define TRECORDBUFFER_VTABLE     G_TRECORDBUFFER_VTABLE
#define TRESOURCEBASE_VTABLE     G_TRESOURCEBASE_VTABLE
#define TADXFILEHANDLE_VTABLE    G_TADXFILEHANDLE_VTABLE
#define CARDIO_QUERY_INFO        0x803A502Cu
#define CONFIRM_CAM_POS_SRC      G_CONFIRM_CAM_POS_SRC
#define CONFIRM_CAM_DIR_SRC      G_CONFIRM_CAM_DIR_SRC
#define BOMA_TABLES              G_BOMA_KEYTRACKS_A
#define LAPPY_MODEL_TABLE        G_LAPPY_MODEL_TABLE
#define LAPPY_CLEAR_TABLE        G_LAPPY_CLEAR_TABLE
#define MOJA_MODEL_TABLE         G_MOJA_MODEL_TABLE
#define MOJA_CLEAR_TABLE         G_MOJA_CLEAR_TABLE
#define FIG_TABLE_6A88           G_FIG_TABLE_6A88
#define FIG_TABLE_6A9C           G_FIG_TABLE_6A9C
#define SHARK_TABLES             G_SHARK_TABLES
#define WOLF_MODEL_TABLE         G_WOLF_MODEL_TABLE
#define WOLF_CLEAR_TABLE         G_WOLF_VARIANT_COUNTS
#define DECK_MODULE_TABLE        G_MODULE_TABLE
#define TWOBUF_MODEL_TABLE       G_TWOBUF_MODEL_TABLE
#define TWOBUF_OBJ_TABLE         G_TWOBUF_OBJ_TABLE
#define RECENT_PLAYER_TABLE      G_RECENT_PLAYER_TABLE
#define CHRSEL_UI_BASE           G_MPCS_SLOT_TABLE
#define AEMPC_TEXT_TABLE_B       G_AEMPC_TEXT_TABLE_B
#define AEMPC_LAYER_TABLE        G_AEMPC_LAYER_TABLE
#define AEMPC_TEXT_TABLE_A       G_AEMPC_TEXT_TABLE_A
#define AEMPC_PACKAGE_RES        G_AEMPC_PACKAGE_RES
/* small-data globals (r13 + offset) */
#define GLOBAL_OBJ305D10             SMALL_DATA(-0x3AD8)
#define GLOBAL_BUFFERS8C_OBJ         G_GLOBAL_BUFFERS8C_OBJ
#define GLOBAL_BUFFERS8C_MODEL2      G_GLOBAL_BUFFERS8C_MODEL2
#define GLOBAL_CHRSEL_4160           SMALL_DATA(-0x4160)
#define GLOBAL_CHRSEL_4164           SMALL_DATA(-0x4164)
#define GLOBAL_CHRSEL_4168           SMALL_DATA(-0x4168)
#define GLOBAL_CHRSEL_416C           SMALL_DATA(-0x416C)
#define GLOBAL_5404_FIELD118         G_GLOBAL_5404_FIELD118
#define GLOBAL_TWOBUF_COUNT          SMALL_DATA(-0x42CC)
#define GLOBAL_TWOBUF_42D0           SMALL_DATA(-0x42D0)
#define GLOBAL_BUFFER_434C           SMALL_DATA(-0x434C)
#define GLOBAL_BUFFER_4350           SMALL_DATA(-0x4350)
#define GLOBAL_THINKING_INSTANCE     SMALL_DATA(-0x4460)
#define GLOBAL_DECK_MODULES_4540     G_MODULES_INIT_DONE
#define GLOBAL_WOLF_4554             G_WOLF_INSTANCE_COUNT
#define GLOBAL_WOLF_MODEL            G_SD_WOLF_FIGDATA
#define GLOBAL_SHARK_45CC            G_GLOBAL_SHARK_45CC
#define GLOBAL_SHARK_MODEL           G_SHARK_SHARED_MODEL
#define GLOBAL_FIG_45EC              G_GAME_RIRI_NODE_ANGLE
#define GLOBAL_FIG_45F0              G_GAME_RIRI_NODE_INDEX
#define GLOBAL_FIG_45F4              G_GLOBAL_FIG_45F4
#define GLOBAL_FIG_45F8              G_GLOBAL_FIG_45F8
#define GLOBAL_MOJA_4674             G_GLOBAL_MOJA_4674
#define GLOBAL_MOJA_MODEL            G_GLOBAL_MOJA_MODEL
#define GLOBAL_LAPPY_46AC            G_GLOBAL_LAPPY_46AC
#define GLOBAL_LAPPY_MODEL           G_GLOBAL_LAPPY_MODEL
#define GLOBAL_CLAW_MODEL            G_GLOBAL_CLAW_MODEL
#define GLOBAL_BOMA_MODEL            G_GLOBAL_BOMA_MODEL
#define GLOBAL_PLYPLT_INSTANCE       SMALL_DATA(-0x4990)
#define GLOBAL_WINDOW_FLAG           G_SESSION_STATE
#define GLOBAL_DEVICE_STATUS         SMALL_DATA(-0x5814)
#define GLOBAL_RESOURCE_CURRENT      SMALL_DATA(-0x5AB0)
#define GLOBAL_AEMPC_TYPE_WORD       SMALL_DATA(-0x67D0)
#define GLOBAL_PLYPLT_TYPE_WORD      SMALL_DATA(-0x71F0)
#define GLOBAL_ADCONF_TYPE_WORD      SMALL_DATA(-0x7348)
#define GLOBAL_WINDOW_MODE           G_SESSION_MODE
#define GLOBAL_TECFOIE_TYPE_WORD     SMALL_DATA(-0x7878)

/* ---- field offsets / stack slots / constants (prefix = the class or topic; only used in this file) ---- */
enum {
    TOBJ_VTABLE = 0x18,                 /* TObject-derived objects: the vtable pointer */
    LAYOUT_EMBEDDED_ELEM = 0x1C,        /* a layout object embeds its text/draw element at +0x1C */
    /* the small packet / slot list (Slot_RemoveAndReset) */
    SLOTLIST_ENTRIES = 0x28,            /* word table of 11 entries */
    SLOTLIST_SELECTED = 0x54,           /* u8 selection index (0xFF = none), then 3 bytes cleared with it */
    /* bit-set object (Bits32_*): entry table + optional order list + flag word */
    BITSET_ENTRIES = 0x04,              /* -> entries of 8 bytes, +4 = method pointer */
    BITSET_ORDER = 0x08,                /* -> optional byte list remapping the entry order (the buffer freed by the dtor) */
    BITSET_FLAGS = 0x0C,                /* flag word, bit 0 = entries are live */
    /* resource / file-handle base objects */
    RESOURCE_VTABLE = 0x14,             /* the vtable pointer of this family sits at +0x14 */
    RESOURCE_FLAGS = 0x1C,              /* flag word, bit 4 = the current resource */
    /* misc stack slots */
    STK_INFO_BYTE = 0x08,               /* 1-byte device info buffer (CARDIO_QUERY_INFO) */
    CALLBACK2_BELOW = 0x22CC,           /* the callback pointer sits this far below (object + 0x10000) */
    /* TTecFoie */
    TECFOIE_OWNER = 0x1C,               /* -> the owner object */
    TECFOIE_OWNER_ID = 0xC8,            /* u16 copied from the owner */
    /* TAdMultiConfirmGC: stack locals of SetupCamera and object fields of the window */
    STK_TMP_DIR = 0x08,                 /* Vec3 local: direction constant */
    STK_TMP_POS = 0x14,                 /* Vec3 local: position constant */
    STK_CAM_SOURCE = 0x20,              /* the camera source parameter block */
    CAMSRC_MODE = 0x14,                 /* u32 mode word (0x36C1) */
    CAMSRC_POS = 0x1C,                  /* Vec3 */
    CAMSRC_DIR = 0x28,                  /* Vec3 */
    ADCONF_PAD_COUNT = 0x20,            /* number of listed pads */
    ADCONF_PAD_LIST = 0x24,             /* u32[4]: the listed pad indices */
    ADCONF_LAYOUT = 0x34,               /* -> the confirm layout (TCCAdAeMultiPlyConfirm) */
    ADCONF_PANELS = 0x38,               /* u32[4]: one status panel per listed pad */
    /* deck-card module table: 24-byte entries */
    DECKMOD_TERM = 0x04,                /* term function */
    DECKMOD_END = 0x08,                 /* 0 ends the table */
    DECKMOD_COUNT = 0x10,               /* s32 init count */
    DECKMOD_STRIDE = 0x18,
    /* Battle_AddAtkGauge: the battle object's fields are named in layout.h (SERVER_*) */
    STK_LEVEL = 0x08,                   /* s32 gauge level in/out of the ability multiplier */
    ASSIST_GAUGE_BOOST = 0x2A,          /* assist effect code: +50% gauge gain */
    ATKGAUGE_PER_COUNT = 0x60,          /* gauge limit = count * 0x60 */
    ATKGAUGE_STEP = 0x0C,               /* gauge level = gauge / (count * 12) */
    /* Card_IsProtectedFromDestruction (self = the assist-style list: vtable +0x18, players +0x1C, ability entries +0x2C) */
    PROT_VT = 0x18,
    PROT_VT_GET_ID = 0x18,              /* vtable method: the card id of the list */
    PROT_VT_GET_RECORD = 0x1C,          /* vtable method: the card record for an id */
    PROT_PLAYERS = 0x1C,                /* u32[4]: the player objects */
    PROT_PLAYER_FLAGS = 0x08,           /* player: flag word */
    PROT_PLAYER_FLAG_100 = 0x100,
    PROT_ENTRIES = 0x2C,                /* u32[4]: ability entry per slot (+0x70 + 0x10*k: eight more) */
    PROT_ABILITY_ID = 0x46,             /* ability queried */
    STK_QUERY_OUT = 0x08,               /* query out buffer */
    STK_QUERY_RESULT = 0x10,            /* s16 result inside it */
    /* RecentOpponents_Update (self = the battle UI object) */
    RECENT_LIST = 0x1FD4,               /* two 28-byte records: id word + name */
    RECENT_NAME = 0x1FD8,               /* name inside a record */
    RECENT_LIST_PREV = 0x200C,          /* backup of the whole list */
    RECENT_LIST_SIZE = 0xE0,
    RECENT_RECORD_SIZE = 0x1C,
    RECENT_NAME_LEN = 0x18,
    CLIENT_TEAM = 0x10,                 /* CardClient: team id */
    STK_LIST_COPY = 0x08,               /* stack buffer for the list copy */
    /* LoadSlotsFromFile_WithPadCount: 4-entry slot table on the stack */
    STK_SLOT_VALUES = 0x08,             /* s32[4]: clamped table value or -1 */
    STK_SLOT_PAD_DELTA = 0x10,          /* the pad-index array follows 0x10 bytes after the values */
    STK_PAD_COUNT = 0x28,               /* assigned pad count */
    WINDOW_MODE_WORD = 0x2C,            /* the window's mode (0 / 1) */
    /* TCCAdAeMultiPlyConfirm */
    AEMPC_PACKAGE = 0x60,               /* -> the AE package */
    AEMPC_LAYERS = 0x64,                /* u32[3]: the three AE layers */
    AEMPC_DRAW_LAYOUT = 0x68,           /* -> layout whose element gets the draw callbacks */
    AEMPC_TEXT_LAYOUT = 0x6C,           /* -> layout whose element gets the texts */
    AEMPC_VARIANT = 0x70,               /* 0..3 */
    AEMPC_TEXT_SLOT0 = 0x74,            /* four 16-byte text slots: +0 text, +4 colour, +8 mode */
    AEMPC_TEXT_SLOT1 = 0x84,
    AEMPC_TEXT_SLOT2 = 0x94,
    AEMPC_TEXT_SLOT3 = 0xA4,
    AEMPC_SLOT_COLOR = 0x04,
    AEMPC_SLOT_MODE = 0x08,             /* the slot's mode word */
};

/* Names shared with other port files (same value, same class). */
enum {
    OBJ_CLASS_ID = 0x00,                /* every game object: class id word */
    MENUSEQ_STATE = 0x34,               /* TCCMenuSeqBase: menu state */
    BOMA_TABLE_KEYTRACKS_A = 0x00,      /* 6-word tables at G_BOMA_KEYTRACKS_A: +0x00 key tracks of motion 3 */
    BOMA_TABLE_KEYTRACKS_B = 0x18,      /* ... +0x18 key tracks of motion 4 */
    BOMA_TABLE_MODELS = 0x30,           /* ... +0x30 per-variant models */
    SHARK_TABLE_A = 0x00,               /* 6-word tables at G_SHARK_TABLES: +0x00 / +0x18 owned pointers */
    SHARK_TABLE_B = 0x18,
    SHARK_TABLE_MODELS = 0x30,          /* ... +0x30 per-variant models */
    SHARK_TABLE_CLEARED = 0x48          /* ... +0x48 cleared with the others */
};

/* helper from draft 1 */
/* SetTextBoxed on the layout element embedded at (node + 0x1C) of the object's field 0x6C (null node -> element 0). */
static void h129_g1_text(CPUState* ctx, u32 self, u32 table_entry, u32 text_slot) {
    u32 node = g_u32(ctx, self + AEMPC_TEXT_LAYOUT);
    if (node) node += LAYOUT_EMBEDDED_ELEM;
    guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, node, table_entry, text_slot);
}

/* SetDrawCallback(field 0x68 + 0x1C, id, 0x802A5618, index)  (lis -0x7fd6; addi 0x5618) */
static void h129_g1_draw(CPUState* ctx, u32 self, u32 id, u32 index) {
    const u32 layout = g_u32(ctx, self + AEMPC_DRAW_LAYOUT);
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, layout + LAYOUT_EMBEDDED_ELEM, id, PSO3_TCCAdAeMultiPlyConfirm_DrawChar, index);
}

/** 800258FC PSO3_Slot_RemoveAndReset (25 instructions). Removes entry `slot` from the 11-entry word table at +0x28 of the
 * object (shifts the following entries down through the 0x8038CF18 word-copy helper when slot < 11), then resets the
 * selection bytes: +0x54 = 0xFF, +0x55..+0x57 = 0. Arguments: r3 = object, r4 = slot (signed). Returns -1 in r3. */
void port_Slot_RemoveAndReset(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    /* shift the entries after `slot` down by one word (only for a valid slot below 11) */
    if ((s32)slot < 0xB) {
        const u32 dest = self + (slot << 2) + SLOTLIST_ENTRIES;         /* table entry `slot` (the table starts at +0x28) */
        const u32 count = (0xBu - slot) & 0x3FFFFFFFu;      /* words to move */
        guest_call(ctx, 0x8038CF18u, dest, dest + 4, count);
    }
    /* reset the selection: index 0xFF = none, the three following bytes cleared */
    ctx->gpr[3] = 0xFFFFFFFFu;
    g_w8(ctx, self + SLOTLIST_SELECTED, 0xFF);
    g_w8(ctx, self + SLOTLIST_SELECTED + 1, 0);
    g_w8(ctx, self + SLOTLIST_SELECTED + 2, 0);
    g_w8(ctx, self + SLOTLIST_SELECTED + 3, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800259C4 PSO3_Net_SendSmallPacket (30 instructions). Finds a free slot in the small-packet list (self, slots 0..11,
 *  entries at +0x28 + 4*slot, free = first byte -1); when one exists it stores the four bytes plus a flag value
 *  (arg 8, shifted into byte 3) through PSO3_Slot_SetBytes and sets bit 0 of self[0]. Returns r3 = the slot index
 *  when the list is full, else the value PSO3_Slot_SetBytes returned. */
void port_Net_SendSmallPacket_h129(CPUState* ctx) {
    const u32 self = ctx->gpr[3], b0 = ctx->gpr[4], b1 = ctx->gpr[5], b2 = ctx->gpr[6], b3 = ctx->gpr[7], flag = ctx->gpr[8];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* the original keeps its arguments in r26..r31 across the calls */
    ctx->gpr[27] = b0; ctx->gpr[26] = self; ctx->gpr[28] = b1;
    ctx->gpr[29] = b2; ctx->gpr[30] = b3; ctx->gpr[31] = flag;
    /* look for a free slot (first byte -1) */
    const u32 slot = guest_call(ctx, PSO3_List_FindFreeSlot, self, 0);
    /* a slot was found: store the bytes there and flag the list as changed (bit 0) */
    if ((s32)slot < 0xC) {
        guest_call(ctx, PSO3_Slot_SetBytes, self, slot, b0, b1, b2, b3, flag);
        g_w32(ctx, self, g_u32(ctx, self) | 1);
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8002A3B0 PSO3_Object_ResetAndUpdate (15 instructions). Runs the Vt8046ca58 constructor on the object, then
 *  sets its field 0x834 to 0 and calls the object's virtual update (Object_Set834AndUpdate). Returns the object. */
void port_Object_ResetAndUpdate(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* base constructor first, then the virtual update with field 0x834 = 0 */
    guest_call(ctx, PSO3_Vt8046ca58_Ctor, self);
    guest_call(ctx, PSO3_Object_Set834AndUpdate, self, 0);         /* PSO3_Object_Set834AndUpdate(self, 0) */
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8003D5F0 PSO3_TRecordBuffer_Dtor (22 instructions). Destructor: sets the vtable (0x80436C28),
 *  runs the TAttackTrace destructor and frees the block when arg4 (signed 16 bit) is positive. Returns the object. */
void port_TRecordBuffer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        /* back to this class's vtable, then destroy the base part, then free when asked to */
        g_w32(ctx, self + TOBJ_VTABLE, TRECORDBUFFER_VTABLE);      /* lis -0x7fbd; addi 0x6c28 */
        guest_call(ctx, PSO3_TAttackTrace_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8003E690 PSO3_OwnedPtr_Dtor (21 instructions). Destructor of a holder that owns one heap block: frees the block
 * pointed to by the first word and clears it, then frees the holder itself when the delete flag (r4, signed 16 bit) is
 * positive. Arguments: r3 = holder (may be 0), r4 = delete flag. Returns the holder. */
void port_OwnedPtr_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        /* free the owned block and clear the pointer, then the holder when the delete flag says so */
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self));     /* PSO3_OperatorDelete(block) */
        ctx->gpr[3] = 0;
        g_w32(ctx, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self); /* PSO3_SysFree(holder) */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8004CC6C PSO3_SysFreeIfNotNull_Thunk4 (8 instructions). Tail thunk: frees the pointer in r3 through
 *  PSO3_SysFreeIfNotNull (r3 is passed through unchanged). */
void port_SysFreeIfNotNull_Thunk4(CPUState* ctx) {
    const u32 ptr = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, ptr);
    port_frame_leave(ctx, 0x10);
}

/** 8006A19C PSO3_Bits32_ClearAndNot (42 instructions). When flag bit 0 (word at +0x0C) is set: walks the entry table
 * from the last entry (count at +0) down to 0, calling the method stored at +4 of every entry that has one (entries are
 * 8 bytes at pointer +4; an optional byte index list at +8 remaps the entry order), then clears flag bit 0. Argument:
 * r3 = object. Returns r3 of the last call (Flags_AndNot returns the flag word address) or the bit-test result 0. */
void port_Bits32_ClearAndNot(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    /* only when the flag bit 0 is set: call every entry's method, last entry first */
    ctx->gpr[29] = self;
    ctx->gpr[4] = 1;
    ctx->gpr[3] = guest_call(ctx, PSO3_Bits32_Test_8001968C, self + BITSET_FLAGS, 1);   /* PSO3_Bits32_Test(flags, 1) */
    if (ctx->gpr[3] != 0) {
        s32 i = (s32)(g_u32(ctx, self) - 1);
        u32 off = (u32)i << 3;
        ctx->gpr[30] = (u32)i;
        ctx->gpr[31] = off;
        /* walk the entries downwards; the optional byte list in BITSET_ORDER remaps the order */
        while (i >= 0) {
            u32 method, a3, a4;
            const u32 order = g_u32(ctx, self + BITSET_ORDER);
            if (order != 0) {
                const u32 index = g_u8(ctx, order + (u32)i);
                a4 = g_u32(ctx, self + BITSET_ENTRIES);
                a3 = index << 3;                             /* r3 as the original leaves it for the callee */
                method = g_u32(ctx, a4 + a3 + 4);
            } else {
                a3 = g_u32(ctx, self + BITSET_ENTRIES);
                a4 = ctx->gpr[4];                            /* CHECK: r4 is whatever the previous callee left (1 on the first pass) */
                method = g_u32(ctx, a3 + off + 4);
            }
            ctx->gpr[3] = a3;
            ctx->gpr[4] = a4;
            ctx->gpr[12] = method;
            if (method != 0) {
                ctx->ctr = method;
                guest_call(ctx, method, a3, a4);
            }
            i -= 1;
            off -= 8;
            ctx->gpr[30] = (u32)i;
            ctx->gpr[31] = off;
        }
        /* all done: clear the flag bit */
        ctx->gpr[3] = guest_call(ctx, PSO3_Flags_AndNot_8001967C, self + BITSET_FLAGS, 1);   /* PSO3_Flags_AndNot(flags, 1) */
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8006A2EC PSO3_Bits32_ClearAndDelete (20 instructions). Destructor of a bit-set object: if self is not null, runs
 * Bits32_ClearAndNot(self), frees the buffer at self+8, and frees self itself when the (signed 16-bit) flags argument is
 * positive. Arguments: r3 = self, r4 = delete flags. Returns self. */
void port_Bits32_ClearAndDelete(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        guest_call(ctx, PSO3_Bits32_ClearAndNot, self, flags);
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self + BITSET_ORDER));        /* PSO3_OperatorDelete(buffer) */
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);    /* PSO3_SysFree(self) */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006AFD0 PSO3_TResourceBase_Dtor (30 instructions). Sets the base vtable (0x8043EB7C), clears the global
 * resource pointer at r13-0x5AB0 when flag bit 4 of the flags word at +0x1C is set, runs the file-handle base
 * destructor (0x8006B32C, delete flag 0) and frees the object when r4 (signed 16 bit) > 0. Returns the object. */
void port_TResourceBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + RESOURCE_VTABLE, TRESOURCEBASE_VTABLE /* lis -0x7fbc; addi -0x1484 */);
        ctx->gpr[4] = TRESOURCEBASE_VTABLE;
        /* flag bit 4: this object is the current resource, so forget the global pointer */
        if (guest_call(ctx, PSO3_Bits32_Test_8001968C, self + RESOURCE_FLAGS, 4) != 0)
            g_w32(ctx, GLOBAL_RESOURCE_CURRENT, 0);
        guest_call(ctx, PSO3_TAdxFileHandle_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8006B32C PSO3_TAdxFileHandle_Dtor (23 instructions). Scalar deleting destructor: resets the vtable word, closes the
 *  file, frees the owned buffer, and frees the object itself when the delete flag (arg4, signed 16 bit) is positive.
 *  Returns the object pointer. */
void port_TAdxFileHandle_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + RESOURCE_VTABLE, TADXFILEHANDLE_VTABLE /* lis -0x7fbc; addi -0x1474 */);
        guest_call(ctx, PSO3_TAdxFileHandle_CloseFile, self, 0x80440000u /* r4 = lis -0x7fbc */);
        guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, self));
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80098C1C PSO3_TAdEnterSerialAccessGC_ParseU32Hex_Thunk (9 instructions). Fetches the global at 0x80098C40's result and
 *  hands it to TAdEnterSerialAccessGC_ParseU32Hex; returns that function's result. */
void port_TAdEnterSerialAccessGC_ParseU32Hex_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 addr = guest_call(ctx, PSO3_Global_GetAddr468b90);
    guest_call(ctx, PSO3_TAdEnterSerialAccessGC_ParseU32Hex, addr);
    port_frame_leave(ctx, 0x10);
}

/** 800A3800 PSO3_CheckDevicePresent (21 instructions). Calls the device query 0x803A502C with a 1-byte result buffer;
 *  returns 1 only when the query succeeded (returned 0) and the byte is exactly 1, else 0. */
void port_CheckDevicePresent(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, CARDIO_QUERY_INFO, sp + STK_INFO_BYTE) != 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 value = g_u8(ctx, sp + STK_INFO_BYTE);
        ctx->gpr[0] = value;
        if (value == 0) ctx->gpr[3] = 0;
        else ctx->gpr[3] = (value == 1) ? 1 : 0;   /* subfic r0,r0,1; cntlzw; srwi 5 */
    }
    port_frame_leave(ctx, 0x10);
}

/** 800A38B0 PSO3_Record_ClearBlockAlt (66 instructions). When bit 0 of the halfword at r13-0x5814 is set: zeroes the
 * 0x26C-byte record (memset), reads the card/slot info into a stack buffer through 0x803A502C (error -> return 0),
 * stores its first byte in +4 and clears each sub-block of the record through the 0x803A4xxx/0x803A5xxx helpers
 * (the 0x204 block is cleared twice, as in the original). Argument: r3 = record. Returns 0. */
void port_Record_ClearBlockAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[31] = self;
    if ((g_u16(ctx, GLOBAL_DEVICE_STATUS) & 1) == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* wipe the whole record, then ask the device for its info byte */
        guest_call(ctx, SDK_memset, self, 0, 0x26C);               /* memset(record, 0, 0x26C) */
        if (guest_call(ctx, CARDIO_QUERY_INFO, sp + STK_INFO_BYTE) != 0) {
            ctx->gpr[3] = 0;
        } else {
            g_w32(ctx, self + 4, g_u8(ctx, sp + STK_INFO_BYTE));
            /* clear each sub-block of the record with its own helper (offset, then size where it has one) */
            guest_call(ctx, 0x803A50FCu, self + 0xA8);
            guest_call(ctx, 0x803A51D8u, self + 0xAC);
            guest_call(ctx, 0x803A52B4u, self + 0xBC);
            guest_call(ctx, 0x803A5390u, self + 0xC4, 0x40);
            guest_call(ctx, 0x803A54D4u, self + 0x144, 0x20);
            guest_call(ctx, 0x803A560Cu, self + 0x164, 0x40);
            guest_call(ctx, 0x803A587Cu, self + 0x1A4, 0x40);
            guest_call(ctx, 0x803A59B4u, self + 0x1E4, 0x20);
            guest_call(ctx, 0x803A5AECu, self + 0x204, 0x20);
            guest_call(ctx, 0x803A5AECu, self + 0x204, 0x20);
            guest_call(ctx, 0x803A5C24u, self + 0x244);
            guest_call(ctx, 0x803A4738u, self + 8, 0x80);
            guest_call(ctx, 0x803A4870u, self + 0x88, 0x20);
            guest_call(ctx, 0x803A49A8u, self + 0xB4);
            guest_call(ctx, 0x803A4A6Cu, self + 0xB8);
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800F0C30 PSO3_Object_InvokeCallback2 (13 instructions). Calls the function pointer stored at (self + 0x10000 - 0x22CC)
 *  with r3 = self + 0x10000 when it is not null. Returns the callback's r3 (or self + 0x10000 when there is no callback). */
void port_Object_InvokeCallback2(CPUState* ctx) {
    const u32 base = ctx->gpr[3] + 0x10000u;       /* addis r3, r3, 1 */
    port_frame_enter(ctx, 0x10);
    const u32 method = g_u32(ctx, base - CALLBACK2_BELOW);
    ctx->gpr[3] = base;
    ctx->gpr[12] = method;
    if (method) {
        ctx->ctr = method;
        guest_call(ctx, method, base);             /* CHECK: indirect call (mtctr/bctrl); callee unknown */
    }
    port_frame_leave(ctx, 0x10);
}

/** 8013A2B0 PSO3_TTecFoie_Ctor (28 instructions). Constructs a Foie tech effect object: base constructor, vtable
 * (0x80459640 [lis -0x7fba; addi -0x69c0]) at +0x18, a small-data word at +0, copies the u16 of the owner object at +0x1C
 * to +0xC8, then computes parameters, spawns effects and plays the cast sound. Argument: r3 = self. Returns self. */
void port_TTecFoie_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TTecFoieZondeBase_Ctor, self);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TTecFoie);
    g_w32(ctx, self, g_u32(ctx, GLOBAL_TECFOIE_TYPE_WORD));
    const u32 owner = g_u32(ctx, self + TECFOIE_OWNER);
    ctx->gpr[3] = owner;
    if (owner != 0) {
        const u32 owner_id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, owner);
        g_w16(ctx, self + TECFOIE_OWNER_ID, owner_id);
    }
    /* work out the spell parameters, spawn its effects, play the cast sound */
    guest_call(ctx, PSO3_TTecFoie_ComputeParams, self);
    guest_call(ctx, PSO3_TTecFoie_SpawnEffects, self);
    guest_call(ctx, PSO3_TTecFoie_PlayCastSE, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8014A5D8 PSO3_Scene_Request_Thunk3 (10 instructions). Clears the global at r13-0x4D08 and requests scene 0x0E.
 * Returns the request function's result. */
void port_Scene_Request_Thunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    guest_call(ctx, PSO3_Global_Clear4d08, ctx->gpr[3]);
    guest_call(ctx, PSO3_Scene_Request_8000EA98, 0xE);                               /* PSO3_Scene_Request(0x0E) */
    port_frame_leave(ctx, 0x10);
}

/** 8014A63C PSO3_Window_CopyLayoutSlotA (12 instructions). Copies the layout slot (Copy77E0To77DC), then sets the
 *  window mode word (-0x77E0(r13)) to 0xD and the flag (-0x4FF0(r13)) to 1. Returns 0xD. */
void port_Window_CopyLayoutSlotA(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Copy77E0To77DC);
    ctx->gpr[3] = 0xD;
    ctx->gpr[0] = 1;
    g_w32(ctx, GLOBAL_WINDOW_MODE, 0xD);
    g_w32(ctx, GLOBAL_WINDOW_FLAG, 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014A6CC PSO3_Copy77E0To77DC_B (12 instructions). Copies the small-data word -0x77E0 to -0x77DC, then sets
 * -0x77E0 = 10 and -0x4FF0 = 1. Returns r3 = 10. */
void port_Copy77E0To77DC_B(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Copy77E0To77DC);
    g_w32(ctx, GLOBAL_WINDOW_MODE, 0xA);
    g_w32(ctx, GLOBAL_WINDOW_FLAG, 1);
    ctx->gpr[3] = 0xA;
    ctx->gpr[0] = 1;
    port_frame_leave(ctx, 0x10);
}

/** 8019D630 PSO3_GetCurrentIdentityViaThunk (11 instructions). Calls PSO3_GetCurrentIdentity(0xFFFF), then
 *  PSO3_Global_Return1F (which returns 1, ignoring its argument); returns that 1. */
void port_GetCurrentIdentityViaThunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[3] = 0x0000FFFFu;   /* lis r3, 1; addi r3, r3, -1 */
    const u32 identity = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0x0000FFFFu);
    guest_call(ctx, PSO3_Global_Return1F, identity);
    port_frame_leave(ctx, 0x10);
}

/** 801A9D30 PSO3_TAdMultiConfirmGC_SetupCamera (35 instructions). Copies two constant Vec3s (0x804124B4 and 0x804124C0)
 *  through stack locals into the camera source block at sp+0x3C / sp+0x48, sets the camera mode word 0x36C1 at sp+0x34,
 *  requests camera mode 9 and applies the source parameters (sp+0x20). Returns ApplySourceParams' result. */
void port_TAdMultiConfirmGC_SetupCamera(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x70);
    const u32 posSrc = CONFIRM_CAM_POS_SRC /* lis -0x7fbf; addi 0x24b4 */;
    const u32 dirSrc = CONFIRM_CAM_DIR_SRC /* lis -0x7fbf; addi 0x24c0 */;
    /* copy both Vec3 constants into locals */
    const u32 p0 = g_u32(ctx, posSrc), p1 = g_u32(ctx, posSrc + 4), p2 = g_u32(ctx, posSrc + 8);
    const u32 d0 = g_u32(ctx, dirSrc), d1 = g_u32(ctx, dirSrc + 4), d2 = g_u32(ctx, dirSrc + 8);
    g_w32(ctx, sp + STK_TMP_POS, p0);
    g_w32(ctx, sp + STK_TMP_POS + 4, p1);
    g_w32(ctx, sp + STK_TMP_POS + 8, p2);
    g_w32(ctx, sp + STK_TMP_DIR, d0);
    g_w32(ctx, sp + STK_TMP_DIR + 4, d1);
    g_w32(ctx, sp + STK_TMP_DIR + 8, d2);
    /* fill the camera source block (position, direction, mode word) */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_CAM_SOURCE + CAMSRC_POS, sp + STK_TMP_POS);   /* Vec3_Copy(dst, src) */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_CAM_SOURCE + CAMSRC_DIR, sp + STK_TMP_DIR);
    ctx->gpr[0] = 0x36C1;
    g_w32(ctx, sp + STK_CAM_SOURCE + CAMSRC_MODE, 0x36C1);
    /* switch the camera to mode 9 and apply the source */
    guest_call(ctx, PSO3_TCameraCtrl_RequestMode, 9);                       /* TCameraCtrl_RequestMode(9) */
    guest_call(ctx, PSO3_Camera_ApplySourceParams, sp + STK_CAM_SOURCE);               /* Camera_ApplySourceParams */
    port_frame_leave(ctx, 0x70);
}

/** 801A9F34 PSO3_TAdMultiConfirmGC_Dtor (24 instructions). Destructor: sets the vtable (0x804681D0),
 *  tears down the camera, runs the TObject destructor and frees the block when arg4 (signed 16 bit) is positive.
 *  Returns the object. */
void port_TAdMultiConfirmGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TAdMultiConfirmGC);      /* lis -0x7fb9; addi -0x7e30 */
        guest_call(ctx, PSO3_TAdMultiConfirmGC_SetupCamera, self);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TAdMultiConfirmGC fields (named in readability round 3). */
enum {
    ADCONF_STATE = 0x1C,   /* s32 screen state machine, 0 at construction */
};

/** 801A9F94 PSO3_TAdMultiConfirmGC_Ctor (91 instructions). Constructs the multi-play confirm window: base object ctor,
 *  vtable 0x804681D0, clears the four panel slots (+0x38) and the player list (+0x24), lists the pads whose table entry
 *  is not -1 (count at +0x20), creates one AdStatusPanel per listed pad (+0x38..), allocates the 0xB4-byte confirm layout
 *  (+0x34) with (count - 1), and sets its text to string 0x1D. Returns self. */
void port_TAdMultiConfirmGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);                        /* TObject_Ctor */
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TAdMultiConfirmGC);
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, GLOBAL_ADCONF_TYPE_WORD));
    g_w32(ctx, self + ADCONF_STATE, 0);
    g_w32(ctx, self + 0x48, 0);
    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + ADCONF_PANELS + 4 * i, 0);
    g_w32(ctx, self + ADCONF_LAYOUT, 0);
    g_w32(ctx, self + ADCONF_PAD_COUNT, 0);
    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + ADCONF_PAD_LIST + 4 * i, 0);

    /* list the pads whose table entry is not -1 */
    for (u32 pad = 0; pad < 4; pad++) {
        ctx->gpr[30] = pad;
        if (guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, pad) != 0) {          /* Table80466b38_IsNotMinusOne */
            const u32 n = g_u32(ctx, self + ADCONF_PAD_COUNT);
            g_w32(ctx, self + ADCONF_PAD_LIST + n * 4, pad);
            g_w32(ctx, self + ADCONF_PAD_COUNT, g_u32(ctx, self + ADCONF_PAD_COUNT) + 1);
        }
    }
    ctx->gpr[30] = 4;

    /* one status panel per listed pad */
    u32 idx = 0;                                               /* r29 */
    u32 off = 0;                                               /* r30 */
    ctx->gpr[29] = 0;
    ctx->gpr[30] = 0;
    for (;;) {
        const u32 count = g_u32(ctx, self + ADCONF_PAD_COUNT);
        ctx->gpr[4] = count;
        if (!(idx < count)) break;
        const u32 pad = g_u32(ctx, self + ADCONF_PAD_LIST + off);
        const u32 panel = guest_call(ctx, PSO3_AdStatusPanel_GetOrCreate, self, count + 2, 1, idx, pad, 0);
        g_w32(ctx, self + ADCONF_PANELS + off, panel);
        guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, g_u32(ctx, self + ADCONF_PANELS + off));   /* UIObject_SetFlag0x10 */
        idx++;
        off += 4;
        ctx->gpr[29] = idx;
        ctx->gpr[30] = off;
    }
    g_w32(ctx, self + 0x4C, 0);
    /* the 0xB4-byte confirm layout, sized by the listed pads, then its title text */
    u32 layout = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xB4);           /* Heap_Alloc */
    if (layout) {
        layout = guest_call(ctx, PSO3_TCCAdAeMultiPlyConfirm_Ctor, layout, self, g_u32(ctx, self + ADCONF_PAD_COUNT) - 1);
    }
    g_w32(ctx, self + ADCONF_LAYOUT, layout);
    const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x1D, 0);   /* Text_GetString */
    guest_call(ctx, PSO3_LayoutElem_SetTextBoxedViaThunk, g_u32(ctx, self + ADCONF_LAYOUT), 0, text);
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801D2600 PSO3_TAdPlyPltAnimCtrlGC_Dtor (28 instructions). Destructor: when self is not null, resets the vtable
 *  (self+0x18), clears the singleton pointer at -0x4990(r13) if set, runs PSO3_TObject_Dtor(self, 0) and frees the
 *  object when the delete flag (arg 4, signed 16-bit) is positive. Returns self. */
void port_TAdPlyPltAnimCtrlGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TAdPlyPltAnimCtrlGC);   /* lis -0x7fb9; addi -0x4578: vtable */
        if (g_u32(ctx, GLOBAL_PLYPLT_INSTANCE) != 0) g_w32(ctx, GLOBAL_PLYPLT_INSTANCE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TAdPlyPltAnimCtrlGC fields (named in readability round 3). */
enum {
    PLTANIM_STATE = 0x1C,   /* u32 animation state, 0 idle (cleared at construction) */
    PLTANIM_FRAME = 0x20,   /* s32 frame counter (set to -1 at construction) */
};

/** 801D2670 PSO3_TAdPlyPltAnimCtrlGC_Ctor (28 instructions). Runs the TObject constructor (r3 = object, r4 = parent),
 * installs the vtable (0x8046BA88) and the type word from r13-0x71F0, clears +0x1C, sets +0x20 = -1 and creates the
 * five animation controllers (GetOrCreate index 0..4). Returns the object. */
void port_TAdPlyPltAnimCtrlGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TAdPlyPltAnimCtrlGC);
    ctx->gpr[31] = 0;
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, GLOBAL_PLYPLT_TYPE_WORD));
    g_w32(ctx, self + PLTANIM_STATE, 0);
    g_w32(ctx, self + PLTANIM_FRAME, 0xFFFFFFFFu);
    /* create the five animation controllers (index 0..4) */
    do {
        guest_call(ctx, PSO3_TAdPlyPltAnimCtrlGC_GetOrCreate, self, ctx->gpr[31]);
        ctx->gpr[31] += 1;
    } while ((s32)ctx->gpr[31] < 5);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801F5BE4 PSO3_TCFigureBoma_ReleaseAssets (48 instructions). Releases the Boma figure's model (small data -0x48C0) and
 * the three 6-entry tables at 0x804D6628 [lis -0x7fb3; addi 0x6628] + 0x30 (models, TBinModel_Release) and + 0x00 and
 * + 0x18 (owned pointers, OwnedPtr_Dtor), nulling each released slot. */
void port_TCFigureBoma_ReleaseAssets(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 base = BOMA_TABLES; /* lis -0x7fb3; addi 0x6628 */
    ctx->gpr[31] = base;
    /* the main model first */
    u32 p = g_u32(ctx, GLOBAL_BOMA_MODEL);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, p, 1);
        ctx->gpr[0] = 0;
        g_w32(ctx, GLOBAL_BOMA_MODEL, 0);
    }
    /* then, per entry of the three 6-word tables: models (+0x30), owned pointers (+0x00 and +0x18) */
    const u32 models = base + BOMA_TABLE_MODELS, ownedA = base + BOMA_TABLE_KEYTRACKS_A, ownedB = base + BOMA_TABLE_KEYTRACKS_B;
    ctx->gpr[30] = models; ctx->gpr[29] = ownedA; ctx->gpr[28] = ownedB; ctx->gpr[27] = 0;
    for (u32 i = 0; i < 6; i++) {
        const u32 off = i * 4;
        ctx->gpr[27] = i;
        ctx->gpr[31] = off;
        p = g_u32(ctx, models + off);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_TBinModel_Release, p, 1);
            ctx->gpr[0] = 0;
            g_w32(ctx, models + off, 0);
        }
        p = g_u32(ctx, ownedA + off);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_OwnedPtr_Dtor, p, 1);
            ctx->gpr[0] = 0;
            g_w32(ctx, ownedA + off, 0);
        }
        p = g_u32(ctx, ownedB + off);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_OwnedPtr_Dtor, p, 1);
            ctx->gpr[0] = 0;
            g_w32(ctx, ownedB + off, 0);
        }
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801F8094 PSO3_TCFigureClaw_ReleaseModel (14 instructions). Releases the claw figure's model (-0x4838(r13)) and
 *  clears the pointer. */
void port_TCFigureClaw_ReleaseModel(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 slot = GLOBAL_CLAW_MODEL;
    const u32 model = g_u32(ctx, slot);
    ctx->gpr[3] = model;
    if (model) {
        guest_call(ctx, PSO3_TBinModel_Release, model, 1);                /* TBinModel_Release */
        ctx->gpr[0] = 0;
        g_w32(ctx, slot, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802009A8 PSO3_TCFigureHumor_ClassShutdown (9 instructions). Calls the empty stub 801F4F44, then
 *  TBinModel_ReleaseAndFreeTextures4. Returns whatever the last call left in r3. */
void port_TCFigureHumor_ClassShutdown(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Stub_Nop_AO);                  /* PSO3_Stub_Nop_AO (blr) */
    guest_call(ctx, PSO3_TBinModel_ReleaseAndFreeTextures4);
    port_frame_leave(ctx, 0x10);
}

/** 80201548 PSO3_TCFigureLappy_ReleaseAssets (35 instructions). Releases the Lappy figure's model (small data -0x46B0),
 * clears small data -0x46AC, then for 10 slots releases the model in table 0x804D69F8 [lis -0x7fb3; addi 0x69f8]
 * (nulling it) and nulls the entry in table 0x804D6A20 [lis -0x7fb3; addi 0x6a20]. */
void port_TCFigureLappy_ReleaseAssets(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    u32 p = g_u32(ctx, GLOBAL_LAPPY_MODEL);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, p, 1);
        ctx->gpr[0] = 0;
        g_w32(ctx, GLOBAL_LAPPY_MODEL, 0);
    }
    const u32 tabA = LAPPY_MODEL_TABLE /* lis -0x7fb3; addi 0x69f8 */, tabB = LAPPY_CLEAR_TABLE /* lis -0x7fb3; addi 0x6a20 */;
    ctx->gpr[28] = 0;
    ctx->gpr[3] = 0x804D0000u;                                     /* lis r3,-0x7fb3 leftover */
    g_w32(ctx, GLOBAL_LAPPY_46AC, 0);
    ctx->gpr[29] = tabA; ctx->gpr[30] = tabB;
    for (u32 i = 0; i < 10; i++) {
        const u32 off = i * 4;
        ctx->gpr[27] = i;
        ctx->gpr[31] = off;
        p = g_u32(ctx, tabA + off);
        ctx->gpr[3] = p;
        if (p != 0) {
            guest_call(ctx, PSO3_TBinModel_Release, p, 1);
            g_w32(ctx, tabA + off, 0);
        }
        g_w32(ctx, tabB + off, 0);
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802024D8 PSO3_TCFigureMoja_ReleaseAssets (35 instructions). Releases the figure model at -0x4678(r13), clears
 *  -0x4674(r13), then releases and clears the four model slots at 0x804D6A48 and clears the four entries at
 *  0x804D6A58. */
void port_TCFigureMoja_ReleaseAssets(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[3] = g_u32(ctx, GLOBAL_MOJA_MODEL);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, ctx->gpr[3], 1);
        g_w32(ctx, GLOBAL_MOJA_MODEL, 0);
    }
    g_w32(ctx, GLOBAL_MOJA_4674, 0);
    const u32 models = MOJA_MODEL_TABLE;   /* lis -0x7fb3; addi 0x6a48 */
    const u32 others = MOJA_CLEAR_TABLE;   /* lis -0x7fb3; addi 0x6a58 */
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[3] = g_u32(ctx, models + 4 * i);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_TBinModel_Release, ctx->gpr[3], 1);
            g_w32(ctx, models + 4 * i, 0);
        }
        g_w32(ctx, others + 4 * i, 0);
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80205410 (unnamed, 18 instructions). Clears two globals at -0x45F8/-0x45F4(r13), the five-entry tables at
 *  0x804D6A88 and 0x804D6A9C, and two more globals at -0x45F0/-0x45EC(r13). Leaf; r3 ends as 20. */
void port_h129_80205410(CPUState* ctx) {
    g_w32(ctx, GLOBAL_FIG_45F8, 0);
    g_w32(ctx, GLOBAL_FIG_45F4, 0);
    for (u32 i = 0; i < 5; i++) {
        g_w32(ctx, FIG_TABLE_6A88 + 4 * i, 0);   /* lis -0x7fb3; addi 0x6a88 */
        g_w32(ctx, FIG_TABLE_6A9C + 4 * i, 0);   /* lis -0x7fb3; addi 0x6a9c */
    }
    g_w32(ctx, GLOBAL_FIG_45F0, 0);
    g_w32(ctx, GLOBAL_FIG_45EC, 0);
    ctx->gpr[3] = 20;
}

/** 80205E98 PSO3_TCFigureShark_ReleaseAssets (52 instructions). Releases the shark figure's main model
 *  (-0x45D0(r13)), clears -0x45CC(r13), then for each of 6 entries releases the model table at 0x804D6AE0 (TBinModel_Release),
 *  the owned-pointer tables at 0x804D6AB0 and 0x804D6AC8 (OwnedPtr_Dtor), clearing each pointer, and zeroes the table at
 *  0x804D6AF8. */
void port_TCFigureShark_ReleaseAssets(CPUState* ctx) {
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 base = SHARK_TABLES;                               /* lis -0x7fb3; addi 0x6ab0 */
    const u32 mainSlot = GLOBAL_SHARK_MODEL;
    const u32 mainModel = g_u32(ctx, mainSlot);
    ctx->gpr[3] = mainModel;
    if (mainModel) {
        guest_call(ctx, PSO3_TBinModel_Release, mainModel, 1);
        ctx->gpr[0] = 0;
        g_w32(ctx, mainSlot, 0);
    }
    /* per entry of the 6-word tables: models (+0x30), owned pointers (+0x00, +0x18), zero the +0x48 table */
    ctx->gpr[30] = 0;
    g_w32(ctx, GLOBAL_SHARK_45CC, 0);
    ctx->gpr[29] = base + SHARK_TABLE_MODELS;
    ctx->gpr[28] = base;
    ctx->gpr[27] = base + SHARK_TABLE_B;
    ctx->gpr[31] = base + SHARK_TABLE_CLEARED;
    ctx->gpr[26] = 0;
    for (u32 i = 0; i < 6; i++) {
        const u32 off = i * 4;
        ctx->gpr[30] = off;
        u32 p = g_u32(ctx, base + SHARK_TABLE_MODELS + off);
        ctx->gpr[3] = p;
        if (p) {
            guest_call(ctx, PSO3_TBinModel_Release, p, 1);                 /* TBinModel_Release */
            ctx->gpr[0] = 0;
            g_w32(ctx, base + SHARK_TABLE_MODELS + off, 0);
        }
        p = g_u32(ctx, base + off);
        ctx->gpr[3] = p;
        if (p) {
            guest_call(ctx, PSO3_OwnedPtr_Dtor, p, 1);                 /* OwnedPtr_Dtor */
            ctx->gpr[0] = 0;
            g_w32(ctx, base + off, 0);
        }
        p = g_u32(ctx, base + SHARK_TABLE_B + off);
        ctx->gpr[3] = p;
        if (p) {
            guest_call(ctx, PSO3_OwnedPtr_Dtor, p, 1);
            ctx->gpr[0] = 0;
            g_w32(ctx, base + SHARK_TABLE_B + off, 0);
        }
        ctx->gpr[26] = i + 1;
        ctx->gpr[0] = 0;
        g_w32(ctx, base + SHARK_TABLE_CLEARED + off, 0);
    }
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80209408 PSO3_TCFigureWolf_ReleaseAssets (35 instructions). Releases the figure's bin model at r13-0x4558 (and
 * clears the pointer), clears r13-0x4554, then releases and clears the four models of the table at 0x804D6BD8 and
 * clears the four words of the table at 0x804D6BE8. No arguments. */
void port_TCFigureWolf_ReleaseAssets(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[3] = g_u32(ctx, GLOBAL_WOLF_MODEL);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, ctx->gpr[3], 1);                /* PSO3_TBinModel_Release(model, 1) */
        g_w32(ctx, GLOBAL_WOLF_MODEL, 0);
    }
    const u32 models = WOLF_MODEL_TABLE /* lis -0x7fb3; addi 0x6bd8 */;
    const u32 others = WOLF_CLEAR_TABLE /* lis -0x7fb3; addi 0x6be8 */;
    g_w32(ctx, GLOBAL_WOLF_4554, 0);
    ctx->gpr[28] = 0;
    ctx->gpr[29] = models;
    ctx->gpr[30] = others;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[31] = i * 4;
        ctx->gpr[27] = i;
        ctx->gpr[3] = g_u32(ctx, models + i * 4);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_TBinModel_Release, ctx->gpr[3], 1);
            g_w32(ctx, models + i * 4, 0);
        }
        g_w32(ctx, others + i * 4, 0);
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802122C4 PSO3_SysInit_DeckCardModules_Term (28 instructions). Walks the module table at 0x80473134 (24-byte entries,
 *  ends at the first entry whose word +8 is 0): every entry whose count (+0x10) is positive has its term function (+4)
 *  called and the count reset to 0. Then releases the 0x8C buffers and clears the small-data word at r13-0x4540. */
void port_SysInit_DeckCardModules_Term(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    u32 r3 = 0x80470000u;                          /* lis r3, -0x7fb9: the term function sees this (or the last return) in r3 */
    u32 entry = DECK_MODULE_TABLE;                       /* lis -0x7fb9; addi 0x3134 */
    ctx->gpr[31] = 0;
    ctx->gpr[30] = entry;
    /* terminate every module that is still initialised (count > 0) */
    while (g_u32(ctx, entry + DECKMOD_END) != 0) {
        if ((s32)g_u32(ctx, entry + DECKMOD_COUNT) > 0) {
            const u32 method = g_u32(ctx, entry + DECKMOD_TERM);
            ctx->gpr[12] = method; ctx->ctr = method;
            ctx->gpr[3] = r3;
            r3 = guest_call(ctx, method, r3);      /* CHECK: indirect call; callee unknown */
            g_w32(ctx, entry + DECKMOD_COUNT, 0);
        }
        entry += DECKMOD_STRIDE;
        ctx->gpr[30] = entry;
    }
    ctx->gpr[3] = r3;
    guest_call(ctx, PSO3_Buffers8C_ReleaseAndDtor);
    g_w32(ctx, GLOBAL_DECK_MODULES_4540, 0);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80228C24 PSO3_TInfoDspThinking_Dtor (28 instructions). Scalar deleting destructor: sets the vtable word, clears the
 *  global instance pointer (-0x4460(r13)) if it is this object, runs TObject_Dtor and frees the object when the delete
 *  flag (arg4, signed 16 bit) is positive. Returns self. */
void port_TInfoDspThinking_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TInfoDspThinking);
        const u32 instSlot = GLOBAL_THINKING_INSTANCE;
        if (g_u32(ctx, instSlot) == self) g_w32(ctx, instSlot, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);                  /* TObject_Dtor */
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self); /* Heap_Free */
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80228CF0 PSO3_Object_MarkForDelete_Thunk19 (13 instructions). If the object pointer at r13-0x4460 is set, marks
 * it for deletion (UIObject_MarkForDelete) and clears the pointer. */
void port_Object_MarkForDelete_Thunk19(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 object = g_u32(ctx, GLOBAL_THINKING_INSTANCE);
    ctx->gpr[3] = object;
    if (object != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, object);
        g_w32(ctx, GLOBAL_THINKING_INSTANCE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8023E400 PSO3_Battle_AddAtkGauge (62 instructions). Adds `amount` to attack gauge `slot` of the battle object:
 * each assist effect 0x2A in the assist list adds 50% (truncating) to the amount, the gauge (+0x1B68[slot]) is
 * clamped to 0..limit*0x60 (limit at +0x1B78[slot]), the gauge level gauge/(limit*12) goes through
 * Ability_ApplyMultiplierR and is stored capped at 8 in +0x1B70[slot]. Arguments: r3 = battle, r4 = slot, r5 = amount.
 * Returns the address of the slot's +0x1B70 base (battle + slot*4). */
void port_Battle_AddAtkGauge(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4];
    s32 amount = (s32)ctx->gpr[5];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30); (void)sp;
    ctx->gpr[31] = self;
    ctx->gpr[27] = slot;
    ctx->gpr[28] = (u32)amount;
    const s32 count = (s32)guest_call(ctx, PSO3_AssistList_Update, g_u32(ctx, self + SERVER_ASSISTS));
    ctx->gpr[30] = (u32)count;
    /* every boost assist raises the amount by 50% */
    for (s32 i = 0; i < count; i++) {
        ctx->gpr[29] = (u32)i;
        const u32 code = guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, self + SERVER_ASSISTS), (u32)i);   /* GetEffectCodeAt */
        if (code == ASSIST_GAUGE_BOOST) amount += amount / 2;                                        /* srawi 1 + addze */
        ctx->gpr[28] = (u32)amount;
    }
    /* add to the slot's gauge, clamped to 0..count*0x60 */
    const u32 off = slot << 2;
    const u32 entry = self + off;
    s32 gauge = g_s32(ctx, entry + SERVER_TEAM_POOL);
    const s32 sum = (s32)((u32)gauge + (u32)amount);
    if (sum < 0) {
        gauge = 0;
    } else {
        const s32 limit = (s32)((u32)g_s32(ctx, entry + SERVER_TEAM_COUNT) * ATKGAUGE_PER_COUNT);
        gauge = sum;
        if (gauge > limit) gauge = limit;
    }
    g_w32(ctx, entry + SERVER_TEAM_POOL, (u32)gauge);
    /* gauge level = gauge / (count*12), adjusted by the ability multiplier, capped at 8 */
    const s32 divisor = (s32)((u32)g_s32(ctx, entry + SERVER_TEAM_COUNT) * ATKGAUGE_STEP);
    s32 level = port_div(g_s32(ctx, entry + SERVER_TEAM_POOL), divisor);
    g_w32(ctx, sp + STK_LEVEL, (u32)level);
    ctx->gpr[30] = off;
    guest_call(ctx, PSO3_Ability_ApplyMultiplierR_80244038, g_u32(ctx, self + SERVER_RULES), slot, sp + STK_LEVEL, 0);
    level = g_s32(ctx, sp + STK_LEVEL);
    if (level >= 8) level = 8;
    g_w32(ctx, sp + STK_LEVEL, (u32)level);
    ctx->gpr[3] = entry;
    g_w32(ctx, entry + SERVER_TEAM_LEVEL, (u32)level);
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80251DA8 PSO3_SysFreeIfNotNullViaThunk5 (14 instructions). If the pointer in small data -0x4350 is set, frees it
 * (SysFreeIfNotNull) and zeroes it and the word at -0x434C. */
void port_SysFreeIfNotNullViaThunk5(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 p = g_u32(ctx, GLOBAL_BUFFER_4350);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p);
        g_w32(ctx, GLOBAL_BUFFER_4350, 0);
        g_w32(ctx, GLOBAL_BUFFER_434C, 0);
        ctx->gpr[0] = 0;
    }
    port_frame_leave(ctx, 0x10);
}

/** 8026D0E4 PSO3_TwoBufferObj_ReleaseAndDtor (32 instructions). For each of the (small data -0x42CC) entries releases
 * the model in table 0x804EBDA8 [lis -0x7fb1; addi -0x4258] and destroys the TwoBufferObj in table 0x804EBDF0
 * [lis -0x7fb1; addi -0x4210] when set; then zeroes the count (-0x42CC) and -0x42D0. The count is re-read every pass. */
void port_TwoBufferObj_ReleaseAndDtor(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 models = TWOBUF_MODEL_TABLE /* lis -0x7fb1; addi -0x4258 */, objs = TWOBUF_OBJ_TABLE /* lis -0x7fb1; addi -0x4210 */;
    ctx->gpr[3] = 0x804F0000u;                                     /* lis r3,-0x7fb1 leftover */
    ctx->gpr[29] = models; ctx->gpr[30] = objs;
    s32 i = 0;
    u32 off = 0;
    ctx->gpr[28] = 0; ctx->gpr[31] = 0;
    while (i < g_s32(ctx, GLOBAL_TWOBUF_COUNT)) {
        guest_call(ctx, PSO3_TBinModel_Release, g_u32(ctx, models + off), 1);
        const u32 obj = g_u32(ctx, objs + off);
        ctx->gpr[3] = obj;
        if (obj != 0) guest_call(ctx, PSO3_TwoBufferObj_Dtor, obj, 1);
        i++; off += 4;
        ctx->gpr[28] = i; ctx->gpr[31] = off;
    }
    g_w32(ctx, GLOBAL_TWOBUF_COUNT, 0);
    g_w32(ctx, GLOBAL_TWOBUF_42D0, 0);
    ctx->gpr[0] = 0;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80274FBC PSO3_Card_IsProtectedFromDestruction (106 instructions). Decides whether a card is shielded: gets the card
 * id through the vtable (+0x18 -> +0x18) method; -1 means not protected. If the owner player's flags (word +8 of the
 * player at self+0x1C+4*playerIndex) have bit 0x100, the vtable method +0x1C(self, id) gives an object whose signed byte
 * +0x44 other than 0/1 means protected. Then every ability entry of the four slots at self+0x2C (the entry itself and the
 * eight at +0x70 + 0x10*k) is queried (ability 0x46); a live entry whose result halfword (+0x10 of the out buffer)
 * equals the id means protected. Arguments: r3 = self, r4 = card handle. Returns 1 protected / 0 not. */
void port_Card_IsProtectedFromDestruction(CPUState* ctx) {
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const u32 saved_r23 = ctx->gpr[23], saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    u32 result = 0;
    ctx->gpr[30] = self;
    ctx->gpr[23] = handle;
    /* 1. the card id through the vtable; -1 means nothing to protect */
    u32 method = g_u32(ctx, g_u32(ctx, self + PROT_VT) + PROT_VT_GET_ID);
    ctx->gpr[12] = method; ctx->ctr = method;
    const u32 id = guest_call(ctx, method, self);
    ctx->gpr[31] = id;
    if ((s16)id == -1) { result = 0; goto done; }

    /* 2. a player flagged 0x100 protects a Story Character record (type other than 0/1) */
    const u32 playerIdx = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, handle);
    const u32 player = g_u32(ctx, self + (u32)((s32)(s16)playerIdx << 2) + PROT_PLAYERS);
    if (g_u32(ctx, player + PROT_PLAYER_FLAGS) & PROT_PLAYER_FLAG_100) {
        method = g_u32(ctx, g_u32(ctx, self + PROT_VT) + PROT_VT_GET_RECORD);
        ctx->gpr[12] = method; ctx->ctr = method;
        const u32 obj = guest_call(ctx, method, self, id);
        if (obj == 0) { result = 0; goto done; }
        const s32 kind = g_s8(ctx, obj + RECORD_TYPE);
        ctx->gpr[3] = (u32)kind;
        if (kind != 0 && kind != 1) { result = 1; goto done; }
    }

    /* 3. any live ability entry (and its 8 sub-entries) answering with this id protects the card */
    for (s32 slot = 0; slot < 4; slot++) {
        ctx->gpr[25] = (u32)slot;
        ctx->gpr[29] = (u32)slot * 4;
        const u32 entry = g_u32(ctx, self + PROT_ENTRIES + (u32)slot * 4);
        ctx->gpr[24] = entry;
        if (entry == 0) continue;
        if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, self, entry) != 0 &&
            guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, (u32)g_s16(ctx, entry), PROT_ABILITY_ID, sp + STK_QUERY_OUT, 0, 0) != 0 &&
            (u32)g_s16(ctx, sp + STK_QUERY_RESULT) == (u32)(s32)(s16)id) { result = 1; goto done; }
        ctx->gpr[27] = (u32)(s32)(s16)id;
        for (s32 k = 7, off = 0x70; k < 0xF; k++, off += 0x10) {
            ctx->gpr[23] = (u32)k;
            ctx->gpr[28] = (u32)off;
            const u32 sub = entry + (u32)off;
            ctx->gpr[26] = sub;
            if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, self, sub) != 0 &&
                guest_call(ctx, PSO3_Card_QueryAbility_802789D8, self, (u32)g_s16(ctx, sub), PROT_ABILITY_ID, sp + STK_QUERY_OUT, 0, 0) != 0 &&
                (u32)g_s16(ctx, sp + STK_QUERY_RESULT) == (u32)(s32)(s16)id) { result = 1; goto done; }
        }
    }
    result = 0;
done:
    ctx->gpr[3] = result;
    ctx->gpr[23] = saved_r23; ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 802A1440 PSO3_RecentOpponents_Update (111 instructions). In a card battle, when the local player index
 *  (-0x5BB8(r13)) is below 4 and every other valid player entry has a block whose byte 7 is non-zero, copies the
 *  recent-opponent list (0xE0 bytes at self+0x1FD4) to self+0x200C via a stack buffer, then refills the first two
 *  28-byte records at self+0x1FD4 (id word + name) with players that belong to a different team (CardClient field
 *  0x10) than the local player, and zeroes the unfilled records. */
void port_RecentOpponents_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x110);
    const u32 localIdx = GAME_HUD_SEAT;
    ctx->gpr[31] = self;
    do {
        guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C, self);
        if (ctx->gpr[3] == 0) break;
        if ((s32)g_u32(ctx, localIdx) >= 4) break;
        /* does some other valid player have a block with byte 7 == 0? then nothing to do */
        u32 allSet = 1;
        for (u32 i = 0; i < 4; i++) {
            if (i != g_u32(ctx, localIdx)) {
                if (guest_call(ctx, PSO3_Battle_IsPlayerEntryValid, (u32)(s32)(s16)i) != 0) {
                    const u32 blk = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)i);
                    if (blk != 0 && (s8)g_u8(ctx, blk + 7) == 0) { allSet = 0; break; }
                }
            }
        }
        if (allSet != 0) break;
        /* keep the old list in the previous-list slot, going through a stack copy */
        guest_call(ctx, SDK_memmove, sp + STK_LIST_COPY, self + RECENT_LIST, RECENT_LIST_SIZE);
        guest_call(ctx, SDK_memmove, self + RECENT_LIST_PREV, sp + STK_LIST_COPY, RECENT_LIST_SIZE);
        const u32 local = g_u32(ctx, localIdx);
        /* refill with up to two opponents from other teams */
        u32 filled = 0, rec = 0;
        const u32 team = g_u32(ctx, guest_call(ctx, PSO3_CardClient_GetField18C, (u32)(s32)(s16)local) + CLIENT_TEAM);
        u32 tab = 0;
        for (u32 p = 0; p < 4; p++, tab += 0x20) {
            if (p == g_u32(ctx, localIdx)) continue;
            if (guest_call(ctx, PSO3_Battle_IsPlayerEntryValid, (u32)(s32)(s16)p) == 0) continue;
            const u32 client = guest_call(ctx, PSO3_CardClient_GetField18C, (u32)(s32)(s16)p);
            if (client == 0) continue;
            if (g_u32(ctx, client + CLIENT_TEAM) == team) continue;
            const u32 blk = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)p);
            const u32 battleCtx = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, p);
            if (blk == 0 || battleCtx == 0) continue;
            if ((s8)g_u8(ctx, blk + 7) != 0) continue;
            const u32 dst = self + rec;
            g_w32(ctx, dst + RECENT_LIST, g_u32(ctx, RECENT_PLAYER_TABLE + tab + 4));   /* lis -0x7fb6; addi -0xca8 */
            const u32 name = guest_call(ctx, PSO3_PlayerBattleCtx_GetName, battleCtx);
            guest_call(ctx, SDK_strncpy, dst + RECENT_NAME, name, RECENT_NAME_LEN);
            filled++; rec += RECENT_RECORD_SIZE;
            if ((s32)filled >= 2) break;
        }
        /* zero the records that were not filled */
        rec = filled * RECENT_RECORD_SIZE;
        while ((s32)filled < 2) {
            guest_call(ctx, SDK_memset, self + rec + RECENT_LIST, 0, RECENT_RECORD_SIZE);
            filled++; rec += RECENT_RECORD_SIZE;
        }
    } while (0);
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x110);
}

/** 802ACE3C PSO3_LoadSlotsFromFile_WithPadCount (35 instructions). Builds the 4-entry slot table on the stack
 *  (sp+8: clamped table value or -1; sp+0x18: pad index or -1; sp+0x28: assigned pad count) and calls LoadSlotsFromFile
 *  with it. Returns that call's result. */
void port_LoadSlotsFromFile_WithPadCount(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 count = guest_call(ctx, PSO3_Pad_CountAssigned);             /* Pad_CountAssigned */
    g_w32(ctx, sp + STK_PAD_COUNT, count);
    ctx->gpr[30] = 0xFFFFFFFFu;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[29] = i;
        ctx->gpr[31] = i * 4;
        if (guest_call(ctx, PSO3_Table80466b38_IsNotMinusOne, i) != 0) {             /* Table80466b38_IsNotMinusOne */
            const u32 value = guest_call(ctx, PSO3_Table80466b38_GetClamped, i);  /* Table80466b38_GetClamped */
            g_w32(ctx, sp + STK_SLOT_VALUES + i * 4, value);
            g_w32(ctx, sp + STK_SLOT_VALUES + i * 4 + STK_SLOT_PAD_DELTA, i);
        } else {
            g_w32(ctx, sp + STK_SLOT_VALUES + i * 4, 0xFFFFFFFFu);
            g_w32(ctx, sp + STK_SLOT_VALUES + i * 4 + STK_SLOT_PAD_DELTA, 0xFFFFFFFFu);
        }
    }
    ctx->gpr[29] = 4;
    ctx->gpr[31] = 16;
    guest_call(ctx, PSO3_LoadSlotsFromFile, sp + STK_SLOT_VALUES);                       /* LoadSlotsFromFile */
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 802AD9D8 PSO3_Window_LoadSlotsAndRequestScene (28 instructions). Stores global5404->field118 in small data -0x417C,
 * then by the window's mode word (+0x2C): 0 = set byte global -0x4E2F to 1 and request scene 3; 1 = load the slots from
 * file and copy layout slot A; anything else = nothing. Argument: r3 = window. */
void port_Window_LoadSlotsAndRequestScene(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 v = guest_call(ctx, PSO3_GetGlobal5404_Field118);
    g_w32(ctx, GLOBAL_5404_FIELD118, v);
    const s32 mode = g_s32(ctx, self + WINDOW_MODE_WORD);
    ctx->gpr[0] = (u32)mode;
    /* mode 1: load slots and copy the layout slot; mode 0: flag and request scene 3 */
    if (mode == 1) {
        guest_call(ctx, PSO3_LoadSlotsFromFile_WithPadCount, self);
        guest_call(ctx, PSO3_Window_CopyLayoutSlotA);
    } else if (mode == 0) {
        guest_call(ctx, PSO3_Global_Set4e2f, 1);
        guest_call(ctx, PSO3_Scene_Request_8000EA98, 3);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B1048 PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots (22 instructions). Releases the 7 character-select slots
 * (slot n -> ReleaseSlot(n / 4, n % 4)), then runs Text_FormatAndMarkForDelete. */
void port_TCCAdMultiPlyChrSelect_ReleaseAllSlots(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    for (u32 n = 0; n < 7; n++) {
        ctx->gpr[31] = n;
        guest_call(ctx, PSO3_MultiPlyChrSelect_ReleaseSlot, n / 4, n % 4);
    }
    guest_call(ctx, PSO3_Text_FormatAndMarkForDelete);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Text fields (named in readability round 3). */
enum {
    CHRSEL_UI_OBJECTS = 0x20,   /* u32[4] character-select UI objects, deleted on reset */
    CHRSEL_TEXT_BUFFER = 0x30,   /* char[] text buffer filled by sprintf(Text_GetString(0x26,9),1) */
};

/** 802B11D0 PSO3_Text_FormatAndMarkForDelete (48 instructions). Marks the four UI objects at 0x804F26E8 for
 *  deletion (clearing the slots), resets the four 8-byte entries at 0x804F26C8 to (-1, 0), clears four globals at
 *  -0x416C..-0x4160(r13), then formats text string (0x26, 9) into 0x804F26F8 with sprintf("%s"-style, 1). Returns
 *  sprintf's result. */
void port_Text_FormatAndMarkForDelete(CPUState* ctx) {
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 base = CHRSEL_UI_BASE;   /* lis -0x7fb1; addi 0x26c8 */
    const u32 objs = base + CHRSEL_UI_OBJECTS;
    /* delete the four UI objects */
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[3] = g_u32(ctx, objs + 4 * i);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, objs + 4 * i, 0);
        }
    }
    /* reset the four 8-byte entries to (-1, 0) */
    for (u32 i = 0; i < 4; i++) {
        g_w32(ctx, base + 8 * i, 0xFFFFFFFFu);
        g_w32(ctx, base + 8 * i + 4, 0);
    }
    g_w32(ctx, GLOBAL_CHRSEL_416C, 0);
    g_w32(ctx, GLOBAL_CHRSEL_4168, 0);
    g_w32(ctx, GLOBAL_CHRSEL_4164, 0);
    g_w32(ctx, GLOBAL_CHRSEL_4160, 0);
    const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 9);
    ctx->cr &= ~0x02000000u;   /* crclr cr1eq */
    guest_call(ctx, SDK_sprintf, base + CHRSEL_TEXT_BUFFER, text, 1);
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802D203C PSO3_Buffers8C_ReleaseAndDtor (29 instructions). If the model at -0x4038(r13) is set: destroys the Buffers8C
 *  object at -0x4030(r13) (if any) and releases the model, clearing both pointers. Then releases the model at
 *  -0x4034(r13) (if any) and clears it. */
void port_Buffers8C_ReleaseAndDtor(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 modelSlot = GAME_ENVMAP_BIN;
    const u32 bufSlot = GLOBAL_BUFFERS8C_OBJ;
    const u32 model2Slot = GLOBAL_BUFFERS8C_MODEL2;
    ctx->gpr[0] = g_u32(ctx, modelSlot);
    if (ctx->gpr[0]) {
        u32 buf = g_u32(ctx, bufSlot);
        ctx->gpr[3] = buf;
        if (buf) {
            guest_call(ctx, PSO3_Buffers8C_Dtor, buf, 1);               /* Buffers8C_Dtor */
            ctx->gpr[0] = 0;
            g_w32(ctx, bufSlot, 0);
        }
        guest_call(ctx, PSO3_TBinModel_Release, g_u32(ctx, modelSlot), 1); /* TBinModel_Release */
        ctx->gpr[0] = 0;
        g_w32(ctx, modelSlot, 0);
    }
    const u32 model2 = g_u32(ctx, model2Slot);
    ctx->gpr[3] = model2;
    if (model2) {
        guest_call(ctx, PSO3_TBinModel_Release, model2, 1);
        ctx->gpr[0] = 0;
        g_w32(ctx, model2Slot, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802DF0FC PSO3_LayoutElem_SetTextBoxedViaThunk (29 instructions). Stores arg 5 at self + 0x94 + 16*index; when the
 *  layout at self+0x6C exists, calls PSO3_LayoutElem_SetTextBoxed(layout + 0x1C, table[self[0x70]][index],
 *  self + 0x74 + 16*(index + 2)) with the table at 0x80423D50 (8 bytes per row). r3 is the layout pointer (0 if
 *  none) or SetTextBoxed's result. */
void port_LayoutElem_SetTextBoxedViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4], value = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    g_w32(ctx, self + (index << 4) + AEMPC_TEXT_SLOT2, value);
    ctx->gpr[3] = g_u32(ctx, self + AEMPC_TEXT_LAYOUT);
    if (ctx->gpr[3] != 0) {
        const u32 layout = ctx->gpr[3] + LAYOUT_EMBEDDED_ELEM;
        const u32 row = AEMPC_TEXT_TABLE_B + (g_u32(ctx, self + AEMPC_VARIANT) << 3);   /* lis -0x7fbe; addi 0x3d50 */
        const u32 text = g_u32(ctx, row + (index << 2));
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, layout, text, self + ((index + 2) << 4) + AEMPC_TEXT_SLOT0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802DF284 PSO3_TCCAdAeMultiPlyConfirm_Dtor (22 instructions). Destructor: when self is not null, sets the vtable
 *  (self+0x18), runs PSO3_TCCMenuSeqBase_Dtor(self, 0) and frees the object when the delete flag (arg 4, signed
 *  16-bit) is positive. Returns self. */
void port_TCCAdAeMultiPlyConfirm_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self; ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCAdAeMultiPlyConfirm);   /* lis -0x7fb8; addi 0x33a0: vtable */
        guest_call(ctx, PSO3_TCCMenuSeqBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCCMenuSeqBase fields (named in readability round 3). */
enum {
    MENUSEQ_PREV_STATE = 0x38,   /* s32 previous menu state (-1 at start) */
};

/** 802DF2DC PSO3_TCCAdAeMultiPlyConfirm_Ctor (236 instructions). Constructor of the multi-player confirm menu
 *  (arg3 = object, arg4 = parent, arg5 = variant 0..3 stored at +0x70). Builds the AE package and its three layers
 *  (the menu goes to state 3 when a creation fails), sets the two text strings and the per-variant draw callbacks.
 *  Returns the object. */
void port_TCCAdAeMultiPlyConfirm_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], variant = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = variant;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCCMenuSeqBase_Ctor, self, parent, 0xD);          /* PSO3_TCCMenuSeqBase_Ctor(self, parent, 13) */
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCAdAeMultiPlyConfirm);                     /* lis -0x7fb8; addi 0x33a0: vtable */
    g_w32(ctx, self + OBJ_CLASS_ID, g_u32(ctx, GLOBAL_AEMPC_TYPE_WORD));
    g_w32(ctx, self + MENUSEQ_STATE, 0);
    g_w32(ctx, self + MENUSEQ_PREV_STATE, 0xFFFFFFFFu);
    g_w32(ctx, self + AEMPC_VARIANT, variant);
    g_w32(ctx, self + AEMPC_PACKAGE, 0);
    for (u32 i = 0; i < 3; i++) g_w32(ctx, self + AEMPC_LAYERS + 4 * i, 0);      /* the three layers */
    /* four text slots of 16 bytes each: colour 0xFF333333 (dark grey), then per-slot mode words */
    for (u32 i = 0; i < 4; i++) g_w32(ctx, self + AEMPC_TEXT_SLOT0 + AEMPC_SLOT_COLOR + 0x10 * i, 0xFF333333u);   /* lis -0xcd; addi 0x3333 */
    g_w32(ctx, self + AEMPC_TEXT_SLOT0 + AEMPC_SLOT_MODE, 1);
    g_w32(ctx, self + AEMPC_TEXT_SLOT1 + AEMPC_SLOT_MODE, 1);
    g_w32(ctx, self + AEMPC_TEXT_SLOT2 + AEMPC_SLOT_MODE, 2);
    g_w32(ctx, self + AEMPC_TEXT_SLOT3 + AEMPC_SLOT_MODE, 2);
    /* the two default strings (string group 0x26, entries 0 and 1) */
    g_w32(ctx, self + AEMPC_TEXT_SLOT0, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 0));
    g_w32(ctx, self + AEMPC_TEXT_SLOT1, guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x26, 1));
    g_w32(ctx, self + AEMPC_TEXT_SLOT2, 0);
    g_w32(ctx, self + AEMPC_TEXT_SLOT3, 0);
    ctx->gpr[3] = self;
    const s32 variant_now = (s32)g_u32(ctx, self + AEMPC_VARIANT);
    if (variant_now >= 0 && variant_now < 4) {
        /* the AE package; failing to create it (or a layer) sends the menu to state 3 */
        g_w32(ctx, self + AEMPC_PACKAGE, guest_call(ctx, PSO3_AePackage_CreateForLang, self, AEMPC_PACKAGE_RES, 1, 5));   /* AePackage_CreateForLang; lis -0x7fbe; addi 0x3d88 */
        if (g_u32(ctx, self + AEMPC_PACKAGE) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);          /* TCCMenuSeqBase_SetState(self, 3) */
        ctx->gpr[29] = AEMPC_LAYER_TABLE;                           /* lis -0x7fbe; addi 0x3d20 */
        for (u32 i = 0; i < 3; i++) {
            const u32 off = 4 * i;
            ctx->gpr[28] = i;
            ctx->gpr[30] = off;
            const u32 pkg = g_u32(ctx, self + AEMPC_PACKAGE);
            const u32 res = g_u32(ctx, AEMPC_LAYER_TABLE + g_u32(ctx, self + AEMPC_VARIANT) * 0xCu + off);
            g_w32(ctx, self + AEMPC_LAYERS + off, guest_call(ctx, PSO3_TAeLayer_Create, pkg, res, 1));
            if (g_u32(ctx, self + AEMPC_LAYERS + off) == 0) guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);
        }
        ctx->gpr[28] = 3;
        ctx->gpr[30] = 12;
        /* set the texts for this variant */
        const u32 row = g_u32(ctx, self + AEMPC_VARIANT) << 3;
        h129_g1_text(ctx, self, g_u32(ctx, AEMPC_TEXT_TABLE_A + row), self + AEMPC_TEXT_SLOT0);
        h129_g1_text(ctx, self, g_u32(ctx, AEMPC_TEXT_TABLE_A + row + 4), self + AEMPC_TEXT_SLOT1);
        if (g_u32(ctx, self + AEMPC_TEXT_SLOT2) != 0)
            h129_g1_text(ctx, self, g_u32(ctx, AEMPC_TEXT_TABLE_B + (g_u32(ctx, self + AEMPC_VARIANT) << 3)), self + AEMPC_TEXT_SLOT2);
        if (g_u32(ctx, self + AEMPC_TEXT_SLOT3) != 0)
            h129_g1_text(ctx, self, g_u32(ctx, AEMPC_TEXT_TABLE_B + (g_u32(ctx, self + AEMPC_VARIANT) << 3) + 4), self + AEMPC_TEXT_SLOT3);
        /* per-variant draw callbacks (variant n has n+1 callbacks, the ids count down) */
        switch ((s32)g_u32(ctx, self + AEMPC_VARIANT)) {
        case 0:
            h129_g1_draw(ctx, self, 0x4F, 0);
            break;
        case 1:
            h129_g1_draw(ctx, self, 0x67, 0);
            h129_g1_draw(ctx, self, 0x66, 1);
            break;
        case 2:
            h129_g1_draw(ctx, self, 0x83, 0);
            h129_g1_draw(ctx, self, 0x82, 1);
            h129_g1_draw(ctx, self, 0x81, 2);
            break;
        case 3:
            h129_g1_draw(ctx, self, 0xA3, 0);
            h129_g1_draw(ctx, self, 0xA2, 1);
            h129_g1_draw(ctx, self, 0xA1, 2);
            h129_g1_draw(ctx, self, 0xA0, 3);
            break;
        default:
            break;
        }
    }
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80305CD4 PSO3_SysFreeViaThunk2 (15 instructions). Frees r3 through PSO3_SysFree when it is non-null and the delete
 * flag r4 (signed 16 bit) is positive. Returns r3 unchanged. */
void port_SysFreeViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    if (self != 0 && (s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80305D5C PSO3_SysInit_Obj305d10_Term (14 instructions). Releases the object at -0x3AD8(r13) through
 *  PSO3_SysFreeViaThunk2(obj, 1) and clears the pointer. */
void port_SysInit_Obj305d10_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[3] = g_u32(ctx, GLOBAL_OBJ305D10);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_SysFreeViaThunk2, ctx->gpr[3], 1);
        g_w32(ctx, GLOBAL_OBJ305D10, 0);
    }
    port_frame_leave(ctx, 0x10);
}
