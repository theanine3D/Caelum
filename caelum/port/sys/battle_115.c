/* Hot-function batch115 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch115.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 4 */
/* Offset of layout element k (4..7) inside a slot table: the original computes (k & 3) * 8 + (k / 4) * 4. */
static u32 h115_g4_slotoff(u32 k) { return (k & 3u) * 8u + (k >> 2) * 4u; }

/* helper from draft 5 */
/* ---- batch115 group 5 ---- */

/* restore a callee-saved FPR the way the epilogue's psq_l + lfd pair does (ps0 as a double, ps1 as a single) */
static void h115_g5_frestore(CPUState* ctx, u32 r, f64 ps0, f64 ps1) {
    ctx->fpr[r] = ps0;
    ctx->ps1[r] = (f64)(f32)ps1;
}

/* Item_ReadEquipFields: float results from the constant pool, and the equip item types it checks */
#define F32_1_0 CONST_POOL_BELOW(0x73C8)   /* f32 1.0: default result */
#define F32_2_0 CONST_POOL_BELOW(0x73C4)   /* f32 2.0: result for the item-type 0x1A match */
#define F32_1_5 CONST_POOL_BELOW(0x73C0)   /* f32 1.5: result for the mag / slot-kind matches */

/** 80068B6C PSO3_Item_ReadEquipFields (120 instructions). Returns (in f1) a float picked by the equipped item's
 *  type (item+2: 0x1A, 0x24, 0x25, 0x26): default constant r2-0x73C8, or r2-0x73C4 / r2-0x73C0 when the
 *  slot item (slot kind 6, or slot kind 2 = mag) matches the byte patterns checked below. Args: r3 = item, r4 = player. */
void port_Item_ReadEquipFields(CPUState* ctx) {
    const u32 item = ctx->gpr[3], player = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = player;
    /* f31 = default result 1.0 */
    set_fpr(ctx, 31, g_f32(ctx, F32_1_0));
    const u32 type = g_u8(ctx, item + 2);   /* equipped item type */
    /* each item type has its own check of the slot item (and, for 0x24 / 0x25 / 0x26, of the mag); a match raises the result */
    if (type == 0x1A) {
        const u32 kind = guest_call(ctx, PSO3_Item_GetSlotKind6, player);
        if (kind) {
            const u32 b = guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, kind) & 0xFF;    /* byte +0xED (r3 passed through) */
            if (b == 0x1A) set_fpr(ctx, 31, g_f32(ctx, F32_2_0));
        }
    } else if (type == 0x26) {
        const u32 kind = guest_call(ctx, PSO3_Item_GetSlotKind6, player);
        ctx->gpr[31] = kind;
        const u32 mag = guest_call(ctx, PSO3_TObjPlayer_GetMag, player);
        ctx->gpr[30] = mag;
        if (kind && mag
            && (guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, kind) & 0xFF) == 1
            && (guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, kind) & 0xFF) == 5
            && (guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, mag) & 0xFF) == 0x28)
            set_fpr(ctx, 31, g_f32(ctx, F32_1_5));
    } else if (type == 0x24) {
        const u32 kind = guest_call(ctx, PSO3_Item_GetSlotKind6, player);
        ctx->gpr[30] = kind;
        const u32 mag = guest_call(ctx, PSO3_TObjPlayer_GetMag, player);
        ctx->gpr[31] = mag;
        if (kind && mag
            && (guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, kind) & 0xFF) == 2
            && (guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, kind) & 0xFF) == 5
            && (guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, mag) & 0xFF) == 0x26)
            set_fpr(ctx, 31, g_f32(ctx, F32_1_5));
    } else if (type == 0x25) {
        const u32 kind = guest_call(ctx, PSO3_Item_GetSlotKind6, player);
        ctx->gpr[30] = kind;
        const u32 mag = guest_call(ctx, PSO3_TObjPlayer_GetMag, player);
        ctx->gpr[31] = mag;
        if (kind && mag
            && (guest_call(ctx, PSO3_TObjFieldBase_GetU8_ED, kind) & 0xFF) == 6
            && (guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, kind) & 0xFF) == 6
            && (guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, mag) & 0xFF) == 0x27)
            set_fpr(ctx, 31, g_f32(ctx, F32_1_5));
    }
    ctx->fpr[1] = ctx->fpr[31];                                          /* fmr f1, f31 (ps0 only) */
    ctx->fpr[31] = saved_f31;                                               /* psq_l then lfd restore f31 */
    ctx->ps1[31] = (double)(float)saved_ps31;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define AREAEVT_TABLE SMALL_DATA(-0x52F0)       /* u32: -> table of {-> sub-table, count} (8 bytes each), indexed by kind */
#define SETDAT_FILE_BUF     G_SETDAT_FILE_BUF   /* u32 -> the 0x8000-byte read buffer */
#define SETDAT_FILE_BUF_CAP G_SETDAT_FILE_BUF_CAP   /* s32 capacity of that buffer */
/** 80123158 PSO3_Set_FindObjectEntry (125 instructions). Checks that table entry [kind][group][entry] exists, builds the
 * object-set file name from that entry's name word (extension by game variant for kind 0 / 0x12), reads the file into
 * the shared buffer, byte-swaps its 0x44-byte records, assigns ids and loads the chunk into the set (r3).
 * r3 = set, r4 = kind (table row), r5 = group, r6 = entry. Returns 1 on success, 0 when anything is missing. */
void port_Set_FindObjectEntry(CPUState* ctx) {
    enum { TBL_STRIDE = 8, ENTRY_STRIDE = 0xC, RECORD_SIZE = 0x44 };
    const u32 setObj = ctx->gpr[3];
    const s32 kind = (s32)ctx->gpr[4];
    const s32 group = (s32)ctx->gpr[5];
    const s32 entry = (s32)ctx->gpr[6];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    u32 result = 0;
    ctx->gpr[30] = setObj;
    ctx->gpr[31] = (u32)kind;
    ctx->gpr[26] = (u32)group;
    ctx->gpr[25] = (u32)entry;
    do {
        /* needs a current scene (sub-scene or scene object) */
        if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0) {
            if (guest_call(ctx, PSO3_Scene_GetCurrentSceneObj) == 0) break;
        }
        /* range-check [kind][group][entry] in the three-level table: each level is { pointer, count } rows of 8 bytes */
        const u32 kindTable = g_u32(ctx, AREAEVT_TABLE);
        const u32 kindOff = (u32)kind << 3;
        const u32 groupTable = g_u32(ctx, kindTable + kindOff);
        if (groupTable == 0 || (s32)(g_u32(ctx, kindTable + kindOff + 4) - 1) < group) {
            ctx->cr &= ~0x02000000u;
            guest_call(ctx, PSO3_Nop, G_STR_NOT_FOUND_SET /* lis -0x7fc1; addi 0xb60 */);   /* PSO3_Nop (debug print) */
            break;
        }
        const u32 groupOff = (u32)group << 3;
        const u32 entryTable = g_u32(ctx, groupTable + groupOff);
        if (entryTable == 0 || (s32)(g_u32(ctx, groupTable + groupOff + 4) - 1) < entry) {
            ctx->cr &= ~0x02000000u;
            guest_call(ctx, PSO3_Nop, G_STR_NOT_FOUND_SET /* lis -0x7fc1; addi 0xb60 */);
            break;
        }
        /* build the file name of the entry */
        const u32 nameWord = g_u32(ctx, entryTable + (u32)entry * ENTRY_STRIDE);
        ctx->gpr[29] = nameWord;
        u32 ext = 0;                                                /* extension string, 0 = none */
        if (kind == 0 || kind == 0x12) {
            const s32 variant = (s32)guest_call(ctx, PSO3_Mode_GetVariantKind);
            if (variant == 1) ext = G_STR_O_C1_DAT;                    /* lis -0x7fc1; addi 0xb70 */
            else if (variant == 2) ext = G_STR_O_D_DAT;               /* lis -0x7fc1; addi 0xb7c */
            else if (variant == 0) ext = G_STR_O_DAT;               /* lis -0x7fc1; addi 0xb58 */
        } else {
            ext = G_STR_O_DAT;                                      /* lis -0x7fc1; addi 0xb58 */
        }
        if (ext) guest_call(ctx, PSO3_BuildAssetFileName, sp + 8, nameWord, ext);
        /* read the file into the shared buffer; it must fit the buffer size */
        const s32 size = (s32)guest_call(ctx, PSO3_File_Read_8004D528, sp + 8, g_u32(ctx, SETDAT_FILE_BUF));
        ctx->gpr[28] = (u32)size;
        if (size < 0) break;
        if (size > g_s32(ctx, SETDAT_FILE_BUF_CAP)) break;
        /* byte-swap each record and clear its halfword at +2 */
        u32 rec = g_u32(ctx, SETDAT_FILE_BUF);
        ctx->gpr[27] = rec;
        const u32 recCount = (u32)size / RECORD_SIZE;
        ctx->gpr[26] = recCount;
        ctx->gpr[29] = 0;
        for (s32 i = 0; i < (s32)recCount; i++) {
            ctx->gpr[25] = (u32)i;
            guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk7, rec);
            g_w16(ctx, rec + 2, 0);
            rec += RECORD_SIZE;
            ctx->gpr[27] = rec;
        }
        /* assign ids and load the chunk into the set */
        ctx->gpr[25] = recCount;
        guest_call(ctx, PSO3_ObjectSet_AssignIds, g_u32(ctx, SETDAT_FILE_BUF), recCount, (u32)kind);
        guest_call(ctx, PSO3_SetData_LoadObjectSetsChunk, setObj, g_u32(ctx, SETDAT_FILE_BUF), (u32)size);
        result = 1;
    } while (0);
    ctx->gpr[3] = result;
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 8012EFB8 PSO3_ShortCut_IsActive_Thunk2 (8 instructions). Thunk: returns PSO3_ShortCut_IsActive(). */
void port_ShortCut_IsActive_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_ShortCut_IsActive, self);
    port_frame_leave(ctx, 0x10);
}

/* fields of a technique effect object (TTecFoie / TTecBarta / TTecProjectile) */
enum {
    TEC_TARGET          = 0x1C,   /* -> the target field object, 0 = gone */
    TEC_POS             = 0x20,   /* f32[3]: position */
    TEC_KIND            = 0xC6,   /* s16: effect ring type / level index into the effect table */
    TEC_TARGET_ID       = 0xC8,   /* u16: field object id of the target */
    TEC_OBJECTS         = 0x130   /* -> u32[]: attached objects that follow the position */
};

/** 8013A194 PSO3_TTecFoie_Update (45 instructions). Per-frame update of the Foie tech effect: finds its field object
 *  (id at +0xC8); if gone, marks itself for delete; else moves every sub-object to the effect position, steps the
 *  projectile, advances the lifetime and applies the tech to the targets. Argument r3 = effect object. */
void port_TTecFoie_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self;
    const u32 target = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, g_u16(ctx, self + TEC_TARGET_ID));   /* FieldObj_FindById */
    g_w32(ctx, self + TEC_TARGET, target);
    if (g_u32(ctx, self + TEC_TARGET) == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);                                   /* UIObject_MarkForDelete */
    } else {
        const u32 table = G_FOIE_EFFECT_TABLE /* lis -0x7fc1; addi 0x1724 */;
        u32 i = 0, off = 0;
        ctx->gpr[30] = table;
        ctx->gpr[29] = 0; ctx->gpr[31] = 0;
        /* the sub-object count is read from table[kind * 8 + 4] each pass (kind = s16 at +0xC6) */
        while (i < g_u32(ctx, table + (u32)(g_s16(ctx, self + TEC_KIND) << 3) + 4)) {
            const u32 sub = g_u32(ctx, g_u32(ctx, self + TEC_OBJECTS) + off);
            if (sub) guest_call(ctx, PSO3_TObj_SetPos70, sub, self + TEC_POS);          /* TObj_SetPos70 */
            i++; off += 4;
            ctx->gpr[29] = i; ctx->gpr[31] = off;
        }
        guest_call(ctx, PSO3_TEffect_StepProjectile, self);                                   /* TEffect_StepProjectile */
        guest_call(ctx, PSO3_TEffect_AdvanceLifetime, self);                                   /* TEffect_AdvanceLifetime */
        guest_call(ctx, PSO3_TechArea_ApplyToTargetsAlt, self, 1);                                /* TechArea_ApplyToTargetsAlt */
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { TIMERDEL_FRAMES = 0x38, TIMERDEL_FRAME_LIMIT = 0x46 };   /* TTimerDeleteC: frame counter; frames until it deletes itself (70) */

/** 80148964 PSO3_TTimerDeleteC_Update (14 instructions). Counts frames in field +0x38 and marks the UI object for
 * deletion once the counter reaches 70 (0x46). */
void port_TTimerDeleteC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    g_w32(ctx, self + TIMERDEL_FRAMES, g_u32(ctx, self + TIMERDEL_FRAMES) + 1);
    if (g_s32(ctx, self + TIMERDEL_FRAMES) >= TIMERDEL_FRAME_LIMIT) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    /* below 0x46 the original leaves r3 = self */
    port_frame_leave(ctx, 0x10);
}

/* symbol-chat glyph grid constants (constant pool) */
#define F32_32_0 CONST_POOL_BELOW(0x5870)   /* f32 32.0 */
#define F32_40_0 CONST_POOL_BELOW(0x5894)   /* f32 40.0: row height / column pitch */
#define F32_9_0  CONST_POOL_BELOW(0x588C)   /* f32 9.0 */
#define F32_10_0 CONST_POOL_BELOW(0x5880)   /* f32 10.0 */
#define F32_16_0 CONST_POOL_BELOW(0x5890)   /* f32 16.0: offset of the second part from the first */

/* TWindowBase fields and the window row record (same names as the other port files) */
enum { WINDOW_PARTS = 0x24, WINDOW_MAX_ENTRIES = 0x7A, WINDOW_SLOT_TABLE = 0x84,
       TDBROW_Y = 0x14, TDBROW_CLIP_LO = 0x40, TDBROW_CLIP_HI = 0x48 };

/* TWindowSubSymbolChat window part fields (named in readability round 3). */
enum {
    SPART_X = 0xC,   /* f32 x position of the window part */
    SPART_Y = 0x10,   /* f32 y position of the window part */
};

/** 801811F4 PSO3_TWindowSubSymbolChatParts_DrawPartsGridGlyphs (121 instructions). Lays the symbol-chat parts out on a
 * grid: for every row (one per outer step) whose y lies inside the clip rect it places up to 4 glyph parts left to
 * right, moves the template parts, then updates all window parts.
 * r3 = window, r4 = layout info (clip rect floats at +0x14, +0x40, +0x48). */
void port_TWindowSubSymbolChatParts_DrawPartsGridGlyphs(CPUState* ctx) {
    enum { WIN_LIST_A = 0x80 };
    const u32 self = ctx->gpr[3], info = ctx->gpr[4];
    u32 saved_gpr[32];
    f64 saved_fpr_ps0[32], saved_fpr_ps1[32];
    for (u32 r = 23; r <= 31; r++) saved_gpr[r] = ctx->gpr[r];
    for (u32 r = 24; r <= 31; r++) { saved_fpr_ps0[r] = ctx->fpr[r]; saved_fpr_ps1[r] = ctx->ps1[r]; }
    const u32 sp = port_frame_enter(ctx, 0xC0);
    for (u32 r = 24; r <= 31; r++) port_save_fpr(ctx, sp + 0x40 + 0x10 * (r - 24), r);
    /* the original keeps these in r29 / r28 / r31 */
    ctx->gpr[29] = info;
    ctx->gpr[28] = self;
    ctx->gpr[31] = 0;
    const u32 entry1 = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 1);
    ctx->gpr[30] = entry1;
    const u32 entry0 = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 0);
    ctx->gpr[25] = entry0;
    /* f29 = 32.0, f30 = 40.0 (row height), f31 = int-to-float magic double */
    const f32 k29 = g_f32(ctx, F32_32_0);
    const f32 k30 = g_f32(ctx, F32_40_0);
    const f64 magic = read_f64(ctx, G_F64_INT_BIAS_803F37D0);                      /* lis -0x7fc1; lfd 0x37d0: 2^52 + 2^31 */
    set_fpr(ctx, 29, k29);
    set_fpr(ctx, 30, k30);
    ctx->fpr[31] = magic;
    ctx->gpr[24] = 0;
    ctx->gpr[26] = 0x43300000u;
    s32 slot = 0;                                                   /* r24: glyph slot index */
    s32 row = 0;                                                    /* r31: row index */
    /* one pass per row of 4 glyph slots */
    while (slot < g_s16(ctx, self + WINDOW_MAX_ENTRIES)) {
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 0xC, (u32)row ^ 0x80000000u);
        /* y of this row; rows outside the clip rect (info+0x40 .. info+0x48) are skipped */
        float f2 = g_f32(ctx, info + TDBROW_Y);
        const float f0 = g_f32(ctx, info + TDBROW_CLIP_LO);
        const float f1a = (float)(read_f64(ctx, sp + 8) - magic);
        const float f3 = (float)(k30 * f1a);
        f2 = (float)(f2 + f3);
        const float f1 = (float)(k29 + f2);
        set_fpr(ctx, 1, f1);
        int skip = 1;
        if (!(f1 < f0)) {
            const float top = g_f32(ctx, info + TDBROW_CLIP_HI);
            if (!(f2 > top)) skip = 0;
        }
        if (skip) {
            slot += 4;
            ctx->gpr[24] = (u32)slot;
        } else {
            /* place up to 4 glyph parts left to right in this row */
            const float yBase = (float)(g_f32(ctx, F32_9_0) + f3);    /* f24 */
            const float k25 = g_f32(ctx, F32_40_0);
            const f64 magic2 = read_f64(ctx, G_F64_INT_BIAS_803F37D0);
            const float k27 = g_f32(ctx, F32_10_0);
            const float k28 = g_f32(ctx, F32_16_0);
            set_fpr(ctx, 24, yBase);
            set_fpr(ctx, 25, k25);
            ctx->fpr[26] = magic2;
            set_fpr(ctx, 27, k27);
            set_fpr(ctx, 28, k28);
            ctx->gpr[27] = 0x43300000u;
            for (s32 col = 0; col < 4; col++, slot++) {
                ctx->gpr[23] = (u32)col;
                ctx->gpr[24] = (u32)slot;
                if (slot >= g_s16(ctx, self + WINDOW_MAX_ENTRIES)) break;
                g_w32(ctx, sp + 8, 0x43300000u);
                g_w32(ctx, sp + 0xC, (u32)col ^ 0x80000000u);
                set_fpr(ctx, 0, (float)(read_f64(ctx, sp + 8) - magic2));
                fmadds_to_fpr(ctx, 0, 25, 0, 27);                          /* f0 = f25 * f0 + f27 */
                write_f32(ctx, entry0 + SPART_X, ctx->fpr[0]);
                write_f32(ctx, entry0 + SPART_Y, yBase);
                write_f32(ctx, entry1 + SPART_X, (float)(k28 + g_f32(ctx, entry0 + SPART_X)));
                write_f32(ctx, entry1 + SPART_Y, (float)(k28 + g_f32(ctx, entry0 + SPART_Y)));
                const u32 listA = g_u32(ctx, g_u32(ctx, self + WIN_LIST_A));
                const u32 listB = g_u32(ctx, g_u32(ctx, self + WINDOW_SLOT_TABLE));
                guest_call(ctx, PSO3_TWindowPart_SetFlagAndRectAlt, entry1, (u32)(s32)(s16)slot, listA, listB);
                guest_call(ctx, PSO3_WinParts_UpdateAll, self, self + WINDOW_PARTS, info);
            }
        }
        row++;
        ctx->gpr[31] = (u32)row;
        ctx->gpr[24] = (u32)slot;
    }
    for (u32 r = 24; r <= 31; r++) h115_g5_frestore(ctx, r, saved_fpr_ps0[r], saved_fpr_ps1[r]);
    for (u32 r = 23; r <= 31; r++) ctx->gpr[r] = saved_gpr[r];
    port_frame_leave(ctx, 0xC0);
}

/** 8019ABC0 PSO3_TObjPathObj_CreateRandomAlt_2 (19 instructions). Allocates a 0xC4-byte path object from the game heap and,
 *  if the allocation succeeded, constructs it with PSO3_TObjPathObj_CreateRandomAlt(obj, [r13-0x5054], self).
 *  Returns the object (or 0 when the heap returned NULL). */
void port_TObjPathObj_CreateRandomAlt_2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* allocate the 0xC4-byte object; construct it only when the heap returned memory */
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xC4);
    ctx->gpr[3] = obj;
    ctx->gpr[0] = obj;
    if (obj) {
        const u32 arg4 = g_u32(ctx, G_WEIGHT_OWNER_PTR);
        const u32 made = guest_call(ctx, PSO3_TObjPathObj_CreateRandomAlt, obj, arg4, self);
        ctx->gpr[0] = made;
    }
    ctx->gpr[3] = ctx->gpr[0];
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObjPathObj fields and constants */
enum { PATHOBJ_VTABLE = 0x18, PATHOBJ_SPEED_A = 0x90, PATHOBJ_SPEED_B = 0x94, PATHOBJ_MODEL = 0x98, PATHOBJ_MOTION = 0x9C,
       PATHOBJ_START_TIME = 0xA0, PATHOBJ_RANDOM_INT = 0xC0 };
#define F32_RAND_SCALE G_F32_RAND_SCALE   /* f32 2^-15 (3.0517578125e-05): maps a rand() value to 0..1 */
#define F32_1_0_ALT CONST_POOL_BELOW(0x5234)      /* f32 1.0 */
#define F32_10000_0 CONST_POOL_BELOW(0x522C)      /* f32 10000.0: initial value of +0x90 / +0x94 */
#define F32_4_0 G_F32_4_0          /* f32 4.0 */
#define F32_30_0 G_F32_30_0         /* f32 30.0 */
#define F32_150_0 G_F32_150_0_80582118        /* f32 150.0: base of the random value (150 + 30 * 4 * rand) */

#define SDA_PATH_BINMODEL G_SDA_PATH_BINMODEL   /* u32: -> the bin model the path objects take model and motion from */
/** 8019B180 PSO3_TObjPathObj_CreateRandomAlt (72 instructions). Builds a path object (constructor, vtable 0x80466A00),
 * fetches model entry 0 and motion 0 from the BinModel table, picks a random start time within the motion (+0xA0),
 * samples the motion for its angles, sets +0x90/+0x94 to a constant and a random speed (+0xC0).
 * r3 = object (the constructor's other arguments pass through). Returns the object. */
void port_TObjPathObj_CreateRandomAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObjPathObj_Ctor, self, arg4, arg5, arg6);
    g_w32(ctx, self + PATHOBJ_VTABLE, G_VTBL_PATH_PROJECTILE_A);                           /* lis -0x7fba; addi 0x6a00 */
    const u32 bin = g_u32(ctx, SDA_PATH_BINMODEL);
    g_w32(ctx, self + PATHOBJ_MODEL, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, bin, 0));
    g_w32(ctx, self + PATHOBJ_MOTION, guest_call(ctx, PSO3_BinModel_GetMotion, bin, 0));
    /* random start time inside the motion: rand * 2^-15 * (motion length - 1) */
    u32 rnd = guest_call(ctx, SDK_rand);
    const u32 motion = g_u32(ctx, self + PATHOBJ_MOTION);
    const u32 motionWord = g_u32(ctx, motion + 4);                  /* motion length (int bits) */
    g_w32(ctx, sp + 0xC, rnd ^ 0x80000000u);
    g_w32(ctx, sp + 0x14, motionWord);
    g_w32(ctx, sp + 8, 0x43300000u);
    g_w32(ctx, sp + 0x10, 0x43300000u);
    {
        const float f4 = (float)(read_f64(ctx, sp + 8) - read_f64(ctx, G_BIAS_DBL_PATH_SIGNED));       /* lis -0x7fbf; lfd 0x1ec8 */
        const float f3 = (float)(g_f32(ctx, F32_RAND_SCALE) * f4);
        const float f1 = (float)(read_f64(ctx, sp + 0x10) - read_f64(ctx, G_SAMPLE_BIAS_ADDR));    /* lis -0x7fbf; addi 0x1ed0 */
        const float f0 = (float)(f1 - g_f32(ctx, F32_1_0_ALT));
        write_f32(ctx, self + PATHOBJ_START_TIME, (float)(f0 * f3));
    }
    guest_call(ctx, PSO3_NjMotion_SampleAndComputeAnglesC, self);
    {
        const float k = g_f32(ctx, F32_10000_0);
        write_f32(ctx, self + PATHOBJ_SPEED_A, k);
        write_f32(ctx, self + PATHOBJ_SPEED_B, k);
    }
    /* random integer value (+0xC0) = 150 + 30 * (4 * rand * 2^-15), converted with fctiw */
    rnd = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + 0x1C, rnd ^ 0x80000000u);
    g_w32(ctx, sp + 0x18, 0x43300000u);
    {
        const float f4 = (float)(read_f64(ctx, sp + 0x18) - read_f64(ctx, G_BIAS_DBL_PATH_SIGNED));
        const float f3 = (float)(g_f32(ctx, F32_RAND_SCALE) * f4);
        const float f2 = (float)(g_f32(ctx, F32_4_0) * f3);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 1, g_f32(ctx, F32_30_0));
        set_fpr(ctx, 0, g_f32(ctx, F32_150_0));
        fmadds_to_fpr(ctx, 0, 1, 2, 0);                                    /* f0 = f1 * f2 + f0 */
        u64 bits, converted;
        { union { f64 d; u64 u; } x = { ctx->fpr[0] }; bits = x.u; }
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) bits = converted;
        g_w32(ctx, sp + 0x20, (u32)(bits >> 32));
        g_w32(ctx, sp + 0x24, (u32)bits);
        g_w32(ctx, self + PATHOBJ_RANDOM_INT, (u32)bits);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TAdChrSelPlyPlateGC fields (same names as sys/ad_chr_sel_ply_plate_gc.c and sys/ccad_multi_ply_chr_select.c) */
enum { PLATE_FRAME_COUNTER = 0x1C, PLATE_QUAD_GROUP_STRIDE = 0x60,
       PLATE_CELL_A = 0x24, PLATE_CELL_B = 0x28,   /* x / y of the cell record at [slot * 0x60 + column * 0x20] */
       PLATE_CELL_VEC = 0x384,                      /* vec2 per [slot][column] (0x18 per slot, 8 per column) */
       PLATE_CHANNELS = 0x444, PLATE_POS = 0x4A4, PLATE_CELLS = 0x4AC, PLATE_ACTIVE_CELLS = 0x4DC,
       PLATE_SEL_COL = 0x4EC, PLATE_LOCKED = 0x4F8 };
#define PLATE_SEL_SLOT_ADDR G_PLATE_SEL_SLOT_ADDR   /* s32: selected plate slot (0..3) */

/** 8019E9CC PSO3_Vec2_Copy_Thunk (42 instructions). Copies the 2-float vector at arg4 into slot [arg5][arg6] of the
 *  table at self+0x384 (stride 0x18 per arg5, 8 per arg6), then writes slot value + the base vector (self+0x4A4/0x4A8)
 *  into the table at self+0x24 (stride 0x60 per arg5, 0x20 per arg6) and clears the word at self+0x444+arg5*0xC+arg6*4.
 *  Returns the address of that cleared word. */
void port_Vec2_Copy_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 row24 = arg5 * 0x18u;              /* r30 */
    const u32 col8 = arg6 << 3;                  /* r31 */
    ctx->gpr[28] = arg5; ctx->gpr[30] = row24; ctx->gpr[31] = col8; ctx->gpr[27] = self; ctx->gpr[29] = arg6;
    /* copy the vector into the slot table */
    const u32 slot = self + (row24 + col8 + PLATE_CELL_VEC);
    ctx->gpr[3] = slot;
    guest_call(ctx, PSO3_Vec2_Copy_8002AE98, slot, arg4);    /* PSO3_Vec2_Copy(dst = slot, src = arg4) */
    /* write slot + base vector (self+0x4A4 / +0x4A8) into the second table */
    const u32 src = self + row24 + col8;         /* r5: slot - 0x384 */
    const u32 dst = self + arg5 * PLATE_QUAD_GROUP_STRIDE + (arg6 << 5);   /* r6 */
    float v = g_f32(ctx, src + PLATE_CELL_VEC);
    write_f32(ctx, dst + PLATE_CELL_A, v);
    v = g_f32(ctx, src + PLATE_CELL_VEC + 4);
    write_f32(ctx, dst + PLATE_CELL_B, v);
    float x = g_f32(ctx, src + PLATE_CELL_VEC);
    float base = g_f32(ctx, self + PLATE_POS);
    write_f32(ctx, dst + PLATE_CELL_A, (float)((double)x + (double)base));
    float y = g_f32(ctx, src + PLATE_CELL_VEC + 4);
    base = g_f32(ctx, self + PLATE_POS + 4);
    set_fpr(ctx, 1, y);
    set_fpr(ctx, 0, (float)((double)y + (double)base));
    write_f32(ctx, dst + PLATE_CELL_B, ctx->fpr[0]);
    /* clear the word for this slot */
    const u32 cleared = self + arg5 * 0xCu + (arg6 << 2);
    g_w32(ctx, cleared + PLATE_CHANNELS, 0);
    ctx->gpr[3] = cleared;
    ctx->gpr[4] = 0;
    ctx->gpr[5] = src;
    ctx->gpr[6] = dst;
    ctx->gpr[0] = arg6 << 2;
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8019F090 PSO3_TAdChrSelPlyPlateGC_UpdateListInput (109 instructions). Per-frame update of the admin character
 * select plate list: lays out the slot quads, moves the cursor of the current list up/down with pad repeat (wrapping
 * around, with a cursor sound) and sets the "confirmed" flag (+0x4F8) when the A-type button (mask 4) is pressed.
 * r3 = plate object. Returns the PSO3_Pad_IsPressed result of the last check (left in r3). */
void port_TAdChrSelPlyPlateGC_UpdateListInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 PAD = G_BATTLE_SEAT_TABLE + 0x20u;      /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* count frames, then lay out the slot quads */
    g_w32(ctx, self + PLATE_FRAME_COUNTER, g_u32(ctx, self + PLATE_FRAME_COUNTER) + 1);
    guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_LayoutSlotQuads, self);
    if (g_u32(ctx, self + PLATE_ACTIVE_CELLS + g_u32(ctx, self + PLATE_SEL_COL) * 4) != 0 && g_u32(ctx, self + PLATE_LOCKED) == 0) {
        /* cursor of the current list: pad up (0x10) / down (0x20) with repeat, each plays a cursor sound */
        ctx->gpr[30] = PAD;
        if (guest_call(ctx, PSO3_Pad_IsPressedRepeatWithStick, PAD, 0x10, 6, 1)) {          /* PSO3_Pad_IsPressedRepeatWithStick: up */
            guest_call(ctx, PSO3_SE_Play_80130608, 0x52D00u, 0, 0, 0);
            const u32 cur = self + g_u32(ctx, PLATE_SEL_SLOT_ADDR) * 0xC + g_u32(ctx, self + PLATE_SEL_COL) * 4 + PLATE_CELLS;
            g_w32(ctx, cur, g_u32(ctx, cur) - 1);
        }
        if (guest_call(ctx, PSO3_Pad_IsPressedRepeatWithStick, PAD, 0x20, 6, 1)) {          /* down */
            guest_call(ctx, PSO3_SE_Play_80130608, 0x52D00u, 0, 0, 0);
            const u32 cur = self + g_u32(ctx, PLATE_SEL_SLOT_ADDR) * 0xC + g_u32(ctx, self + PLATE_SEL_COL) * 4 + PLATE_CELLS;
            g_w32(ctx, cur, g_u32(ctx, cur) + 1);
        }
        /* wrap the cursor into 0 .. count-1 */
        {
            const u32 idx4 = g_u32(ctx, self + PLATE_SEL_COL) * 4;
            const u32 cur = self + g_u32(ctx, PLATE_SEL_SLOT_ADDR) * 0xC + idx4 + PLATE_CELLS;
            const s32 count = g_s32(ctx, self + idx4 + PLATE_ACTIVE_CELLS);
            if (g_s32(ctx, cur) > count - 1) g_w32(ctx, cur, 0);
        }
        {
            const u32 idx4 = g_u32(ctx, self + PLATE_SEL_COL) * 4;
            const u32 cur = self + g_u32(ctx, PLATE_SEL_SLOT_ADDR) * 0xC + idx4 + PLATE_CELLS;
            if (g_s32(ctx, cur) < 0) g_w32(ctx, cur, g_u32(ctx, self + idx4 + PLATE_ACTIVE_CELLS) - 1);
        }
    }
    /* A-type button (mask 4) confirms once */
    guest_call(ctx, PSO3_Pad_IsPressed, PAD, 4);
    if (ctx->gpr[3] != 0 && g_u32(ctx, self + PLATE_LOCKED) == 0) g_w32(ctx, self + PLATE_LOCKED, 1);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801A96B8 PSO3_TAdMultiSaveGC_Render (9 instructions). Fetches the TAdDrawLineCtrl instance; the original compares it
 *  with 1 (cr0) and returns it in r3. */
void port_TAdMultiSaveGC_Render(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance);                                             /* TAdDrawLineCtrl_GetInstance, left in r3 */
    /* CHECK: the original's cmpwi r3,1 sets cr0, which is not mirrored (nothing reads it) */
    port_frame_leave(ctx, 0x10);
}

/** 801B09F0 PSO3_Bits32_ClearViaThunk4 (10 instructions). Clears the Bits32 record number r4 (records are 0x18 bytes
 *  apart) of the array at r3 by calling PSO3_Bits32_Clear_Thunk4 on it. */
void port_Bits32_ClearViaThunk4(CPUState* ctx) {
    const u32 base = ctx->gpr[3], index = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[0] = index * 0x18u;                                         /* mulli r0, r4, 0x18 */
    ctx->gpr[3] = base + index * 0x18u;
    guest_call(ctx, PSO3_Bits32_Clear_Thunk4, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

#define F32_12_0 CONST_POOL_BELOW(0x44F0)   /* f32 12.0: weapon-trail time limit */
#define TRAILTBL_TYPE4 G_TRAILTBL_TYPE4     /* key-track table for model type 4 */
#define TRAILTBL_TYPE3 G_SHARK_TABLES     /* key-track table for model type 3 */
#define SHARK_SCALE_TABLE G_SHARK_SCALE_TABLE  /* per-model scale vectors (0xC bytes each) */
/** 80205B84 PSO3_TCFigureShark_UpdateWeaponTrail (77 instructions). While the time value at self+0xC0 is below the limit
 *  constant, looks up the key of the weapon-trail key track for the current model (type 3: table 0x804D6AB0 and slot 0,
 *  type 4: table 0x804D6AC8 and slot 1; indexed by self+0x540), transforms the key's points with the creature's
 *  position, Y rotation and the model scale (Nj matrix push/translate/rotate/scale/calc/pop) into a local buffer and
 *  hands it to virtual method 0x18 of the trail object self+0x544+slot*4 (if any). */
void port_TCFigureShark_UpdateWeaponTrail(CPUState* ctx) {
    enum { TIME = 0xC0, SHARK_MOTION_ID = 0xB8, SHARK_TYPE = 0x540, SHARK_TRACE_A = 0x544,
           SHARK_TRACE_VTABLE = 0x18, SHARK_TRACE_VSLOT_POINTS = 0x18 };
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[31] = self;
    /* only while the time (f1) is below the limit (f0 = 12.0) */
    set_fpr(ctx, 0, g_f32(ctx, F32_12_0));
    set_fpr(ctx, 1, g_f32(ctx, self + TIME));
    if (!(ctx->fpr[1] < ctx->fpr[0])) goto done;       /* fcmpo + bge: skip unless time < limit (NaN skips) */
    {
        const s32 type = g_s16(ctx, self + SHARK_MOTION_ID);
        u32 key = 0, slot = saved_r29;
        if (type == 4) {
            const u32 table = TRAILTBL_TYPE4;                 /* lis -0x7fb3; addi 0x6ac8 */
            const u32 track = g_u32(ctx, table + (g_u32(ctx, self + SHARK_TYPE) << 2));
            key = guest_call(ctx, PSO3_KeyTrack_FindKeyAtTime, track);     /* PSO3_KeyTrack_FindKeyAtTime (time in f1) */
            slot = 1;
        } else if (type == 3) {
            const u32 table = TRAILTBL_TYPE3;                 /* lis -0x7fb3; addi 0x6ab0 */
            const u32 track = g_u32(ctx, table + (g_u32(ctx, self + SHARK_TYPE) << 2));
            key = guest_call(ctx, PSO3_KeyTrack_FindKeyAtTime, track);     /* PSO3_KeyTrack_FindKeyAtTime (time in f1) */
            slot = 0;
        } else {
            key = 0;                                       /* other model types: no trail */
        }
        ctx->gpr[29] = slot; ctx->gpr[30] = key;
        if (key == 0) { ctx->gpr[3] = 0; goto done; }
        /* transform the key points with position, Y rotation and scale into the local buffer at sp+0x20 */
        guest_call(ctx, PSO3_TCFigureCreatureBase_GetPosAndRot_802107AC, self, sp + 0x14, sp + 8);   /* GetPosAndRot(self, &pos, &rot) */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                      /* Nj_PushMatrix */
        guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);                   /* Nj_UnitMatrix(current) */
        guest_call(ctx, PSO3_Nj_Translate_80388288, sp + 0x14);           /* Nj_Translate(&pos) */
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, sp + 0xC));   /* Nj_RotateY(current, rot.y) */
        const u32 model = g_u32(ctx, self + SHARK_TYPE);
        guest_call(ctx, PSO3_Nj_ScaleV_80388228, SHARK_SCALE_TABLE + model * 0xCu);   /* Nj_ScaleV; lis -0x7fb9; addi 0x249c */
        guest_call(ctx, PSO3_Nj_CalcPoints_80386FBC, 0, key, sp + 0x20, 2);  /* Nj_CalcPoints(current, key, out, 2) */
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                      /* Nj_PopMatrix */
        /* hand the points to virtual method 0x18 of the trail object, if any */
        const u32 trail = g_u32(ctx, self + (slot << 2) + SHARK_TRACE_A);
        ctx->gpr[3] = trail;
        if (trail) {
            const u32 method = g_u32(ctx, g_u32(ctx, trail + SHARK_TRACE_VTABLE) + SHARK_TRACE_VSLOT_POINTS);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, trail, sp + 0x20, sp + 0x2C);
        }
    }
done:
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

enum { CARDSLOT_VTABLE = 0xA8 };   /* the object stores its base vtable (G_VTABLE_CARDSLOT) here */

/** 8021449C PSO3_SysFree_Thunk15 (18 instructions). Destructor thunk: when r3 (object) is not null, stores the base
 *  vtable 0x804747DC at +0xA8 and, if (s16)r4 > 0, frees the object (PSO3_SysFree). Returns the object. */
void port_SysFree_Thunk15(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (self) {
        g_w32(ctx, self + CARDSLOT_VTABLE, G_VTABLE_CARDSLOT);                            /* lis -0x7fb9; addi 0x47dc */
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022DCF4 PSO3_ByteSwap16At2And16Alt47 (20 instructions). Byte-swaps the 16-bit field at +2, then the 9 entries of
 *  16 bytes starting at +0xC (each through ByteSwap16InPlace_Thunk20). Argument r3 = record. */
void port_ByteSwap16At2And16Alt47(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                                       /* ByteSwap16AtPlus2 */
    for (u32 i = 0; i < 9; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = i * 0x10;
        guest_call(ctx, PSO3_ByteSwap16InPlace_Thunk20, self + i * 0x10 + 0xC);                  /* ByteSwap16InPlace_Thunk20 */
    }
    ctx->gpr[30] = 9; ctx->gpr[31] = 9 * 0x10;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8022DF40 PSO3_ByteSwap16At2And32Alt43 (13 instructions). Byte-swaps the 16-bit field at self+2 and the 32-bit word at
 *  self+0xC8 in place. Returns self+0xC8. */
void port_ByteSwap16At2And32Alt43(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 0xC8);
    ctx->gpr[3] = self + 0xC8;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022E688 PSO3_ByteSwap16At2And16Alt33_Send (13 instructions). Byte-swaps the packet fields of the packet at r3, then
 *  sends it (PSO3_Packet_Send). Host effect: network send. Returns Packet_Send's result. */
void port_ByteSwap16At2And16Alt33_Send(CPUState* ctx) {
    const u32 pkt = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = pkt;
    guest_call(ctx, PSO3_ByteSwap16At2And16Alt33, pkt);
    guest_call(ctx, PSO3_Packet_Send, pkt);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022E718 PSO3_Packet_Init_Thunk12 (16 instructions). Initialises a packet header (PSO3_Packet_Init), then sets
 * byte 4 = 0x0D and byte 1 = 7. r3 = packet. Returns the packet. */
void port_Packet_Init_Thunk12_h115(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Packet_Init, self);
    g_w8(ctx, self + 4, 0x0D);
    g_w8(ctx, self + 1, 7);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022F63C PSO3_ByteSwap16InPlace_Thunk3 (35 instructions). Byte-swaps the 16-bit fields of a record: +0, +4, +6,
 *  36 halfwords from +8, +0x62, and 8 halfwords from +0x50. Argument r3 = record. */
void port_ByteSwap16InPlace_Thunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);                                       /* ByteSwap16InPlace */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 6);
    for (u32 i = 0; i < 0x24; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = i * 2;
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + i * 2 + 8);
    }
    ctx->gpr[30] = 0x24; ctx->gpr[31] = 0x24 * 2;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 0x62);
    for (u32 i = 0; i < 8; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = i * 2;
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + i * 2 + 0x50);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8022F774 PSO3_ByteSwap16InPlace_Thunk24 (13 instructions). Byte-swaps the two 16-bit halfwords at +0 and +2. */
void port_ByteSwap16InPlace_Thunk24(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + 2);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802390BC PSO3_GetGlobalByte6CCC_Thunk12 (16 instructions). Constructor-style thunk: runs PSO3_GetGlobalByte6CCC on
 *  the object r3, then sets byte +4 = 0x4D and byte +1 = 0x20. Returns the object. */
void port_GetGlobalByte6CCC_Thunk12(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    g_w8(ctx, self + 4, 0x4D);
    g_w8(ctx, self + 1, 0x20);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* player session (TObjPlayerSession) fields; same names as the other port files */
enum { SESSION_SLOT = 0x40, SESSION_HAND = 0x62, SESS_DECK = 0x84, BATTLE_ASSIST_LIST = 0x1B3C,
       SESSION_SERVER = 0x1ED4, SESSION_DRAWN_COUNT = 0x1EF4 };
/* SESSION_HAND: 6 halfword hand slots, -1 = empty; SESSION_SERVER: -> battle object (BATTLE_ASSIST_LIST: its assist list) */

/** 8023C574 PSO3_Player_RefillHand (76 instructions). Draws cards from the deck into the free slots of the hand
 * (6 halfword slots at +0x62, -1 = empty). r3 = player, r4 = number of cards to draw (0 = fill up to the limit).
 * The limit is 5 minus the cards held, changed to 4/6 minus the cards held by assist effect 0x4A / 0x41.
 * Counts cards drawn in a battle state halfword (+0x1EF4) when the object's signed byte +0x38 is 3, then publishes
 * the player state. Returns 0. */
void port_Player_RefillHand(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    enum { ASSIST_HAND_MINUS_1 = 0x4A, ASSIST_HAND_PLUS_1 = 0x41 };
    port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    ctx->gpr[28] = ctx->gpr[4];
    /* free hand slots: 5 minus the cards held (assist effects below may change the 5) */
    s32 limit = 5 - (s32)guest_call(ctx, PSO3_CountValidEntries6_8023CB6C, self);
    ctx->gpr[30] = (u32)limit;
    const u32 battle = g_u32(ctx, self + SESSION_SERVER);
    const s32 effects = (s32)guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, battle + BATTLE_ASSIST_LIST), (u32)g_s16(ctx, self + SESSION_SLOT));
    /* PSO3_AssistList_Rebuild */
    ctx->gpr[31] = (u32)effects;
    /* an active assist effect changes the hand limit */
    for (s32 i = 0; i < effects; i++) {
        ctx->gpr[29] = (u32)i;
        const s32 code = (s32)guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, g_u32(ctx, self + SESSION_SERVER) + BATTLE_ASSIST_LIST), (u32)i);
        /* PSO3_AssistList_GetEffectCodeAt */
        if (code == ASSIST_HAND_MINUS_1) {
            limit = 4 - (s32)guest_call(ctx, PSO3_CountValidEntries6_8023CB6C, self);
            ctx->gpr[30] = (u32)limit;
        } else if (code == ASSIST_HAND_PLUS_1) {
            limit = 6 - (s32)guest_call(ctx, PSO3_CountValidEntries6_8023CB6C, self);
            ctx->gpr[30] = (u32)limit;
        }
    }
    /* draw min(requested or limit, limit) cards, each into the first empty (-1) hand slot */
    ctx->gpr[29] = (u32)effects;
    s32 want = (s32)ctx->gpr[28];
    if (want == 0) want = limit;
    if (!(want >= limit)) limit = want;       /* want = min(want, limit) */
    want = limit;
    ctx->gpr[28] = (u32)want;
    while (want > 0) {
        const u32 card = guest_call(ctx, PSO3_Deck_DrawCard, g_u32(ctx, self + SESS_DECK));
        for (u32 off = 0; off < 12; off += 2) {
            if (g_s16(ctx, self + SESSION_HAND + off) == -1) { g_w16(ctx, self + SESSION_HAND + off, card); break; }
        }
        want--;
        ctx->gpr[28] = (u32)want;
        if ((s32)guest_call(ctx, PSO3_Object_GetSigned38, g_u32(ctx, self + SESSION_SERVER)) == 3)
            g_w16(ctx, self + SESSION_DRAWN_COUNT, g_u16(ctx, self + SESSION_DRAWN_COUNT) + 1);
    }
    guest_call(ctx, PSO3_Player_PublishState_8023BD98, self, 0);
    ctx->gpr[3] = 0;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8023CB6C PSO3_CountValidEntries6 (13 instructions). Counts the 6 s16 entries at +0x62 of r3 that are not -1.
 * Returns the count. */
void port_CountValidEntries6(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 count = 0;
    for (u32 i = 0; i < 6; i++)
        if (g_s16(ctx, self + SESSION_HAND + 2 * i) != -1) count++;
    ctx->gpr[3] = count;
}

/** 80240204 PSO3_Battle_CheckMatchOver_Thunk (8 instructions). Tail thunk: calls PSO3_Battle_CheckMatchOver(r3) and
 * returns its result. */
void port_Battle_CheckMatchOver_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Battle_CheckMatchOver, self);
    port_frame_leave(ctx, 0x10);
}

enum { SRV_LOBBY = 0xDDC, LOBBY_DEMO_RECORD = 0x20 };   /* TCardServer: lobby record (decks, ready flags); its demo record */

/** 8024123C PSO3_Battle_SendDemoCmd05 (22 instructions). Resets the card status links, builds battle command 05 in a
 * stack buffer (header at +8, record copied from the match data +0x20 at +0x10), byte-swaps it and sends it as an
 * event packet. r3 = battle object. Returns the send function's result.
 * Host effect: sends a network packet (Battle_SendEventPacket). */
void port_Battle_SendDemoCmd05(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x160);
    ctx->gpr[31] = self;
    /* reset the card links, build command 05 in the stack buffer, byte-swap it and send it */
    guest_call(ctx, PSO3_Card_ResetStatusLinks, self);
    guest_call(ctx, PSO3_BattleCmdHandler_05, sp + 8);
    const u32 match = g_u32(ctx, self + SRV_LOBBY);
    guest_call(ctx, PSO3_TCardDemo_CopyRecord, sp + 0x10, match + LOBBY_DEMO_RECORD);
    guest_call(ctx, PSO3_ByteSwap16At2And32And16Alt6, sp + 8);
    guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, self, sp + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x160);
}

enum { BATTLE_PHASE = 0x2C };   /* battle object: current phase 1..5 */

/** 80242838 PSO3_Battle_AdvancePhase (43 instructions). Runs the two steps of the current battle phase (+0x2C: 1..5),
 * then checks whether the match is over. r3 = battle object. */
void port_Battle_AdvancePhase(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* each phase runs its enter step and its per-phase action */
    switch (g_s32(ctx, self + BATTLE_PHASE)) {
    case 1:
        guest_call(ctx, PSO3_Battle_EnterPhase2_Charity, self);
        guest_call(ctx, PSO3_Player_TickSkipAndRemove, self);
        break;
    case 2:
        guest_call(ctx, PSO3_Battle_ApplyTurnAssists_EnterPhase3, self);
        guest_call(ctx, PSO3_CardAbility_ApplyToAllSlots, self);
        break;
    case 3:
        guest_call(ctx, PSO3_Battle_EnterPhase4_MapSpots, self);
        guest_call(ctx, PSO3_CardAbility_ExecuteForTurnPlayerViaThunk2, self);
        break;
    case 4:
        guest_call(ctx, PSO3_Battle_EnterPhase5, self);
        guest_call(ctx, PSO3_Card_ResetAttackStateViaThunk, self);
        break;
    case 5:
        guest_call(ctx, PSO3_Battle_AdvanceTurn, self);
        guest_call(ctx, PSO3_Battle_AdvancePlayerTurnAndPublish, self);
        break;
    default:
        break;
    }
    guest_call(ctx, PSO3_Battle_CheckMatchOver_Thunk, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* battle object / player fields used by Battle_BeginPlayerTurn */
enum { BATTLE_TEAM = 0x34, SRV_STATE = 0x38, CARDSRV_READY_FLAGS = 0xCDC, SRV_SESSIONS = 0xE00,
       SESSION_FLAGS = 0x248 };   /* SRV_SESSIONS: 4 player pointers; CARDSRV_READY_FLAGS: one ready byte per slot */
#define PLAYER_FLAG_REROLL_DICE 0x8000u   /* player flag: the last roll was poor, re-roll up to 200 times next turn */

/** 802428E4 PSO3_Battle_BeginPlayerTurn (132 instructions). Arguments: r3 = battle/session, r4 = player slot (s16).
 *  If the slot holds a player of the local team in phase 3: flag it (+0x248 |= 1), publish, and (rules mode == 1)
 *  re-roll the turn dice, then mark the slot ready (+0xCDC+slot). When every story-character player of the team is
 *  ready, advance the phase and broadcast (replication batch, advance, flush, clear ready flags, rules, summaries).
 *  Host effects: network traffic through the callees. */
void port_Battle_BeginPlayerTurn(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 slot = (s16)ctx->gpr[4];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = self;
    do {
        if (slot < 0) break;
        ctx->gpr[31] = (u32)slot;
        if (slot >= 4) break;
        /* the slot must hold a player of the local team, in mode 3 */
        const u32 slotAddr = self + (u32)slot * 4;
        ctx->gpr[29] = slotAddr;
        u32 player = g_u32(ctx, slotAddr + SRV_SESSIONS);
        ctx->gpr[3] = player;
        if (!player) break;
        const u32 team = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, player);
        if ((s32)g_u32(ctx, self + BATTLE_TEAM) != (s32)team) break;
        if (g_u8(ctx, self + SRV_STATE) != 3) break;
        player = g_u32(ctx, slotAddr + SRV_SESSIONS);
        g_w32(ctx, player + SESSION_FLAGS, g_u32(ctx, player + SESSION_FLAGS) | 1);
        ctx->gpr[3] = g_u32(ctx, slotAddr + SRV_SESSIONS);
        guest_call(ctx, PSO3_Player_PublishState_8023BD98, ctx->gpr[3], 0);
        if (g_u32(ctx, self + BATTLE_PHASE) == 1) {
            const u32 p = g_u32(ctx, slotAddr + SRV_SESSIONS);
            ctx->gpr[29] = p;
            if (p) {
                const u32 flags = g_u32(ctx, p + SESSION_FLAGS);
                const u32 holder = g_u32(ctx, self + SRV_LOBBY);
                ctx->gpr[3] = holder;
                if ((flags & PLAYER_FLAG_REROLL_DICE) && g_s8(ctx, holder + 0x150) == 0) {
                    /* re-roll until a pool value reaches 3 (at most 200 tries) */
                    u32 tries = 0;
                    ctx->gpr[28] = 0;
                    do {
                        guest_call(ctx, PSO3_Player_RollTurnDice, p);
                        if ((s32)guest_call(ctx, PSO3_Session_GetPool2_8023CBA8, p) >= 3) break;
                        if ((s32)guest_call(ctx, PSO3_Session_GetPool1_8023CBA0, p) >= 3) break;
                        tries++;
                        ctx->gpr[28] = tries;
                    } while ((s32)tries < 200);
                    g_w32(ctx, p + SESSION_FLAGS, g_u32(ctx, p + SESSION_FLAGS) & ~PLAYER_FLAG_REROLL_DICE);
                } else {
                    g_w32(ctx, p + SESSION_FLAGS, g_u32(ctx, p + SESSION_FLAGS) & ~PLAYER_FLAG_REROLL_DICE);
                    guest_call(ctx, PSO3_Player_RollTurnDice, p);
                    if ((s32)guest_call(ctx, PSO3_Session_GetPool2_8023CBA8, p) <= 2 && (s32)guest_call(ctx, PSO3_Session_GetPool1_8023CBA0, p) <= 2)
                        g_w32(ctx, p + SESSION_FLAGS, g_u32(ctx, p + SESSION_FLAGS) | PLAYER_FLAG_REROLL_DICE);
                }
                guest_call(ctx, PSO3_Player_PublishState_8023BD98, p, 0);
            }
        }
        ctx->gpr[3] = self + (u32)slot;
        g_w8(ctx, self + (u32)slot + CARDSRV_READY_FLAGS, 1);                          /* this slot is ready */
        u32 allReady = 1;
        ctx->gpr[27] = 1;
        for (u32 i = 0; i < 4; i++) {
            const u32 off = i * 4;
            ctx->gpr[28] = i;
            ctx->gpr[31] = off;
            ctx->gpr[29] = off + SRV_SESSIONS;
            u32 p = g_u32(ctx, self + off + SRV_SESSIONS);
            ctx->gpr[3] = p;
            if (!p) continue;
            const u32 character = guest_call(ctx, PSO3_Session_GetStoryCharacter_8023C03C, p);
            if (!character) continue;
            if (guest_call(ctx, PSO3_Object_Mask50_80238D7C, character, 2) != 0) continue;
            p = g_u32(ctx, self + off + SRV_SESSIONS);
            ctx->gpr[3] = p;
            const u32 t = guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, p);
            if ((s32)g_u32(ctx, self + BATTLE_TEAM) != (s32)t) continue;
            if (g_s8(ctx, self + i + CARDSRV_READY_FLAGS) != 0) continue;
            allReady = 0;                                                /* a player of the team is not ready */
            ctx->gpr[27] = 0;
            break;
        }
        /* everybody ready: advance the phase and broadcast */
        if (!allReady) break;
        guest_call(ctx, PSO3_Battle_BeginReplicationBatch, self);
        guest_call(ctx, PSO3_Battle_AdvancePhase, self);
        guest_call(ctx, PSO3_Battle_FlushReplicationBatch, self);
        guest_call(ctx, PSO3_TCardServer_ClearPlayerReadyFlags, self);
        guest_call(ctx, PSO3_TCardServer_BroadcastRulesIfChanged_80241D94, self, 0);
        guest_call(ctx, PSO3_Battle_SendAllPlayerSummaries_8023E610, self);
    } while (0);
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80242F40 PSO3_GetGlobalByte6CCC_Thunk10 (16 instructions). Runs PSO3_GetGlobalByte6CCC(self) (initialises the object
 *  from the global), then sets byte 4 to 0x39 and byte 1 to 0x2A. Returns self. */
void port_GetGlobalByte6CCC_Thunk10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    ctx->gpr[3] = 0x39;
    ctx->gpr[0] = 0x2A;
    g_w8(ctx, self + 4, 0x39);
    ctx->gpr[3] = self;
    g_w8(ctx, self + 1, 0x2A);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802571A4 PSO3_TeamSlots_FindIndexById (17 instructions). Looks through the 4 slot pointers at +0x2C of r3 for the
 * slot whose s16 id (first halfword) equals (s16)r4. Returns its index, or -1. */
void port_TeamSlots_FindIndexById(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    enum { TEAMSLOTS_SLOTS = 0x2C };   /* u32[4]: the slot pointers */
    const s32 id = (s16)ctx->gpr[4];
    for (u32 i = 0; i < 4; i++) {
        const u32 slot = g_u32(ctx, self + TEAMSLOTS_SLOTS + 4 * i);
        if (g_s16(ctx, slot) == id) {
            ctx->gpr[3] = (u32)(s32)(s16)i;
            return;
        }
    }
    ctx->gpr[3] = 0xFFFFFFFFu;
}

/* card manager vtable, card records (CARDREC_*) and live-state status slots (LIVE_SLOTS...), same names as battle/card*.c */
enum { CARDMGR_VTABLE = 0x18, VSLOT_RESOLVE_ID = 0x18, VSLOT_GET_RECORD = 0x1C,
       CARDREC_RANK = 0x45, CARDREC_CATEGORY = 0x96, CARDREC_EFFECTS = 0xC8,
       LIVE_SLOTS = 0x70, SLOT_VALUE = 0x08, SLOT_STRIDE = 0x10 };

/** 80278164 PSO3_Card_CheckAbilityLegality (192 instructions). Decides whether a card ability may be used.
 * r3 = card manager object (vtable +0x18 / +0x1C resolve ids to card records), r4/r5/r6 = ids.
 * Fails (0) when the source record is missing, the live state is missing, an active effect byte 0x2A in the 9
 * 16-byte state entries has a value range (tens digit .. value) containing the source level (+0x45), or when one of
 * the 3 requirement slots (0x20 bytes at +0xC8, codes 0x31..0x37) is not matched by a record on the target (r6) or
 * the other (r5) side whose halfword +0x96 equals the required 0x0A/0x0B/0x0C/0x0D/0x18/0x19/0x1A.
 * Returns 1 when all checks pass. */
void port_Card_CheckAbilityLegality(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    static const s32 need[7] = { 0x0A, 0x0B, 0x0C, 0x0D, 0x18, 0x19, 0x1A };   /* jump table 0x8047E8B0, codes 0x31..0x37 */
    u32 result = 0;
    port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self;
    ctx->gpr[28] = arg5;
    ctx->gpr[30] = arg6;
    /* resolve the three ids through vtable +0x18, then the three records through vtable +0x1C */
    u32 m;
    m = g_u32(ctx, g_u32(ctx, self + CARDMGR_VTABLE) + VSLOT_RESOLVE_ID); ctx->gpr[12] = m; ctx->ctr = m;
    const u32 id0 = guest_call(ctx, m, self, arg4, arg5, arg6);       /* r4 is still the entry r4 */
    ctx->gpr[29] = id0;
    m = g_u32(ctx, g_u32(ctx, self + CARDMGR_VTABLE) + VSLOT_RESOLVE_ID); ctx->gpr[12] = m; ctx->ctr = m;
    const u32 id1 = guest_call(ctx, m, self, arg6);
    ctx->gpr[30] = id1;
    m = g_u32(ctx, g_u32(ctx, self + CARDMGR_VTABLE) + VSLOT_RESOLVE_ID); ctx->gpr[12] = m; ctx->ctr = m;
    const u32 id2 = guest_call(ctx, m, self, arg5);
    ctx->gpr[31] = id2;
    m = g_u32(ctx, g_u32(ctx, self + CARDMGR_VTABLE) + VSLOT_GET_RECORD); ctx->gpr[12] = m; ctx->ctr = m;
    const u32 src = guest_call(ctx, m, self, id0);                    /* source card record */
    ctx->gpr[29] = src;
    m = g_u32(ctx, g_u32(ctx, self + CARDMGR_VTABLE) + VSLOT_GET_RECORD); ctx->gpr[12] = m; ctx->ctr = m;
    const u32 tgtA = guest_call(ctx, m, self, id1);                   /* record of r6's id */
    ctx->gpr[30] = tgtA;
    m = g_u32(ctx, g_u32(ctx, self + CARDMGR_VTABLE) + VSLOT_GET_RECORD); ctx->gpr[12] = m; ctx->ctr = m;
    const u32 tgtB = guest_call(ctx, m, self, id2);                   /* record of r5's id */
    ctx->gpr[31] = tgtB;
    /* no source record: not legal */
    if (src == 0) goto done;
    {
        const u32 state = guest_call(ctx, PSO3_Card_GetLiveState, self, arg5);
        if (state == 0) goto done;
        /* an active effect (byte 0x2A) whose range contains the source level blocks the ability */
        for (u32 i = 0; i < 9; i++) {
            const u32 entry = state + LIVE_SLOTS + i * SLOT_STRIDE;
            if (g_u8(ctx, entry) != 0x2A) continue;
            const s32 value = g_s16(ctx, entry + SLOT_VALUE);
            const s32 tens = port_div(value, 10);
            const s32 ones = value - tens * 10;
            const s32 level = g_s8(ctx, src + CARDREC_RANK);
            if (level >= tens && level <= ones) goto done;
        }
        /* every requirement slot needs a matching record on one of the two sides */
        for (u32 slot = 0; slot < 3; slot++) {
            const u32 code = g_u8(ctx, src + CARDREC_EFFECTS + slot * 0x20) - 0x31u;
            if (code > 6) continue;           /* unknown requirement code: ignored */
            const s32 want = need[code];
            if (tgtA != 0 && g_s16(ctx, tgtA + CARDREC_CATEGORY) == want) continue;
            if (tgtB != 0 && g_s16(ctx, tgtB + CARDREC_CATEGORY) == want) continue;
            goto done;
        }
        result = 1;
    }
done:
    ctx->gpr[3] = result;
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* rule-menu battle entry (slot) records, 0x8C bytes each (names as in sys/battle_108.c) */
enum { ENTRY_SIZE = 0x8C, ENTRY_PLAYER_ID = 0x58, ENTRY_OWNER = 0x5C, ENTRY_WEIGHT = 0x64, ENTRY_KIND = 0x66,
       ENTRY_PLAYER_INDEX = 0x67 };
/* the 0x110-byte entry record they are built from (same layout as the deck-selection packet body, STK_DECK_*) */
enum { ENTRYREC_WEIGHT = 0x34, ENTRYREC_HALF_36 = 0x36, ENTRYREC_CARD_DATA = 0x38, ENTRYREC_WORD_78 = 0x78,
       ENTRYREC_HALF_7C = 0x7C, ENTRYREC_HALF_7E = 0x7E };

/* BattleEntry fields (named in readability round 3). */
enum {
    ENTRY_SKIP = 0x60,   /* x */
    ENTRY_SLOT = 0x68,   /* s8 selected deck slot (copy of entry byte 0x32) */
    ENTRYREC_SLOT = 0x32,   /* u8 selected deck slot */
    ENTRY_CARD_NAME = 0x69,   /* char[0x19] card name string */
    ENTRYREC_CARD_NAME = 0x18,   /* char[0x19] card name string */
    ENTRY_CARD_TYPE = 0x82,   /* u8 card type (from the card table) */
    ENTRYREC_CARD_TYPE = 0x31,   /* u8 card type (from the card table) */
    ENTRY_TIME_PLAYED = 0x84,   /* u32 time played (from entry +0x78) */
    ENTRY_TEAM_SIDE = 0x10,   /* u32 team side: 0 for table entries 0/1, 1 for 2/3 */
    ENTRY_CARD_DATA = 0x14,   /* 0x3E-byte card data block */
};

/** 8028AD3C PSO3_BattleEntry_BuildSlotTable (150 instructions). Clears the first 0x8C bytes of the slot table `self`,
 *  then builds up to four 0x8C-byte slot records from the 0x110-byte entry records (PSO3_Table110_Get(0..3)): entries of
 *  kind 1 (byte 1 == 1) go into the slot named by their byte 2, kind 2 entries into the first free slot (tracked in a
 *  local used-flag array that the first pass pre-marks from the kind-1 team byte 3 of active entries). Each record
 *  copies the name strings (0x19 and 0x10 bytes), a 0x3E-byte block and several scalar fields. Finally slots left unused
 *  get their active byte (self+0x66+slot*0x8C) cleared. */
void port_BattleEntry_BuildSlotTable(CPUState* ctx) {
    enum { USED_A = 0x18, USED_B = 8 };            /* local arrays of four words at sp+0x18 / sp+8 */
    const u32 self = ctx->gpr[3];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[26] = self;
    /* clear the slot table, then pre-mark the slots named by kind-1 entries as used */
    guest_call(ctx, SDK_memset, self, 0, ENTRY_SIZE);                       /* memset(self, 0, 0x8C) */
    {   /* first array: 16 bytes copied from 0x8041E178 (lis -0x7fbe; addi -0x1e88) */
        const u32 src = 0x8041E178u;
        const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8), w3 = g_u32(ctx, src + 12);
        g_w32(ctx, sp + USED_A, w0); g_w32(ctx, sp + USED_A + 4, w1);
        g_w32(ctx, sp + USED_A + 8, w2); g_w32(ctx, sp + USED_A + 12, w3);
    }
    ctx->gpr[27] = 1;
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[28] = i;
        const u32 e = guest_call(ctx, PSO3_Table110_Get, i);                  /* PSO3_Table110_Get(i) */
        if ((s8)g_u8(ctx, e) != 0 && g_u8(ctx, e + 1) == 1) {
            const u32 idx = (u32)g_s8(ctx, e + 3);
            g_w32(ctx, sp + USED_A + (idx << 2), 1);
        }
    }
    /* second pass: build one slot record per active entry */
    u32 free_slot = 0;                                                  /* r29 */
    u32 free_ofs = 0;                                                   /* r25 = free_slot * 4 */
    u32 slot = 1;                                                       /* r27 */
    {   /* second array: 16 bytes copied from 0x8041E188 (lis -0x7fbe; addi -0x1e78) */
        const u32 src = 0x8041E188u;
        const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8), w3 = g_u32(ctx, src + 12);
        g_w32(ctx, sp + USED_B, w0); g_w32(ctx, sp + USED_B + 4, w1);
        g_w32(ctx, sp + USED_B + 8, w2); g_w32(ctx, sp + USED_B + 12, w3);
    }
    for (u32 i = 0; i < 4; i++) {
        ctx->gpr[25] = free_ofs; ctx->gpr[27] = slot; ctx->gpr[28] = i; ctx->gpr[29] = free_slot;
        const u32 e = guest_call(ctx, PSO3_Table110_Get, i);                  /* PSO3_Table110_Get(i) */
        ctx->gpr[31] = e;
        if ((s8)g_u8(ctx, e) == 0) continue;
        const s32 kind = g_s8(ctx, e + 1);
        if (kind == 1) {
            slot = (u32)g_s8(ctx, e + 2);                               /* explicit slot */
        } else if (kind == 2) {
            /* first free slot of the used-flag array, searching on from the previous find */
            u32 n = 4u - free_slot;
            if ((s32)free_slot < 4) {
                while (n != 0) {
                    const u32 a = sp + USED_A + free_ofs;
                    if (g_u32(ctx, a) == 0) { g_w32(ctx, a, 1); break; }
                    free_slot++; free_ofs += 4; n--;
                }
            }
            slot = free_slot;
        } else {
            continue;
        }
        const u32 rec = self + slot * ENTRY_SIZE;                            /* r30 */
        ctx->gpr[30] = rec; ctx->gpr[27] = slot; ctx->gpr[29] = free_slot; ctx->gpr[25] = free_ofs;
        g_w32(ctx, rec + ENTRY_PLAYER_ID, i);
        g_w8(ctx, rec + ENTRY_KIND, g_u8(ctx, e + 1));
        g_w8(ctx, rec + ENTRY_PLAYER_INDEX, slot);
        g_w32(ctx, rec + ENTRY_OWNER, slot);
        g_w32(ctx, rec + ENTRY_SKIP, (u32)g_s8(ctx, e + 0x33));
        g_w8(ctx, rec + ENTRY_SLOT, g_u8(ctx, e + ENTRYREC_SLOT));
        guest_call(ctx, SDK_strncpy, rec + ENTRY_CARD_NAME, e + ENTRYREC_CARD_NAME, 0x19);       /* strncpy(rec+ENTRY_CARD_NAME, e+ENTRYREC_CARD_NAME, 0x19) */
        g_w8(ctx, rec + ENTRY_CARD_TYPE, g_u8(ctx, e + ENTRYREC_CARD_TYPE));
        g_w16(ctx, rec + ENTRY_WEIGHT, (u32)g_s16(ctx, e + ENTRYREC_WEIGHT));
        g_w32(ctx, rec + ENTRY_TIME_PLAYED, g_u32(ctx, e + ENTRYREC_WORD_78));
        g_w16(ctx, rec + 0x88, g_u16(ctx, e + ENTRYREC_HALF_7C));
        g_w16(ctx, rec + 0x8A, g_u16(ctx, e + ENTRYREC_HALF_7E));
        guest_call(ctx, SDK_strncpy, rec, e + 4, 0x10);                 /* strncpy(rec, e+4, 0x10) */
        g_w32(ctx, rec + ENTRY_TEAM_SIDE, (i == 0 || i == 1) ? 0u : 1u);
        g_w32(ctx, sp + USED_B + (slot << 2), 1);
        guest_call(ctx, SDK_memmove, rec + ENTRY_CARD_DATA, e + ENTRYREC_CARD_DATA, 0x3E);       /* memmove(rec+ENTRY_CARD_DATA, e+0x38, 0x3E) */
        g_w16(ctx, rec + 0x54, (u32)g_s16(ctx, e + ENTRYREC_HALF_36));
    }
    u32 last = 0;
    for (u32 k = 0; k < 4; k++) {                                       /* clear the active byte of unused slots */
        last = g_u32(ctx, sp + USED_B + k * 4);
        if (last == 0) g_w8(ctx, self + k * ENTRY_SIZE + ENTRY_KIND, 0);
    }
    ctx->gpr[0] = last;
    ctx->gpr[3] = 4 * ENTRY_SIZE;
    ctx->gpr[4] = 0x10;
    ctx->gpr[5] = 0;
    ctx->gpr[6] = sp + USED_B;
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 8028E304 PSO3_TCardEntryMenu_StateSelectPadSlot (114 instructions). Menu state "select pad slot": rebuilds the pad
 *  slot menu on entry, tracks which of the 4 pad slots became available / unavailable (enabling or greying the window
 *  entries), shows the help text for the highlighted slot, and on confirm sends the deck selection (flag 2) or goes back
 *  to state 6 (flag 4). Argument r3 = menu. */
void port_TCardEntryMenu_StateSelectPadSlot(CPUState* ctx) {
    enum { M_WINDOW = 0x78, M_PADCTRL = 0xA8, M_LASTSEL = 0xB8, M_CHOSEN = 0xB4, M_ARG_B0 = 0xB0, M_ARG_BC = 0xBC, M_SLOTSTATE = 0x15C };
    const u32 self = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0) {                            /* TCCMenuSeqBase_IsStateJustChanged */
        guest_call(ctx, PSO3_UI_CloseWindow4194);                                         /* UI_CloseWindow4194 */
        guest_call(ctx, PSO3_BattlePrep_BuildPadSlotMenu, self);                                   /* BattlePrep_BuildPadSlotMenu */
        g_w32(ctx, self + M_LASTSEL, 0xFFFFFFFFu);
    }
    /* with the menu window open: update the entries whose pad slot became available / unavailable */
    if (g_u32(ctx, self + M_WINDOW) != 0) {
        u32 changed = 0;
        ctx->gpr[27] = 0;
        for (u32 slot = 0; slot < 4; slot++) {
            ctx->gpr[26] = slot; ctx->gpr[30] = slot * 4;
            const u32 state = guest_call(ctx, PSO3_BattlePrep_GetPadSlotState, g_u32(ctx, self + M_PADCTRL), slot);   /* GetPadSlotState */
            const u32 addr = self + slot * 4 + M_SLOTSTATE;
            ctx->gpr[28] = slot * 4 + M_SLOTSTATE; ctx->gpr[29] = state;
            if (g_u32(ctx, addr) == 0 && state != 0) {
                guest_call(ctx, PSO3_TWindow_GetEntry_Thunk11, g_u32(ctx, self + M_WINDOW), (u32)(s32)(int16_t)slot);   /* TWindow_GetEntry_Thunk11 */
                changed = 1; ctx->gpr[27] = 1;
            }
            if (g_u32(ctx, addr) != 0 && state == 0) {
                guest_call(ctx, PSO3_TWindow_GetEntryThunk2, g_u32(ctx, self + M_WINDOW), (u32)(s32)(int16_t)slot, 0xFFFFFFFFu);  /* TWindow_GetEntryThunk2 */
                changed = 1; ctx->gpr[27] = 1;
            }
            g_w32(ctx, addr, state);
        }
        ctx->gpr[26] = 4; ctx->gpr[30] = 16;
        const u32 cur = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + M_WINDOW));   /* Window_GetCurrentEntry */
        ctx->gpr[26] = cur;
        const u32 curState = guest_call(ctx, PSO3_BattlePrep_GetPadSlotState, g_u32(ctx, self + M_PADCTRL), cur);
        /* show the help text for the highlighted slot (states 1 / 2 only) */
        if (changed || (s32)g_u32(ctx, self + M_LASTSEL) != (s32)cur) {
            if (curState == 1 || curState == 2) {
                const u32 text = guest_call(ctx, PSO3_RuleText_Get, curState == 1 ? 0x33u : 0x34u);   /* RuleText_Get */
                guest_call(ctx, PSO3_TWindow_AddLine_Thunk2, G_CARDENTRY_PAD_WINDOW_RECT /* lis -0x7fbe; addi -0x1da8 */, G_CARDENTRY_LINE_POS_PAD /* lis -0x7fbe; addi -0x1de8 */, text, 0);
                /* TWindow_AddLine_Thunk2 */
            } else {
                guest_call(ctx, PSO3_UI_CloseWindow4194);                                 /* UI_CloseWindow4194 */
            }
        }
        /* remember the selection; confirm sends the deck selection, cancel goes back to state 6 */
        g_w32(ctx, self + M_LASTSEL, cur);
        if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, self + M_WINDOW)) != 0) {      /* TWindowBase_GetFlag2: confirmed */
            g_w32(ctx, self + M_CHOSEN, guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + M_WINDOW)));
            guest_call(ctx, PSO3_TCardEntryMenu_SendDeckSelection, self, 3, g_u32(ctx, self + M_ARG_BC), g_u32(ctx, self + M_ARG_B0), 0);   /* TCardEntryMenu_SendDeckSelection (network) */
            guest_call(ctx, PSO3_UI_CloseWindow4194);
        } else if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, self + M_WINDOW)) != 0) {  /* TWindowBase_GetFlag4: cancelled */
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 6);                            /* TCCMenuSeqBase_SetState */
            guest_call(ctx, PSO3_UI_CloseWindow4194);
        }
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8028FA18 PSO3_ByteSwap16At2And16And32Alt5 (13 instructions). Byte-swaps the halfword at +2, then the sub-record at
 *  +0xC (ByteSwap16And32_Alt5). Argument r3 = record; returns the last callee's r3. */
void port_ByteSwap16At2And16And32Alt5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                                       /* ByteSwap16AtPlus2 */
    guest_call(ctx, PSO3_ByteSwap16And32_Alt5, self + 0xC);                                 /* ByteSwap16And32_Alt5 */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8028FA4C PSO3_ByteSwap16And32_Alt5 (27 instructions). Byte-swaps a record in place: u16 at +0x36, 31 u16 from +0x38,
 * u32 at +0x78, u16 at +0x7C and +0x7E. r3 = record. */
void port_ByteSwap16And32_Alt5(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + ENTRYREC_HALF_36);
    for (u32 i = 0; i < 0x1F; i++) {
        ctx->gpr[30] = i;
        ctx->gpr[31] = 2 * i;
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + ENTRYREC_CARD_DATA + 2 * i);
    }
    ctx->gpr[30] = 0x1F;
    ctx->gpr[31] = 0x3E;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + ENTRYREC_WORD_78);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + ENTRYREC_HALF_7C);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + ENTRYREC_HALF_7E);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8029814C PSO3_TCShopTradeSequence_SyncControllerPortsAndPrompt (88 instructions). Maps every active controller port
 * to a consecutive player slot in the pointer table (PSO3_Table_SetPointer), fills the remaining slots with the
 * chat sender id, and when anything changed (or r4 is set) shows a message: with 2+ active ports the formatted
 * "name / name" text, otherwise the single-player text.
 * r3 = trade sequence, r4 = force-prompt flag. Returns the number of active ports.
 * Host effect: reads pad port state, shows a message window. */
void port_TCShopTradeSequence_SyncControllerPortsAndPrompt(CPUState* ctx) {
    const u32 seq = ctx->gpr[3];
    const u32 force = ctx->gpr[4];
    u32 saved_gpr[32];
    for (u32 r = 26; r <= 31; r++) saved_gpr[r] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[26] = seq;
    ctx->gpr[27] = force;
    u32 changed = 0, active = 0;
    ctx->gpr[31] = 0;
    ctx->gpr[28] = 0;
    /* map each active controller port to the next player slot */
    for (u32 port = 0; (s32)port < 4; port++) {
        ctx->gpr[29] = port;
        if (guest_call(ctx, PSO3_Pad_IsPortActive, port) != 0) {
            if (port != guest_call(ctx, PSO3_Table_GetPointer4, active)) {
                guest_call(ctx, PSO3_Table_SetPointer, active, port);
                changed = 1;
                ctx->gpr[31] = 1;
            }
            active++;
            ctx->gpr[28] = active;
        }
    }
    /* fill the remaining slots with the chat sender id */
    const u32 sender = guest_call(ctx, PSO3_Chat_ResolveSenderId, 0);
    ctx->gpr[30] = sender;
    for (u32 slot = active; (s32)slot < 4; slot++) {
        ctx->gpr[29] = slot;
        if (sender != guest_call(ctx, PSO3_Table_GetPointer4, slot)) {
            guest_call(ctx, PSO3_Table_SetPointer, slot, sender);
            changed = 1;
            ctx->gpr[31] = 1;
        }
    }
    ctx->gpr[29] = 4;
    if (changed != 0 || force != 0) {
        if ((s32)active >= 2) {
            const u32 p1 = guest_call(ctx, PSO3_Table_GetPointer4, 1);
            const u32 nameB = guest_call(ctx, PSO3_TCShopTradeSequence_GetText, seq, p1 + 0xA);
            ctx->gpr[29] = nameB;
            const u32 p0 = guest_call(ctx, PSO3_Table_GetPointer4, 0);
            const u32 nameA = guest_call(ctx, PSO3_TCShopTradeSequence_GetText, seq, p0 + 0xA);
            ctx->gpr[30] = nameA;
            const u32 fmt = guest_call(ctx, PSO3_TCShopTradeSequence_GetText, seq, 8);
            ctx->gpr[31] = fmt;
            u32 buf = guest_call(ctx, PSO3_StrBuf_GetBase);
            ctx->cr &= ~0x02000000u;                                /* crclr 6: no float arguments */
            guest_call(ctx, SDK_sprintf, buf, fmt, nameA, nameB);
            buf = guest_call(ctx, PSO3_StrBuf_GetBase);
            guest_call(ctx, PSO3_TCShopTradeSequence_ShowMessage, seq, buf);
        } else {
            const u32 text = guest_call(ctx, PSO3_TCShopTradeSequence_GetText, seq, 7);
            guest_call(ctx, PSO3_TCShopTradeSequence_ShowMessage, seq, text);
        }
    }
    ctx->gpr[3] = active;
    for (u32 r = 26; r <= 31; r++) ctx->gpr[r] = saved_gpr[r];
    port_frame_leave(ctx, 0x20);
}

enum { TRADE_WINDOW_FIRST = 0x44, TRADE_WINDOW_SECOND = 0x48, TRADE_TEXT_TEARDOWN = 0x1D };   /* as in sys/object_117.c */

/** 80298710 PSO3_TCShopTradeSequence_St10_WaitReady (57 instructions). State 10 of the shop trade sequence: unless the
 *  shortcut menu is active, syncs the controller ports; when at least one pad is active, polls the pad record of
 *  player 0 (0x804A2918 + port*0x50 + 0x20): button mask 4 sets window state 0x11, button mask 2 closes the two windows
 *  (self+0x48, self+0x44) and tears down the trade session with text 0x1D. */
void port_TCShopTradeSequence_St10_WaitReady(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    u32 r = guest_call(ctx, PSO3_ShortCut_IsActive_Thunk2, self);
    ctx->gpr[3] = r;
    if (r == 0) {
        r = guest_call(ctx, PSO3_TCShopTradeSequence_SyncControllerPortsAndPrompt, self, 0);                      /* SyncControllerPortsAndPrompt(self, 0) */
        ctx->gpr[3] = r;
        if ((s32)r >= 1) {
            /* pad record of player 0: button 4 -> state 0x11, button 2 -> close the windows and tear down */
            const u32 port = guest_call(ctx, PSO3_Table_GetPointer4, 0);           /* PSO3_Table_GetPointer4(0) */
            const u32 pad = (G_BATTLE_CARD_TABLE /* lis -0x7fb6; addi 0x2918 */ + port * 0x50u) + 0x20u;
            ctx->gpr[31] = pad;
            r = guest_call(ctx, PSO3_Pad_IsPressed, pad, 4);                   /* PSO3_Pad_IsPressed(pad, 4) */
            ctx->gpr[3] = r;
            if (r != 0) {
                guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, 0x11);               /* PSO3_TShopWindowBase_Set_20(self, 0x11) */
            } else {
                r = guest_call(ctx, PSO3_Pad_IsPressed, pad, 2);               /* PSO3_Pad_IsPressed(pad, 2) */
                ctx->gpr[3] = r;
                if (r != 0) {
                    u32 win = g_u32(ctx, self + TRADE_WINDOW_SECOND);
                    ctx->gpr[3] = win;
                    if (win) {
                        guest_call(ctx, PSO3_Window_Close, win);
                        ctx->gpr[0] = 0;
                        g_w32(ctx, self + TRADE_WINDOW_SECOND, 0);
                    }
                    win = g_u32(ctx, self + TRADE_WINDOW_FIRST);
                    ctx->gpr[3] = win;
                    if (win) {
                        guest_call(ctx, PSO3_Window_Close, win);
                        ctx->gpr[0] = 0;
                        g_w32(ctx, self + TRADE_WINDOW_FIRST, 0);
                    }
                    const u32 text = guest_call(ctx, PSO3_TCShopTradeSequence_GetText, self, TRADE_TEXT_TEARDOWN);   /* GetText(self, 0x1D) */
                    guest_call(ctx, PSO3_CardTrade_SessionTeardown, self, text);           /* PSO3_CardTrade_SessionTeardown(self, text) */
                }
            }
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { TRADECTRL_CARD_INDEX = 0x1E, TRADECTRL_PREVIEW = 0x4C };   /* s16 card index; preview object */

/** 8029EA30 PSO3_TWindowTradeCtrl_UpdateCardPreview (17 instructions). If the control has a preview object (+0x4C) and
 *  the card index (s16 at +0x1E) differs from the new one (r4), stores it and tells the object (Object_SetHalf2c).
 *  Arguments r3 = control, r4 = new index. */
void port_TWindowTradeCtrl_UpdateCardPreview(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 obj = g_u32(ctx, self + TRADECTRL_PREVIEW);
    ctx->gpr[0] = obj;
    if (obj != 0) {
        const s32 cur = g_s16(ctx, self + TRADECTRL_CARD_INDEX);
        ctx->gpr[0] = (u32)cur;
        ctx->gpr[5] = (u32)(s32)(int16_t)index;
        if ((s32)(int16_t)index != cur) {
            g_w16(ctx, self + TRADECTRL_CARD_INDEX, index);
            guest_call(ctx, PSO3_Object_SetHalf2c, g_u32(ctx, self + TRADECTRL_PREVIEW), index);    /* Object_SetHalf2c */
        }
    }
    port_frame_leave(ctx, 0x10);
}

enum { BRES_OLD_LAYOUT = 0x64, BRES_PANELS = 0x84 };   /* as in sys/battle.c: layout deleted when the state starts; u32 per team (stride 0x10) x 4: player panels */

/* TCCAdBattleResult fields (named in readability round 3). */
enum {
    LAYER_ELEMS = 0x1C,   /* element list inside a layout layer (flags word at +4) */
};

/** 802A3C68 PSO3_TCCAdBattleResult_Team_StateIntro (68 instructions). Intro state of the team battle-result menu
 *  (r3 = menu): builds the intro layout on the first frame, goes to state 1 when the object at +0x64 is missing; when
 *  the shortcut is not active and pad button 4 is pressed it sets every chr-select preview (2 x 4 at +0x84) to mode 1,
 *  plays SE 0x51424 and goes to state 2; goes to state 1 when the card-object flag test at +0x64+0x1C passes.
 *  Host effects: sound effect, pad read. */
void port_TCCAdBattleResult_Team_StateIntro(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[26] = self;
    do {
        if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0)
            guest_call(ctx, PSO3_TCCAdBattleResult_Team_BuildLayoutIntro, self);
        /* no object at +0x64: go to state 1 */
        if (g_u32(ctx, self + BRES_OLD_LAYOUT) == 0) {
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 1);
            break;
        }
        /* confirm button: set every chr-select preview to mode 1, play the sound, go to state 2 */
        if (guest_call(ctx, PSO3_ShortCut_IsActive_Thunk) == 0
            && guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN, 4) != 0) {      /* PSO3_Pad_IsPressed; lis -0x7fb6; addi 0x2ac8; addi 0x20 */
            for (u32 j = 0; j < 2; j++) {
                ctx->gpr[28] = j;
                ctx->gpr[31] = j * 0x10;
                ctx->gpr[29] = self + j * 0x10;
                for (u32 k = 0; k < 4; k++) {
                    ctx->gpr[27] = k;
                    ctx->gpr[30] = k * 4;
                    const u32 preview = g_u32(ctx, self + j * 0x10 + BRES_PANELS + k * 4);
                    ctx->gpr[3] = preview;
                    if (preview) guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, preview, 1);
                }
            }
            guest_call(ctx, PSO3_SE_Play_80130608, 0x00051424u, 0, 0, 0);          /* PSO3_SE_Play; lis 5; addi 0x1424 */
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 2);
        }
        if (guest_call(ctx, PSO3_CardObjFlags_Test80, g_u32(ctx, self + BRES_OLD_LAYOUT) + LAYER_ELEMS) != 0)
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 1);
    } while (0);
    ctx->gpr[26] = saved_r26;
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TAdChrSelSingle fields (named in readability round 3). */
enum {
    CHRSEL_YESNO = 0x98,   /* u32 -> the yes/no pop-up window */
    CHRSEL_CURSOR_SLOT = 0x58,   /* u32 selected slot */
    CHRSEL_STATE = 0x20,   /* s32 screen state */
    CHRSEL_BSLOT_OBJ = 0x6C,   /* B-slot object (its Get1C value is tested) */
    CHRSEL_PARENT = 0x68,   /* parent / slot object (Parent_GetState) */
};

/** 802AD498 PSO3_TAdChrSelSingle_HandleInputE (83 instructions). Input handler (r3 = chr-select object). If pad
 *  button 2 is pressed (pad record 0x50 bytes * index) it plays SE 0x51426, drops the window at +0x98 and moves to
 *  state 0x1F (+0x58 += 1); otherwise it reacts to the window's answer (state 0x1D when entry count < 0x14, state
 *  0x1F on entry 1, state 0x21 on entry 0). Host effects: sound effect, pad read. */
void port_TAdChrSelSingle_HandleInputE(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* button 2 (back): play the sound, drop the window, go to state 0x1F */
    const u32 padIndex = guest_call(ctx, PSO3_TObjCMName_ReturnZeroB, self);
    const u32 padAddr = G_BATTLE_SEAT_TABLE + padIndex * 0x50u + 0x20u;          /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */
    ctx->gpr[5] = padIndex * 0x50u;
    do {
        if (guest_call(ctx, PSO3_Pad_IsPressed, padAddr, 2) != 0) {
            guest_call(ctx, PSO3_SE_Play_80130608, 0x00051426u, 0, 0, 0);          /* PSO3_SE_Play; lis 5; addi 0x1426 */
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_YESNO);
            if (ctx->gpr[3]) {
                guest_call(ctx, PSO3_UIObject_DeleteWrap, ctx->gpr[3]);
                g_w32(ctx, self + CHRSEL_YESNO, 0);
            }
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CURSOR_SLOT) + 1;
            g_w32(ctx, self + CHRSEL_CURSOR_SLOT, ctx->gpr[3]);
            g_w32(ctx, self + CHRSEL_STATE, 0x1F);
            break;
        }
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_BSLOT_OBJ);
        if ((s32)guest_call(ctx, PSO3_Get1C_801a56a4, ctx->gpr[3]) < 0x14) {
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
            if ((s32)guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, ctx->gpr[3]) < 0xE)
                g_w32(ctx, self + CHRSEL_CURSOR_SLOT, 0);
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_YESNO);
            if (ctx->gpr[3]) {
                guest_call(ctx, PSO3_UIObject_DeleteWrap, ctx->gpr[3]);
                g_w32(ctx, self + CHRSEL_YESNO, 0);
            }
            g_w32(ctx, self + CHRSEL_STATE, 0x1D);
            break;
        }
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_YESNO);
        if (guest_call(ctx, PSO3_WindowRef_GetFlag2, ctx->gpr[3]) == 0) break;
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_YESNO);
        const s32 entry = (s32)guest_call(ctx, PSO3_WindowRef_GetCurrentEntry, ctx->gpr[3]);
        if (entry == 1) {
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_YESNO);
            if (ctx->gpr[3]) {
                guest_call(ctx, PSO3_UIObject_DeleteWrap, ctx->gpr[3]);
                g_w32(ctx, self + CHRSEL_YESNO, 0);
            }
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CURSOR_SLOT) + 1;
            g_w32(ctx, self + CHRSEL_CURSOR_SLOT, ctx->gpr[3]);
            g_w32(ctx, self + CHRSEL_STATE, 0x1F);
        } else if (entry == 0) {
            g_w32(ctx, self + CHRSEL_STATE, 0x21);
        }
    } while (0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BAFF4 PSO3_SysFreeIfNotNull_Thunk (18 instructions). Frees the pointer at +0 (and clears it) if set; clears +4. */
void port_SysFreeIfNotNull_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 p = g_u32(ctx, self);
    ctx->gpr[3] = p;
    if (p != 0) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, p);
        g_w32(ctx, self, 0);
    }
    g_w32(ctx, self + 4, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BB04C PSO3_SysFree_Thunk14 (18 instructions). If ptr (r3) is not NULL: PSO3_SysFreeIfNotNull_Thunk(ptr) (frees the
 *  block it holds), and when the 16-bit flag arg4 is positive also PSO3_SysFree(ptr). Returns ptr. */
void port_SysFree_Thunk14(CPUState* ctx) {
    const u32 ptr = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = ptr; ctx->gpr[31] = arg4;
    if (ptr) {
        guest_call(ctx, PSO3_SysFreeIfNotNull_Thunk, ptr);
        ctx->gpr[0] = (u32)(s32)(s16)arg4;
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_SysFree_8002C634, ptr);
    }
    ctx->gpr[3] = ptr;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C65E0 PSO3_Table_CountByFlagSum (13 instructions). Runs PSO3_Table_CountByFlag(&a, &b) (counts active entries with
 *  flag 0 / non-zero) and returns a + b. */
void port_Table_CountByFlagSum(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Table_CountByFlag, sp + 0xC, sp + 8);
    const u32 a = g_u32(ctx, sp + 0xC), b = g_u32(ctx, sp + 8);
    ctx->gpr[0] = b;
    ctx->gpr[3] = a + b;
    port_frame_leave(ctx, 0x10);
}

#define SLOT_TABLE G_RESULT_TABLE   /* 4 slot records of 0x8C bytes (the table built by BattleEntry_BuildSlotTable) */

/** 802C6614 PSO3_Table_CountByFlag (24 instructions). Walks the 4 records (0x8C bytes each) at 0x804F2FE8; for each
 * with a non-zero signed byte at +0x66 it adds one to *r3 when the word at +0x10 is 0, else to *r4. Leaf; r3 unchanged. */
void port_Table_CountByFlag(CPUState* ctx) {
    const u32 out0 = ctx->gpr[3], out1 = ctx->gpr[4];
    const u32 base = SLOT_TABLE;   /* lis -0x7fb1; addi 0x2fe8 */
    g_w32(ctx, out0, 0);
    g_w32(ctx, out1, 0);
    for (u32 i = 0; i < 4; i++) {
        const u32 rec = base + i * ENTRY_SIZE;
        if (g_s8(ctx, rec + ENTRY_KIND) == 0) continue;
        if (g_s32(ctx, rec + 0x10) == 0) g_w32(ctx, out0, g_u32(ctx, out0) + 1);
        else g_w32(ctx, out1, g_u32(ctx, out1) + 1);
    }
}

enum { TEFF2D_KIND = 0x1C, TEFF2D_FRAME = 0x20, TEFF2D_LIFETIME = 0x24 };   /* TEff2DScreen: 0 radial burst / 1 flash; frame counter; lifetime, -1 = forever */

/** 802C7260 PSO3_TEff2DScreen_Render (17 instructions). Draws the 2D screen effect chosen by +0x1C: 0 = radial
 * burst, 1 = flash; other values draw nothing. */
void port_TEff2DScreen_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const s32 kind = g_s32(ctx, self + TEFF2D_KIND);
    if (kind == 1) guest_call(ctx, PSO3_TEff2DScreen_DrawFlash, self);
    else if (kind == 0) guest_call(ctx, PSO3_TEff2DScreen_DrawRadialBurst, self);
    port_frame_leave(ctx, 0x10);
}

/** 802C72A4 PSO3_TEff2DScreen_Update (17 instructions). Counts a frame (+0x20); when a lifetime is set (+0x24, -1 =
 *  forever) and the counter has passed it, marks the effect for delete. Argument r3 = effect. */
void port_TEff2DScreen_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[4] = g_u32(ctx, self + TEFF2D_FRAME);
    g_w32(ctx, self + TEFF2D_FRAME, ctx->gpr[4] + 1);
    const u32 life = g_u32(ctx, self + TEFF2D_LIFETIME);
    ctx->gpr[4] = life;
    ctx->gpr[0] = g_u32(ctx, self + TEFF2D_FRAME);
    if ((s32)life != -1 && g_s32(ctx, self + TEFF2D_FRAME) > (s32)life)
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self, life);                             /* UIObject_MarkForDelete */
    port_frame_leave(ctx, 0x10);
}

#define F32_20_0 SMALL_DATA(-0x69C8)   /* f32 20.0 (r13-0x69C8): amount subtracted from the other side's counter */

/* TCCTitleSelPlayerSide fields (as in sys/str.c / sys/tutorial_window.c) */
enum { TITLESEL_SELECTED = 0xE0, TITLESEL_OTHER_SIDE = 0xE4, TCSEL_VALUE_A = 0xE8, TITLESEL_ALPHA = 0xF0 };

/** 802C77DC PSO3_TCCTitleSelPlayerSide_State2_HandleInput (109 instructions). Per-frame input of the player-side
 *  selection: counts the frame for the current side (self+0xE0 indexes the counters at self+0xE8), lowers the other
 *  counter (self+0xE4 side, at self+0xF0) by the constant at r13-0x69C8 (clamped at 0), then reads the pad record
 *  0x804A2AE8: button 2 = cancel (side = -1, sound 0x51426, state 3); button 4 = confirm (sound 0x51424, state 3, and
 *  global r13-0x4408 = side != 0); left (0x20, side 0) / right (0x10, side 1) toggles the side with sound 0x5145C. */
void port_TCCTitleSelPlayerSide_State2_HandleInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    g_w32(ctx, sp + 8, 0x43300000u);
    const double bias = read_f64(ctx, G_F64_I2F_BIAS_19C8);                        /* lis -0x7fbe; lfd 0x19c8 */
    set_fpr(ctx, 2, bias);
    {
        const u32 side = g_u32(ctx, self + TITLESEL_SELECTED);
        const u32 a = self + (side << 2);
        g_w32(ctx, a + TCSEL_VALUE_A, g_u32(ctx, a + TCSEL_VALUE_A) + 1);                 /* frames spent on this side */
    }
    /* lower the counter of the other side by 20.0 frames, clamped at 0 */
    const u32 cur = g_u32(ctx, self + TITLESEL_OTHER_SIDE);
    const float sub = g_f32(ctx, F32_20_0);
    set_fpr(ctx, 0, sub);
    const u32 cell = self + (cur << 2);
    g_w32(ctx, sp + 0xC, g_u32(ctx, cell + TITLESEL_ALPHA) ^ 0x80000000u);
    set_fpr(ctx, 1, (float)(read_f64(ctx, sp + 8) - bias));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
    {
        u64 converted;
        if (ppc_fctiw(ctx, ctx->fpr[0], true, &converted)) {
            union {u64 u; double d;} value = {converted}; ctx->fpr[0] = value.d;
        }
        union {double d; u64 u;} bits = {ctx->fpr[0]};
        g_w32(ctx, sp + 0x10, (u32)(bits.u >> 32)); g_w32(ctx, sp + 0x14, (u32)bits.u);
        ctx->gpr[0] = (u32)bits.u;
        g_w32(ctx, cell + TITLESEL_ALPHA, (u32)bits.u);
    }
    {
        const u32 cell2 = self + (g_u32(ctx, self + TITLESEL_OTHER_SIDE) << 2);
        ctx->gpr[3] = cell2;
        if ((s32)g_u32(ctx, cell2 + TITLESEL_ALPHA) < 0) g_w32(ctx, cell2 + TITLESEL_ALPHA, 0);
    }
    /* pad: button 2 = cancel, button 4 = confirm, left / right toggles the side */
    const u32 pad = G_PAD_MAIN;                                        /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */
    ctx->gpr[30] = pad;
    u32 r = guest_call(ctx, PSO3_Pad_IsPressedWithStick, pad, 2);
    ctx->gpr[3] = r;
    if (r != 0) {
        g_w32(ctx, self + TITLESEL_SELECTED, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_SE_Play_80130608, 0x51426u, 0, 0, 0);
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);
    } else {
        r = guest_call(ctx, PSO3_Pad_IsPressedWithStick, pad, 4);
        ctx->gpr[3] = r;
        if (r != 0) {
            guest_call(ctx, PSO3_SE_Play_80130608, 0x51424u, 0, 0, 0);
            guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);
            ctx->gpr[0] = g_u32(ctx, self + TITLESEL_SELECTED);
            if (g_u32(ctx, self + TITLESEL_SELECTED) == 0) { ctx->gpr[0] = 0; g_w32(ctx, G_STORY_SIDE_WORD, 0); }
            else { ctx->gpr[0] = 1; g_w32(ctx, G_STORY_SIDE_WORD, 1); }
        } else {
            int toggle = 0;
            if (g_u32(ctx, self + TITLESEL_SELECTED) == 0) {
                r = guest_call(ctx, PSO3_Pad_IsPressedWithStick, pad, 0x20);
                ctx->gpr[3] = r;
                if (r != 0) toggle = 1;
            }
            if (!toggle && g_u32(ctx, self + TITLESEL_SELECTED) == 1) {
                r = guest_call(ctx, PSO3_Pad_IsPressedWithStick, pad, 0x10);
                ctx->gpr[3] = r;
                if (r != 0) toggle = 1;
            }
            if (toggle) {
                guest_call(ctx, PSO3_SE_Play_80130608, 0x5145Cu, 0, 0, 0);
                guest_call(ctx, PSO3_TCCTitleSelPlayerSide_ToggleSide, self);
            }
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { MOVEFILE_MODE = 0x34, MOVEFILE_LAYOUT = 0x6C };   /* as in sys/ccad_multi_ply_chr_select.c / sys/window_meseta.c */

/* TCCAdAeMultiPlyMoveFile fields (named in readability round 3). */
enum {
    MOVEFILE_LAYER_74 = 0x74,   /* layer whose element is attached for the used save slots */
};

/** 802DD268 PSO3_TCCAdAeMultiPlyMoveFile_RefreshLayout (108 instructions). When the menu's field +0x34 is 1 or 2 and
 *  both layouts (+0x6C, +0x74) exist, refreshes the 4 slot icons of the second column: either clears them all and
 *  refreshes the slot texts, or (when the global has a valid object state) sets each used slot's kind, else clears it.
 *  Argument r3 = menu. */
void port_TCCAdAeMultiPlyMoveFile_RefreshLayout(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    if (guest_call(ctx, PSO3_Field34_Equals, self, 1) != 0 || guest_call(ctx, PSO3_Field34_Equals, self, 2) != 0) {  /* Field34_Equals */
        if (g_u32(ctx, self + MOVEFILE_LAYOUT) != 0 && g_u32(ctx, self + MOVEFILE_LAYER_74) != 0) {
            const u32 flag = g_u32(ctx, self + MOVEFILE_MODE) != 1;            /* subfic/addic/subfe: field34 != 1 */
            ctx->gpr[30] = flag;
            const u32 base = G_HELD_PLATE_LAYOUTS /* lis -0x7fbe; addi 0x3bf0 */ + flag * 32;
            const u32 glob = guest_call(ctx, PSO3_Global_Get4cdc);            /* Global_Get4cdc */
            if (glob != 0 && guest_call(ctx, PSO3_Object_CheckStateRange, glob) != 0) {   /* Object_CheckStateRange */
                ctx->gpr[31] = base;
                for (u32 k = 4; k < 8; k++) {
                    ctx->gpr[30] = k;
                    const u32 elem = g_u32(ctx, base + h115_g4_slotoff(k));
                    if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk2, k - 4) != 0) {   /* SaveSlot_IsUsed_Thunk2 */
                        u32 kind = g_u32(ctx, self + MOVEFILE_LAYER_74);
                        if (kind) kind += 0x1C;
                        guest_call(ctx, PSO3_LayoutElem_SetKind4, g_u32(ctx, self + MOVEFILE_LAYOUT) + LAYER_ELEMS, elem, kind, 0);   /* LayoutElem_SetKind4 */
                    } else {
                        guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + MOVEFILE_LAYOUT) + LAYER_ELEMS, elem);            /* LayoutElem_Clear */
                    }
                }
                ctx->gpr[30] = 8;
            } else {
                ctx->gpr[30] = base;
                for (u32 k = 4; k < 8; k++) {
                    ctx->gpr[31] = k;
                    const u32 elem = g_u32(ctx, base + h115_g4_slotoff(k));
                    guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + MOVEFILE_LAYOUT) + LAYER_ELEMS, elem);                /* LayoutElem_Clear */
                }
                ctx->gpr[31] = 8;
                guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_RefreshSlotTexts, self, 1);                    /* RefreshSlotTexts */
            }
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TTextDrawBuffer fields (as in sys/tutorial_window.c) */
enum { TDB_X = 0x0C, TDB_Y = 0x10, TDB_HEIGHT = 0x18, TDB_LINES = 0x1C, TDB_LINE_COUNT = 4, TDB_LINE_STRIDE = 0x10,
       TDB_LINE_ATTR = 4, TDB_LINE_XOFF = 8 };

/** 802F573C PSO3_Object_SetFloatPairs4 (18 instructions). Leaf: copies r6 (0..4) float pairs, the floats at r4[i] and
 *  r5[i], into the object's table at +0x1C: entry i (0x10 bytes) gets them at +8 and +0xC. Counts < 0 or > 4 do
 *  nothing. */
void port_Object_SetFloatPairs4(CPUState* ctx) {
    const s32 count = (s32)ctx->gpr[6];
    if (count < 0 || count > TDB_LINE_COUNT) return;
    u32 entry = ctx->gpr[3] + TDB_LINES, src1 = ctx->gpr[4], src2 = ctx->gpr[5];
    ctx->gpr[3] = entry;
    if (count == 0) return;
    for (s32 i = 0; i < count; i++) {
        const u32 a = g_u32(ctx, src1);
        ctx->fpr[0] = ctx->ps1[0] = g_f32(ctx, src1);
        src1 += 4;
        g_w32(ctx, entry + TDB_LINE_XOFF, a);
        const u32 b = g_u32(ctx, src2);
        ctx->fpr[0] = ctx->ps1[0] = g_f32(ctx, src2);
        src2 += 4;
        g_w32(ctx, entry + 0xC, b);
        entry += TDB_LINE_STRIDE;
    }
    ctx->gpr[3] = entry;
    ctx->gpr[4] = src1;
    ctx->gpr[5] = src2;
}

#define F32_0_0 CONST_POOL_BELOW(0x3008)    /* f32 0.0 */
#define F32_18_0 CONST_POOL_BELOW(0x3004)   /* f32 18.0 */

/* Vt804863f8 fields (named in readability round 3). */
enum {
    TDB_Z = 0x14,   /* f32 z position, set to 0.0 next to TDB_X/TDB_Y */
    TDB_LINE_YOFF = 0xC,   /* f32 y offset of the text line (0.0) */
};

/** 802F5B0C PSO3_Vt804863f8_Ctor (33 instructions). Constructor of the object with vtable 0x804863F8: runs the base
 *  constructor PSO3_Vt8045b260_Ctor, sets the vtable at +8, floats +0xC/+0x10/+0x14 = r2-0x3008 value and +0x18 =
 *  r2-0x3004 value, +0x5C = 0, and 4 table entries at +0x1C (0x10 bytes each: 0, -1, float A, float A).
 *  Returns the object. */
void port_Vt804863f8_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* base constructor, then this class's vtable and float fields */
    guest_call(ctx, PSO3_Vt8045b260_Ctor, self);
    set_fpr(ctx, 1, g_f32(ctx, F32_0_0));
    set_fpr(ctx, 0, g_f32(ctx, F32_18_0));
    g_w32(ctx, self + 8, G_TEXTDRAWBUFFER_VTABLE);                                   /* lis -0x7fb8; addi 0x63f8 */
    write_f32(ctx, self + TDB_X, ctx->fpr[1]);
    write_f32(ctx, self + TDB_Y, ctx->fpr[1]);
    write_f32(ctx, self + TDB_Z, ctx->fpr[1]);
    write_f32(ctx, self + TDB_HEIGHT, ctx->fpr[0]);
    g_w32(ctx, self + 0x5C, 0);
    /* 4 table entries of 0x10 bytes: 0, -1, 0.0, 0.0 */
    u32 entry = self + TDB_LINES;
    for (u32 i = 0; i < TDB_LINE_COUNT; i++) {
        g_w32(ctx, entry, 0);
        g_w32(ctx, entry + TDB_LINE_ATTR, 0xFFFFFFFFu);
        write_f32(ctx, entry + TDB_LINE_XOFF, ctx->fpr[1]);
        write_f32(ctx, entry + TDB_LINE_YOFF, ctx->fpr[1]);
        entry += TDB_LINE_STRIDE;
    }
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
