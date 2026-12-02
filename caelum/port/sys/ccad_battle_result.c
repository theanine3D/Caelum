/* Hot-function batch137 (2026-11-28 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch137.md). */
#include "port.h"
static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

enum { H137_G1_NONE = 0xFFFFFFFFu };

/* ---- object field offsets (the objects are guest structs; names given by what the code does with them) ---- */
enum {
    OBJ_VTABLE = 0x18,            /* every TObject: pointer to its vtable */
    OBJ_DATA = 0x1C,              /* script/data block (or buffer) the object owns */
    AELAYER_EMBEDDED = 0x1C,      /* TAeLayer: the embedded layout element (what the LayoutElem_* calls take) */
    EVSCRIPT_WINDOW_0 = 0x20,     /* TEventScriptRunner: message window / table */
    EVSCRIPT_WINDOW_1 = 0x24,     /* TEventScriptRunner: second window */
    SCRIPT_BLOCK_ENTRIES_OFFSET = 8,   /* script block: offset of the entry area */
    SCRIPT_BLOCK_ENTRY_COUNT = 0xC,    /* script block: number of entries */
    SCRIPT_BLOCK_HEADER_SIZE = 0x30,   /* script block: fixed header before the entry words */

    /* container with five slot objects (TCCEntryCounter-style slot table) */
    SLOTS_B0_WORDS = 0xB0,        /* five words, reset to -1 */
    SLOTS_OBJECT = 0x74,          /* + idx*4: the slot's object */
    SLOTS_TABLE_SLOT = 0x88,      /* + idx*4: which slot-table entry the object is parented under */
    SLOTS_PENDING = 0x9C,         /* + idx*4: pending pointer, cleared when the object is re-parented */
    SLOTS_COUNT = 5,
    MEM_ZERO_BLOCK_SIZE = 0x9000,
    MEM_MOVE_RECORD_SIZE = 0x110,
    MEM_MOVE_RECORDS = 4,
    PLAYER_SLOT_COUNT = 9,

    /* TCShopTradeSequence */
    SHOPTRADE_WINDOW_FIRST = 0x44,   /* player-select menu for the first player */
    SHOPTRADE_WINDOW_SECOND = 0x48,  /* player-select menu for the second player */
    SHOPTRADE_TRADE = 0x54,          /* the CardTrade object */
    TRADESEQ_WINDOW = 0x2C,          /* message window */
    SHOPTRADE_NO_PLAYER = 4,         /* "nobody selected" entry */

    /* CardTrade object */
    TRADE_FLAGS = 0x1C,              /* u16 flag bits (cleared by the constructor) */
    TRADE_STATE = 0x1E,              /* s8: trade state, 0-1 early, 2-3 packet exchange */
    TRADE_PLAYER_A = 0x20,           /* TTradeCardPlayer window */
    TRADE_PLAYER_B = 0x24,           /* TTradeCardPlayer window */
    TRADE_SESSION = 0x28,            /* session pointer (arg r5 of the constructor) */

    /* TCCRuleSelectMenu */
    RULEMENU_ROWS = 0x2E0,    /* s32 number of rule entries */
    RULEMENU_OPTIONS = 0x2E8,        /* u32[count]: current values */
    RULEMENU_LOADED = 0x31C,         /* u32[count]: values as loaded */

    /* TCCAdBattleResult team result screen */
    BRES_LAYOUT_MODE = 0x34,         /* 0 intro layout, 1 large layout */
    TEAM_PKG_LAYOUT = 0x60,              /* parent layer the AE layers are created under */
    BRES_LAYER_INTRO = 0x64,         /* layer of the intro layout */
    BRES_LAYER_68 = 0x68,
    BRES_LAYOUT = 0x6C,
    BRES_STATS_LAYOUT = 0x70,         /* layer whose text elements the large layout fills */
    BRES_LAYER_RATING = 0x74,        /* rating-change layer */
    BRES_PANELS = 0x84,              /* + team*0x10 + n*4: player panels */
    BRES_CURSOR = 0xA4,
    BRES_PANEL_COUNT = 0xAC,          /* + team*4: number of players in the team */
    BRES_RATING_REC = 0xB4,          /* + team*0x10: rating record {present, number, flag, flag} */
    BRES_TEAM_ENTRIES = 0xD4,        /* + team*0x20 + n*8: {choice, player} */
    BRES_TEAM_ENTRY_STRIDE = 0x20,   /* per team: four entries of 8 bytes */
    BRES_PANEL_TEAM_STRIDE = 0x10,   /* per team: four panel pointers */
    BRES_RATING_STRIDE = 0x10,       /* per team rating record */
    RATING_NUMBER = 4,               /* rating record: the signed rating change */
    RATING_FLAGS = 8,                /* rating record: two words (win / lose marker), -1 = none */
    TEAM_LINE0_TEXT = 0x114,         /* TCCAdBattleResult_Team: first text record */
    RESULT_NAMES = 0x190,            /* TCCAdBattleResult_Team: name strings (0x14 bytes each) */
    TEAM_PLAYTIME_STR = 0x2D0,       /* play time string */
    TEAM_POINTS_STR = 0x2E4,         /* points string */
};

/* ---- stack slots ---- */
enum {
    STK_GLYPH_TEXT = 8,              /* BuildRatingChangeLayer: 4 text element ids for the digit glyph positions */
    STK_DIGITS = 0x18,               /* BuildRatingChangeLayer: formatted number (4 chars) */
    STK_TEXT_TABLE = 0x2C,           /* BuildRatingChangeLayer: 14 element ids copied from the table below */
};

/* ---- data addresses ---- */
#define MEM_ZERO_BLOCK G_MEM_ZERO_BLOCK          /* 0x9000-byte block cleared by Mem_ZeroThunkY */
#define MEM_MOVE_DST G_ENTRY_ROW_TABLE            /* four 0x110-byte records, destination */
#define MEM_MOVE_SRC G_MEM_MOVE_SRC            /* the same records, source */
#define PLAYER_SLOT_MAP_TABLE G_SEAT_TO_SLOT_TABLE   /* u32[9]: slot index -> player slot (-1 = none) */
#define VTABLE_TRELEASEWHENIDLE G_VTABLE_TRELEASEWHENIDLE
#define VTABLE_TEVENTSCRIPTRUNNER G_VTABLE_TEVENTSCRIPTRUNNER
#define VTABLE_TANON_F218 G_VTABLE_TANON_F218
#define RATING_ELEM_TABLE G_RATING_ELEM_TABLE       /* 14 layout element ids (0x1C, 0x1D, 0x1B, 0x21 ...) */
#define RATING_GLYPH_TABLE G_RATING_GLYPH_TABLE      /* 4 words, all 0 (overwritten right after) */
#define RATING_DIGIT_INDEX_TABLE G_RATING_DIGIT_INDEX_TABLE /* digit 0..9 -> glyph element index (0, 1, 2, 3 ...) */

/* helper from draft 1 */
static u32 h137_g1_pick(CPUState* ctx, u32 entries, u32 sp, u32 outOff, int mode) {
    u32 count = 0;
    for (u32 i = 0; i < 4; i++) {
        const u32 e = entries + i * 0x20;
        int ok;
        if (mode == 0) ok = g_u32(ctx, e) != 0 && g_u32(ctx, e + 4) == 0;
        else ok = g_u32(ctx, e) != 0 && g_u32(ctx, e + 4) == 0 && g_u32(ctx, e + 8) != 0;
        if (ok) { g_w32(ctx, sp + 0x18 + count * 4, i); count++; }
    }
    if ((s32)count <= 0) return H137_G1_NONE;
    guest_call(ctx, PSO3_Rand_ShuffledIndices, sp + outOff, 1, count);    /* PSO3_Rand_ShuffledIndices (draws random numbers) */
    const u32 idx = g_u32(ctx, sp + outOff);
    return (u32)(s32)(s16)g_u32(ctx, sp + 0x18 + idx * 4);
}

/* helper from draft 2 */
/* the layout element of the object at self+0x70 (its +0x1C part), or null */
static u32 h137_g2_elem(CPUState* ctx, u32 self) {
    const u32 object = g_u32(ctx, self + BRES_STATS_LAYOUT);
    return object ? object + AELAYER_EMBEDDED : 0;
}

/* helper from draft 3 */
/* element of the layer at self+0x64 (layer + AELAYER_EMBEDDED, or 0 when there is no layer) */
static u32 h137_g3_elem(CPUState* ctx, u32 self) {
    const u32 layer = g_u32(ctx, self + BRES_LAYER_INTRO);
    return layer ? layer + AELAYER_EMBEDDED : 0;
}

/* helper from draft 4 */
/* BuildRatingChangeLayer body: returns the value the original leaves in r3. */
static u32 h137_g4_build_rating(CPUState* ctx, u32 sp, u32 self, u32 parent, u32 layoutId) {
    /* no parent -> nothing to build */
    if (parent == 0) return 0;
    const u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, parent, layoutId, 0x10);
    if (layer == 0) return 0;
    ctx->gpr[30] = layer;
    ctx->gpr[25] = self;
    /* 14 layout element ids copied from RATING_ELEM_TABLE (lis -0x7fbe; addi -0x1240) to the stack */
    for (u32 w = 0; w < 14; w++) g_w32(ctx, sp + STK_TEXT_TABLE + w * 4, g_u32(ctx, RATING_ELEM_TABLE + w * 4));
    /* per team: caption, signed number as glyphs, win/lose markers */
    for (u32 team = 0; team < 2; team++) {
        const u32 rec = self + BRES_RATING_REC + team * BRES_RATING_STRIDE;
        if (g_u32(ctx, rec) == 0) continue;
        const u32 base = sp + STK_TEXT_TABLE + team * 4;
        guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layer + AELAYER_EMBEDDED, g_u32(ctx, base), 0xA);
        /* the four glyph slots: first filled from RATING_GLYPH_TABLE (lis -0x7fbe; addi -0x1208), then overwritten with the team's element ids */
        g_w32(ctx, sp + STK_GLYPH_TEXT, g_u32(ctx, RATING_GLYPH_TABLE));
        g_w32(ctx, sp + STK_GLYPH_TEXT + 4, g_u32(ctx, RATING_GLYPH_TABLE + 4));
        g_w32(ctx, sp + STK_GLYPH_TEXT + 8, g_u32(ctx, RATING_GLYPH_TABLE + 8));
        g_w32(ctx, sp + STK_GLYPH_TEXT + 0x0C, g_u32(ctx, RATING_GLYPH_TABLE + 0x0C));
        g_w32(ctx, sp + STK_GLYPH_TEXT, g_u32(ctx, base + 8));
        g_w32(ctx, sp + STK_GLYPH_TEXT + 4, g_u32(ctx, base + 0x10));
        g_w32(ctx, sp + STK_GLYPH_TEXT + 8, g_u32(ctx, base + 0x18));
        g_w32(ctx, sp + STK_GLYPH_TEXT + 0x0C, g_u32(ctx, base + 0x20));
        guest_call(ctx, PSO3_Number_ToDigitWords, g_u32(ctx, rec + RATING_NUMBER), sp + STK_DIGITS, 4, 0xD);
        int done = 0;
        for (u32 j = 0; j < 4; j++) {
            if (done) break;
            const s32 ch = g_s8(ctx, sp + STK_DIGITS + j);
            const u32 text = g_u32(ctx, sp + STK_GLYPH_TEXT + j * 4);
            if (ch == '+') guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layer + AELAYER_EMBEDDED, text, 0xE);
            else if (ch == '-') guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layer + AELAYER_EMBEDDED, text, 0xD);
            else if (ch == 0) done = 1;
            else if (ch == ' ') { /* nothing */ }
            else {
                const u32 index = g_u32(ctx, RATING_DIGIT_INDEX_TABLE + (u32)(ch - 0x30) * 4);   /* lis -0x7fbe; addi -0x12d8 */
                guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layer + AELAYER_EMBEDDED, text, index);
            }
        }
        for (u32 k = 0; k < 2; k++) {
            const u32 flag = g_u32(ctx, rec + RATING_FLAGS + k * 4);
            if (flag == 0xFFFFFFFFu) continue;
            const u32 item = g_u32(ctx, base + 0x28 + k * 8);
            guest_call(ctx, PSO3_LayoutElem_SetKind2_8024EFA4, layer + AELAYER_EMBEDDED, item, flag != 0 ? 0x25 : 0x28);
        }
    }
    return layer;
}

/* helper from draft 4 */
static u32 h137_g4_release_slots(CPUState* ctx, u32 self) {
    u32 obj = g_u32(ctx, self + BRES_LAYER_68);
    if (obj) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        g_w32(ctx, self + BRES_LAYER_68, 0);
    }
    obj = g_u32(ctx, self + BRES_CURSOR);
    if (obj) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
        g_w32(ctx, self + BRES_CURSOR, 0);
    }
    ctx->gpr[3] = obj;
    return obj;
}

/** 80285434 PSO3_Mem_ZeroThunkY (13 instructions). Clears the 0x9000-byte block at 0x804D79C8 with memset. */
void port_Mem_ZeroThunkY(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[5] = MEM_ZERO_BLOCK_SIZE;
    guest_call(ctx, SDK_memset, MEM_ZERO_BLOCK /* lis -0x7fb3; addi 0x79c8 */, 0, MEM_ZERO_BLOCK_SIZE);
    port_frame_leave(ctx, 0x10);
}

/** 8028A364 PSO3_Mem_MoveThunk6 (23 instructions). Copies four 0x110-byte records from 0x804F1E20 to 0x804F19E0 with memmove. */
void port_Mem_MoveThunk6(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[29] = MEM_MOVE_DST; /* lis -0x7fb1; addi 0x19e0 : destination */
    ctx->gpr[30] = MEM_MOVE_SRC; /* lis -0x7fb1; addi 0x1e20 : source */
    ctx->gpr[28] = 0;
    ctx->gpr[31] = 0;
    do {
        guest_call(ctx, SDK_memmove, ctx->gpr[29] + ctx->gpr[31], ctx->gpr[30] + ctx->gpr[31], MEM_MOVE_RECORD_SIZE);
        ctx->gpr[28]++;
        ctx->gpr[31] += MEM_MOVE_RECORD_SIZE;
    } while ((s32)ctx->gpr[28] < MEM_MOVE_RECORDS);
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8028A690 PSO3_PlayerSlot_Clear_Thunk (22 instructions). Looks up slot index (0..8) in the table at 0x8041E140; if valid (not -1) clears that player slot, else returns 0. */
void port_PlayerSlot_Clear_Thunk(CPUState* ctx) {
    const u32 slot = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    if ((s32)slot < 0 || (s32)slot >= PLAYER_SLOT_COUNT) {
        ctx->gpr[3] = 0;
    } else {
        const u32 mapped = g_u32(ctx, PLAYER_SLOT_MAP_TABLE /* lis -0x7fbe; addi -0x1ec0 */ + (slot << 2));
        ctx->gpr[3] = mapped;
        if (mapped == 0xFFFFFFFFu) ctx->gpr[3] = 0;
        else guest_call(ctx, PSO3_PlayerSlot_Clear, mapped, arg4, arg5);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8029076C PSO3_TCCEntryCounterSequence_SendStartPacket (13 instructions). Byte-swaps the start packet (16-bit at +2, 32-bit at +0xC) and sends it traced. */
void port_TCCEntryCounterSequence_SendStartPacket(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16At2And32Alt56, self);
    guest_call(ctx, PSO3_Net_SendPacketTraced, self);             /* PSO3_Net_SendPacketTraced (network send) */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802907D4 PSO3_TCCEntryCounterSequence_InitStartPacket (16 instructions). Fills a start packet: calls
 *  PSO3_GetGlobalByte6CC8(self), then sets byte 4 = 0x3F and byte 1 = 5; returns self. */
void port_TCCEntryCounterSequence_InitStartPacket(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_GetGlobalByte6CC8, self);
    g_w8(ctx, self + 4, 0x3F);
    g_w8(ctx, self + 1, 5);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802916D4 PSO3_Table_ResetSlotsB0 (9 instructions). Sets the five words at +0xB0..+0xC0 of the table in r3 to -1. */
void port_Table_ResetSlotsB0(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    for (u32 i = 0; i < SLOTS_COUNT; i++) g_w32(ctx, self + SLOTS_B0_WORDS + i * 4, 0xFFFFFFFFu);
    ctx->gpr[0] = 0xC0;                         /* leftovers of the loop (volatile) */
    ctx->gpr[4] = 20;
    ctx->gpr[5] = 0xFFFFFFFFu;
    ctx->ctr = 0;
}

/** 802917B0 PSO3_Object_SetParentAndFlag_Thunk (23 instructions). If slot index (r4) is 0..4: sets parent and flag, then clears bits of the slot object's +0x58 flags and sets its clip state; returns the slot object (else self). */
void port_Object_SetParentAndFlag_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = slot;
    ctx->gpr[30] = self;
    if ((s32)slot >= 0 && (s32)slot < SLOTS_COUNT) {
        guest_call(ctx, PSO3_Object_SetParentAndFlag, self, slot);
        const u32 obj = g_u32(ctx, self + (slot << 2) + SLOTS_OBJECT);
        ctx->gpr[31] = obj;
        guest_call(ctx, PSO3_Object_Clear58Bits12, obj);
        guest_call(ctx, PSO3_AeHost_SetClipState4, obj);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029187C PSO3_Object_SetParentAndFlag (31 instructions). For slot index `idx` (0..4) of a container: re-parents the
 *  object stored at +0x74+4*idx under the slot-table entry selected by +0x88+4*idx, resets its message text, sets
 *  its flag 4 and clears the pointer at +0x9C+4*idx. Out-of-range idx does nothing. Args: r3 = self, r4 = idx. */
void port_Object_SetParentAndFlag(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    if ((s32)idx >= 0 && (s32)idx < SLOTS_COUNT) {
        const u32 off = idx << 2;
        ctx->gpr[31] = off;
        const u32 table = g_u32(ctx, self + OBJ_DATA);
        const u32 object = g_u32(ctx, self + off + SLOTS_OBJECT);
        const u32 slot = g_u32(ctx, self + off + SLOTS_TABLE_SLOT);
        ctx->gpr[30] = object;
        const u32 entry = guest_call(ctx, PSO3_Table_GetSlot1c, table, slot);
        guest_call(ctx, PSO3_TObject_SetParent, object, entry);
        guest_call(ctx, PSO3_TMessageText_GetLinePtrViaThunk3, object);
        guest_call(ctx, PSO3_TMessageText_SetFlag58_4, object);
        ctx->gpr[3] = self + off;
        g_w32(ctx, self + off + SLOTS_PENDING, 0);
    } else {
        ctx->gpr[3] = self;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80291F58 PSO3_EventScript_AdvanceToOffset (27 instructions). Returns the address of the script entry `index`
 *  inside the script block, or 0 when the object's flag word (+0x20) is not 1. */
void port_EventScript_AdvanceToOffset(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = index;
    if (guest_call(ctx, PSO3_Object_Check20Is1, self) == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 block = g_u32(ctx, self + OBJ_DATA);
        const u32 count = g_u32(ctx, block + SCRIPT_BLOCK_ENTRY_COUNT);
        const u32 off = g_u32(ctx, block + SCRIPT_BLOCK_ENTRIES_OFFSET);
        const u32 base = block + (off + (count << 2) + SCRIPT_BLOCK_HEADER_SIZE);
        ctx->gpr[31] = base;
        const u32 entry = guest_call(ctx, PSO3_Table_GetEntryPtrAlt, self, index);
        ctx->gpr[3] = base + entry;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80291FC4 PSO3_Table_GetEntryPtrAlt (28 instructions). Returns entry `index` of the table behind self+0x1C (index out of range -> entry 0), or 0 if self fails the field-0x20 check. */
void port_Table_GetEntryPtrAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg4;
    if (!guest_call(ctx, PSO3_Object_Check20Is1, self)) {
        ctx->gpr[3] = 0;
    } else {
        s32 index = (s32)arg4;
        const u32 table = g_u32(ctx, self + OBJ_DATA);
        if (index < 0 || !((s32)g_u32(ctx, table + SCRIPT_BLOCK_ENTRY_COUNT) > index)) index = 0;
        ctx->gpr[31] = (u32)index;
        ctx->gpr[3] = g_u32(ctx, table + g_u32(ctx, table + SCRIPT_BLOCK_ENTRIES_OFFSET) + SCRIPT_BLOCK_HEADER_SIZE + ((u32)index << 2));
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80292110 PSO3_Object_GetSub10 (17 instructions). Returns &(*(self+0x1C))+0x10 when the flag check passes, else 0. */
void port_Object_GetSub10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_Object_Check20Is1, self) != 0)
        ctx->gpr[3] = g_u32(ctx, self + OBJ_DATA) + 0x10;
    else
        ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802921EC PSO3_TReleaseWhenIdle_Dtor (30 instructions). Destructor: sets the vtable, releases the object when idle,
 *  frees the buffer at +0x1C, runs the TObject destructor and frees the object when (s16)arg4 > 0. Returns self. */
void port_TReleaseWhenIdle_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TRELEASEWHENIDLE);   /* vtable: lis -0x7fb8; addi -0xee0 */
        guest_call(ctx, PSO3_TReleaseWhenIdle_ReleaseWhenIdle, self);
        const u32 buffer = g_u32(ctx, self + OBJ_DATA);
        if (buffer) {
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, buffer);
            g_w32(ctx, self + OBJ_DATA, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80292944 PSO3_TEventScriptRunner_Dtor (25 instructions). Destructor: sets the vtable (0x8047F170), clears +0x20 and
 *  +0x24, runs the TObject destructor without freeing, and frees the object when the flags (r4, signed 16 bit) are
 *  positive. A null self does nothing. Returns self. Args: r3 = self, r4 = flags. */
void port_TEventScriptRunner_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEVENTSCRIPTRUNNER /* lis -0x7fb8; addi -0xe90 */);
        g_w32(ctx, self + EVSCRIPT_WINDOW_0, 0);
        g_w32(ctx, self + EVSCRIPT_WINDOW_1, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80294F50 PSO3_TAnonVt1847f218_Dtor (22 instructions). Destructor: installs vtable 0x8047F218, runs the TObject dtor, frees the object when the delete flag (r4, signed 16-bit) is > 0; returns self. */
void port_TAnonVt1847f218_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TANON_F218);       /* lis -0x7fb8; addi -0xde8 */
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80294FA8 PSO3_Object_CreateWithAlloc (32 instructions). Constructs the object, sets its vtable (0x8047F218) and fills 16 child slots at +0x1C with freshly allocated 0x1C-byte TObjects, each chained to the previous one. Returns self. */
void port_Object_CreateWithAlloc(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[28] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TANON_F218 /* lis -0x7fb8; addi -0xde8 */);
    ctx->gpr[30] = self;
    ctx->gpr[29] = 0;
    ctx->gpr[31] = 0;
    do {
        u32 child = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
        if (child) child = guest_call(ctx, PSO3_TObject_Ctor_80134A60, child, ctx->gpr[30]);
        g_w32(ctx, self + ctx->gpr[31] + 0x1C, child);
        ctx->gpr[29]++;
        ctx->gpr[30] = g_u32(ctx, self + ctx->gpr[31] + 0x1C);
        ctx->gpr[31] += 4;
    } while ((s32)ctx->gpr[29] < 0x10);
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80295508 PSO3_IllustDemo_CreatePackage (21 instructions). Allocates a 0x5C-byte AePackage, constructs it
 *  (arg = r3 as load flag) and stores the pointer (or 0) in the small-data slot -0x4220(r13). */
void port_IllustDemo_CreatePackage(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x5C);
    if (obj) obj = guest_call(ctx, PSO3_AePackage_Ctor, obj, 0, G_STR_ILLUST_DEMO /* lis -0x7fbe; addi -0x1ae4 */, arg);
    g_w32(ctx, 0x80581F20u + (u32)(s32)-0x4220, obj);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029853C PSO3_TCShopTradeSequence_St11_StartTrade (117 instructions). Creates the card-trade object
 *  (+0x54) from the two trade windows (online) or two table slots (offline), aborts the trade when the
 *  offline slots do not match; then closes the windows and sets the shop state to 0x12. */
void port_TCShopTradeSequence_St11_StartTrade(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[31] = self;
    u32 a, b;          /* the two trade participants (r29 / r30) */
    u32 made;          /* the stored object (r0 at the store) */
    int started = 1;
    if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline, self) != 0) {
        const u32 w44 = g_u32(ctx, self + SHOPTRADE_WINDOW_FIRST);
        a = w44 ? guest_call(ctx, PSO3_Window_GetCurrentEntry, w44) : SHOPTRADE_NO_PLAYER;
        ctx->gpr[29] = a;
        const u32 w48 = g_u32(ctx, self + SHOPTRADE_WINDOW_SECOND);
        b = w48 ? guest_call(ctx, PSO3_Window_GetCurrentEntry, w48) : SHOPTRADE_NO_PLAYER;
        ctx->gpr[30] = b;
        const u32 p0 = guest_call(ctx, PSO3_Table_GetPointer4, 0);
        ctx->gpr[28] = p0;
        const u32 p1 = guest_call(ctx, PSO3_Table_GetPointer4, 1);
        ctx->gpr[27] = p1;
        guest_call(ctx, PSO3_Table_SetPointer, a, p0);
        guest_call(ctx, PSO3_Table_SetPointer, b, p1);
        guest_call(ctx, PSO3_Table_SetPointer2, a, 0);
        guest_call(ctx, PSO3_Table_SetPointer2, b, 1);
        made = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
        if (made)
            made = guest_call(ctx, PSO3_CardTrade_Construct, made, g_u32(ctx, G_OBJ_LAYER_UI_MAIN), self, a, b);
        g_w32(ctx, self + SHOPTRADE_TRADE, made);
    } else {
        b = guest_call(ctx, PSO3_Table_GetSlot2cB, 0);
        ctx->gpr[30] = b;
        a = guest_call(ctx, PSO3_Table_GetSlot2cB, 1);
        ctx->gpr[29] = a;
        const u32 key = g_u32(ctx, G_GAME_HUD_SEAT);
        if ((s32)b == (s32)key) {
            made = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
            if (made)
                made = guest_call(ctx, PSO3_CardTrade_Construct, made, g_u32(ctx, G_OBJ_LAYER_UI_MAIN), self, b, a);
            g_w32(ctx, self + SHOPTRADE_TRADE, made);
        } else if ((s32)a == (s32)key) {
            made = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2C);
            if (made)
                made = guest_call(ctx, PSO3_CardTrade_Construct, made, g_u32(ctx, G_OBJ_LAYER_UI_MAIN), self, a, b);
            g_w32(ctx, self + SHOPTRADE_TRADE, made);
        } else {
            guest_call(ctx, PSO3_TCShopTradeSequence_AbortTrade, self);
            started = 0;
        }
    }
    if (started) {
        u32 w = g_u32(ctx, self + SHOPTRADE_WINDOW_SECOND);
        if (w) {
            guest_call(ctx, PSO3_Window_Close, w);
            g_w32(ctx, self + SHOPTRADE_WINDOW_SECOND, 0);
        }
        w = g_u32(ctx, self + SHOPTRADE_WINDOW_FIRST);
        if (w) {
            guest_call(ctx, PSO3_Window_Close, w);
            g_w32(ctx, self + SHOPTRADE_WINDOW_FIRST, 0);
        }
        w = g_u32(ctx, self + TRADESEQ_WINDOW);
        if (w)
            guest_call(ctx, PSO3_Window_BeginClose, w);
        guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, 0x12);
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802987F4 PSO3_TCShopTradeSequence_St0F_PromptPorts (15 instructions). Syncs the controller ports / prompt
 *  (arg 1), then stores state 0x10 at self+0x20 (PSO3_TShopWindowBase_Set_20). */
void port_TCShopTradeSequence_St0F_PromptPorts(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCShopTradeSequence_SyncControllerPortsAndPrompt, self, 1);
    guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, 0x10);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802988D8 PSO3_TCShopTradeSequence_St0D_PickSecondPlayer (27 instructions). Shows the trade text, creates the player
 *  select menu (preselecting the current entry of the window at +0x44, or 4 when there is none), stores it at +0x48
 *  and moves the sequence to state 0xE. Arg: r3 = self. */
void port_TCShopTradeSequence_St0D_PickSecondPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCShopTradeSequence_ShowTextById, self, 0, 1);                          /* ShowTextById(self, 0, 1) */
    u32 selected;
    const u32 window = g_u32(ctx, self + SHOPTRADE_WINDOW_FIRST);
    if (window != 0) selected = guest_call(ctx, PSO3_Window_GetCurrentEntry, window);
    else selected = SHOPTRADE_NO_PLAYER;
    const u32 menu = guest_call(ctx, PSO3_TCShopTradeSequence_CreatePlayerSelectMenu, self, 0xE5, selected); /* CreatePlayerSelectMenu */
    g_w32(ctx, self + SHOPTRADE_WINDOW_SECOND, menu);
    guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, 0xE);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802989D4 PSO3_TCShopTradeSequence_St0B_PickFirstPlayer (21 instructions). Shows the "pick first player" text, creates the player-select menu (stored at +0x44) and sets state 0xC. */
void port_TCShopTradeSequence_St0B_PickFirstPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCShopTradeSequence_ShowTextById, self, 0, 1);
    const u32 menu = guest_call(ctx, PSO3_TCShopTradeSequence_CreatePlayerSelectMenu, self, 0xE4, SHOPTRADE_NO_PLAYER);
    g_w32(ctx, self + SHOPTRADE_WINDOW_FIRST, menu);
    guest_call(ctx, PSO3_TShopWindowBase_Set_20, self, 0xC);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029A608 PSO3_CardTrade_TimeoutCancel (35 instructions). Depending on the trade state byte (signed) at +0x1E: states
 *  0-1 send message 7 to the partner, fire text event 0x20 and tear the trade down; states 2-3 send the card-trade
 *  cancel packet (0xEE 0xD4) when a connection object (small data -0x59B0) exists and the scene is not online/offline
 *  checked true; state 4+ and negatives do nothing. Arg: r3 = self. Host effect: network send (CardTradeCancel,
 *  SendToPlayerOrLoopback). */
void port_CardTrade_TimeoutCancel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const s32 state = (s8)g_u8(ctx, self + TRADE_STATE);
    if (state >= 0 && state < 2) {
        guest_call(ctx, PSO3_Net_SendToPlayerOrLoopbackThunk, self, 7);                         /* SendToPlayerOrLoopbackThunk */
        const u32 event = guest_call(ctx, PSO3_CardTrade_FireEvent, 0x20);
        guest_call(ctx, PSO3_CardTrade_TeardownIfActive, self, event);                     /* TeardownIfActive */
    } else if (state >= 2 && state < 4) {
        if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline) == 0) {
            const u32 conn = g_u32(ctx, 0x80581F20u - 0x59B0u);
            ctx->gpr[3] = conn;
            if (conn != 0) guest_call(ctx, PSO3_Net_SndEE_D4_CardTradeCancel, conn);
        }
    } else {
        ctx->gpr[3] = self;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029A958 PSO3_CardTrade_TeardownIfActive (11 instructions). Tears down the card-trade session when the object's +0x28 session pointer is set. */
void port_CardTrade_TeardownIfActive(CPUState* ctx) {
    const u32 session = g_u32(ctx, ctx->gpr[3] + TRADE_SESSION);
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = session;
    if (session != 0) guest_call(ctx, PSO3_CardTrade_SessionTeardown, session);
    port_frame_leave(ctx, 0x10);
}

/** 8029ADC0 PSO3_CardTrade_Destruct (34 instructions). Destructor of the card-trade object: vtable, cancels the
 *  timeout, clears the global instance pointer (-0x4208(r13)) if it is this object, clears the UI layout flag when a
 *  scene is online/offline, runs the TObject destructor and frees when (s16)arg4 > 0. Returns self. */
void port_CardTrade_Destruct(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TTradeCard);   /* vtable: lis -0x7fb8; addi -0x824 */
        guest_call(ctx, PSO3_CardTrade_TimeoutCancel, self);
        const u32 slot = 0x80581F20u + (u32)(s32)-0x4208;
        if (g_u32(ctx, slot) == self) g_w32(ctx, slot, 0);
        if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline) != 0)
            guest_call(ctx, PSO3_UiLayout_SetFlag1, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029AE48 PSO3_CardTrade_Construct (85 instructions). Constructs the card-trade object (args: self, r4 = TObject parent, r5 = +0x28 field, r6 / r7 = the two trade players' data), creates the two TTradeCardPlayer windows (+0x20 / +0x24), and hides/shows them when both players share an owner. Returns self. */
void port_CardTrade_Construct(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[28] = self;
    ctx->gpr[31] = arg5;
    ctx->gpr[30] = arg6;
    ctx->gpr[29] = arg7;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TTradeCard);
    g_w32(ctx, self, g_u32(ctx, G_CARDTRADE_CLASS_PTR));
    if (g_u32(ctx, G_CARD_TRADE_INSTANCE) == 0) g_w32(ctx, G_CARD_TRADE_INSTANCE, self);
    if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline)) guest_call(ctx, PSO3_UiLayout_SetFlag1, 1);
    g_w8(ctx, self + TRADE_STATE, 0);
    g_w16(ctx, self + TRADE_FLAGS, 0);
    g_w32(ctx, self + TRADE_SESSION, arg5);
    g_w32(ctx, self + TRADE_PLAYER_A, 0);
    g_w32(ctx, self + TRADE_PLAYER_B, 0);
    u32 playerA = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x44);
    ctx->gpr[31] = playerA;
    if (playerA) { playerA = guest_call(ctx, PSO3_TTradeCardPlayer_Ctor, playerA, self, arg6); ctx->gpr[31] = playerA; }
    u32 playerB = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x44);
    ctx->gpr[30] = playerB;
    if (playerB) { playerB = guest_call(ctx, PSO3_TTradeCardPlayer_Ctor, playerB, self, arg7); ctx->gpr[30] = playerB; }
    if (playerA) {
        guest_call(ctx, PSO3_Object_Set30IfZero, playerA, playerB);
        guest_call(ctx, PSO3_TWindowTradeCtrl_Create, playerA);
    }
    if (playerB) {
        guest_call(ctx, PSO3_Object_Set30IfZero, playerB, playerA);
        if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline)) guest_call(ctx, PSO3_TWindowTradeCtrl_Create, playerB);
    }
    g_w32(ctx, self + TRADE_PLAYER_A, playerA);
    g_w32(ctx, self + TRADE_PLAYER_B, playerB);
    if (guest_call(ctx, PSO3_CardTrade_IsSameOwner, self)) {
        guest_call(ctx, PSO3_BattlePrepMenu_SetSubWindowVisible_Thunk, g_u32(ctx, self + TRADE_PLAYER_A), 1);
        guest_call(ctx, PSO3_BattlePrepMenu_SetSubWindowVisible_Thunk, g_u32(ctx, self + TRADE_PLAYER_B), 0);
    }
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8029BD80 PSO3_TCCRuleSelectMenu_RevertToLoaded (12 instructions). Copies the loaded rule values (+0x31C...) back over the current ones (+0x2E8...), one word per entry, entry count at +0x2E0. */
void port_TCCRuleSelectMenu_RevertToLoaded(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    s32 i = 0;
    u32 off = 0;
    ctx->gpr[6] = 0;
    ctx->gpr[4] = 0;
    while (i < g_s32(ctx, self + RULEMENU_ROWS)) {
        ctx->gpr[5] = self + off;
        ctx->gpr[0] = g_u32(ctx, self + off + RULEMENU_LOADED);
        g_w32(ctx, self + off + RULEMENU_OPTIONS, ctx->gpr[0]);
        i++;
        off += 4;
        ctx->gpr[6] = (u32)i;
        ctx->gpr[4] = off;
    }
    ctx->gpr[0] = g_u32(ctx, self + RULEMENU_ROWS);
}

/** 802A164C PSO3_BattleStats_FullInit (22 instructions). Initialises the card table, clears the battle-stats block,
 *  builds the opponent records, unscrambles, adds the card counts and date/time, scrambles again and clears the card
 *  table. Arg: r3 = stats block. */
void port_BattleStats_FullInit(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_CardTable_Init, self);
    guest_call(ctx, PSO3_BattleStats_Clear, self);
    guest_call(ctx, PSO3_BattleStats_InitOpponentRecords, self);                                /* InitOpponentRecords */
    guest_call(ctx, PSO3_BattleStats_Unscramble, self);                                /* Unscramble */
    guest_call(ctx, PSO3_CardCount_AddAndDateTime, self);                                /* CardCount_AddAndDateTime */
    guest_call(ctx, PSO3_BattleStats_Scramble, self);                                /* Scramble */
    guest_call(ctx, PSO3_CardTable_Clear);                                      /* PSO3_CardTable_Clear (r3 unused) */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802A261C PSO3_ByteSwap16At2And16Alt2 (29 instructions). Byte-swaps the 16-bit at +2, then for 10 rows x 2 columns the halfwords at +8+4*row+2*col and +0x30+4*row+2*col. */
void port_ByteSwap16At2And16Alt2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x30);
    ctx->gpr[25] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);
    u32 rowOff = 0;
    for (u32 row = 0; row < 10; row++, rowOff += 4) {
        u32 colOff = 0, base = self + rowOff, ptr = base;
        for (u32 col = 0; col < 2; col++, colOff += 2) {
            ptr = base + colOff;
            guest_call(ctx, PSO3_ByteSwap16InPlace, ptr + 8);
            guest_call(ctx, PSO3_ByteSwap16InPlace, ptr + 0x30);
        }
        ctx->gpr[29] = base;
        ctx->gpr[28] = ptr;
    }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* The helper of PSO3_Deck_BuildShuffledOrder: the entries (0x20 bytes each, 4 of them) whose test passes are collected as indices
 * at sp+0x18, then one random pick is made (Rand_ShuffledIndices(out, 1, count)); returns the chosen entry index, or -1
 * H137_G1_NONE (-1) when no entry qualified. */

/** 802A29D0 PSO3_TCCAdBattleResult_Team_BuildTeamPanels (85 instructions). Sorts the four players into the two teams
 *  (per team index t: count at +0xAC+4*t, entries {choice, player} at +0xD4+0x20*t+8*n; t is 1 for players whose
 *  GetPlayerTeam is 0, else 0) and creates one panel per entry (stored at +0x84+0x10*t+4*n, flag 0x10 set). A team
 *  whose count is not 1..3 gets panel state 6 and ends the whole function. Arg: r3 = self. */
void port_TCCAdBattleResult_Team_BuildTeamPanels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    (void)sp;
    ctx->gpr[31] = self;
    for (u32 slot = 0; slot < 4; slot++) {
        const s32 player = (s32)guest_call(ctx, PSO3_RuleMenu_FindPlayerById, slot);
        if (player < 0) continue;
        if (guest_call(ctx, PSO3_BattleResult_IsPlayerSlotFilled, (u32)player) == 0) continue;  /* IsPlayerSlotFilled */
        const u32 choice = guest_call(ctx, PSO3_RuleMenu_GetPlayerChoice, (u32)player);  /* RuleMenu_GetPlayerChoice */
        const u32 team = guest_call(ctx, PSO3_TCCAdBattleResult_Team_GetPlayerTeam, (u32)player);    /* Team_GetPlayerTeam */
        const u32 teamIdx = (team == 0) ? 1 : 0;                       /* cntlzw -> (r0 >> 3) & 4 and r0 & 0x20 */
        const u32 countAddr = self + BRES_PANEL_COUNT + 4 * teamIdx;
        const u32 count = g_u32(ctx, countAddr);
        const u32 entry = self + BRES_TEAM_ENTRY_STRIDE * teamIdx + (count << 3);
        g_w32(ctx, entry + BRES_TEAM_ENTRIES, choice);
        g_w32(ctx, entry + BRES_TEAM_ENTRIES + 4, (u32)player);
        g_w32(ctx, countAddr, g_u32(ctx, countAddr) + 1);
    }
    for (u32 team = 0; team < 2; team++) {
        const u32 count = g_u32(ctx, self + BRES_PANEL_COUNT + 4 * team);
        if ((s32)count <= 0 || (s32)count >= 4) {
            guest_call(ctx, PSO3_TCCAdBattleResult_Team_SetPanelState, self, team, 6);               /* Team_SetPanelState */
            break;
        }
        for (u32 n = 0; (s32)n < (s32)g_u32(ctx, self + BRES_PANEL_COUNT + 4 * team); n++) {
            const u32 entry = self + BRES_TEAM_ENTRY_STRIDE * team + 8 * n;
            const u32 choice = g_u32(ctx, entry + BRES_TEAM_ENTRIES);
            const u32 player = g_u32(ctx, entry + BRES_TEAM_ENTRIES + 4);
            const u32 panelAddr = self + BRES_PANEL_TEAM_STRIDE * team + BRES_PANELS + 4 * n;
            const u32 panel = guest_call(ctx, PSO3_TCCAdBattleResult_Team_CreatePlayerPanel, self, n, choice, player, team);   /* CreatePlayerPanel */
            g_w32(ctx, panelAddr, panel);
            const u32 stored = g_u32(ctx, panelAddr);
            ctx->gpr[3] = stored;
            if (stored != 0) guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, stored);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 802A2B24 PSO3_TCCAdBattleResult_Team_BuildRatingChangeLayer (144 instructions). self = r3, parent = r4, layout id =
 *  r5. Creates an AeLayer (0x10) and fills it for both teams: the rating-change text (record at self+0xB4 + team*0x10:
 *  +0 present, +4 number, +8/+0xC win/lose flags), digit/sign glyphs per character of the formatted number. Returns the
 *  layer, or 0 when parent is 0 or the create failed. Local text-pointer tables live at sp+8 and sp+0x2C. */
void port_TCCAdBattleResult_Team_BuildRatingChangeLayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], layoutId = ctx->gpr[5];
    u32 old[11];
    for (u32 k = 0; k < 11; k++) old[k] = ctx->gpr[21 + k];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    ctx->gpr[25] = self;
    const u32 result = h137_g4_build_rating(ctx, sp, self, parent, layoutId);
    for (u32 k = 0; k < 11; k++) ctx->gpr[21 + k] = old[k];
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0xA0);
}

/** 802A2D64 PSO3_TCCAdBattleResult_Team_BuildLayoutLarge (222 instructions). When the layout mode (+0x34) is 1: creates
 *  the three AE layers (+0x68/+0x6C/+0x70) and the rating-change layer (+0x74), builds the team panels and fills the
 *  text slots of the +0x70 layout (captions from text table 0x29, the member strings at +0x114.. and the heading
 *  0x77). Any other mode does nothing. Arg: r3 = self. */
void port_TCCAdBattleResult_Team_BuildLayoutLarge(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + BRES_LAYOUT_MODE) == 1) {
        u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + TEAM_PKG_LAYOUT), 0x49, 1);
        g_w32(ctx, self + BRES_LAYER_68, layer);
        layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + TEAM_PKG_LAYOUT), 0x4B, 1);
        g_w32(ctx, self + BRES_LAYOUT, layer);
        layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + TEAM_PKG_LAYOUT), 0x4E, 1);
        g_w32(ctx, self + BRES_STATS_LAYOUT, layer);
        layer = guest_call(ctx, PSO3_TCCAdBattleResult_Team_BuildRatingChangeLayer, self, g_u32(ctx, self + TEAM_PKG_LAYOUT), 0x14);    /* BuildRatingChangeLayer */
        g_w32(ctx, self + BRES_LAYER_RATING, layer);
        guest_call(ctx, PSO3_TCCAdBattleResult_Team_BuildTeamPanels, self);                            /* BuildTeamPanels */

        if (g_u32(ctx, self + BRES_STATS_LAYOUT) != 0) {
            u32 elem = h137_g2_elem(ctx, self);
            u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, 3);
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, elem, 0x56, text);            /* SetTextWrapped */
            elem = h137_g2_elem(ctx, self);
            text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, 4);
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, elem, 0x54, text);
            const u32 tableA = G_CCAD_RESULT_TEXT_IDS /* lis -0x7fbe; addi -0x12b0 */;
            const u32 tableB = 0x8041ECF8u /* lis -0x7fbe; addi -0x1308 */;
            const u32 tableC = 0x8041ED10u /* lis -0x7fbe; addi -0x12f0 */;
            for (u32 i = 0; i < 6; i++) {
                elem = h137_g2_elem(ctx, self);
                const u32 stringId = g_u32(ctx, tableA + 4 * i);
                text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, stringId);
                guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, elem, g_u32(ctx, tableB + 4 * i), text);
                elem = h137_g2_elem(ctx, self);
                text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, g_u32(ctx, tableA + 4 * i));
                guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, elem, g_u32(ctx, tableC + 4 * i), text);
            }
        }
        /* element id, string offset in self, kind: 0 boxed, 1 wrapped, 2 right aligned */
        static const struct { u16 id; u16 off; u8 kind; } fields[] = {
            { 0x5F, TEAM_LINE0_TEXT, 0 }, { 0x55, TEAM_PLAYTIME_STR, 1 }, { 0x53, TEAM_POINTS_STR, 1 }, { 0x67, RESULT_NAMES, 2 },
            { 0x66, 0x1A4, 2 }, { 0x64, 0x1CC, 1 }, { 0x5E, 0x1E0, 1 }, { 0x5D, 0x1F4, 1 },
            { 0x5C, 0x208, 1 }, { 0x5B, 0x21C, 1 }, { 0x63, 0x230, 2 }, { 0x62, 0x244, 2 },
            { 0x60, 0x26C, 1 }, { 0x5A, 0x280, 1 }, { 0x59, 0x294, 1 }, { 0x58, 0x2A8, 1 },
            { 0x57, 0x2BC, 1 },
        };
        for (unsigned f = 0; f < sizeof fields / sizeof fields[0]; f++) {
            const u32 elem = h137_g2_elem(ctx, self);
            const u32 fn = fields[f].kind == 0 ? PSO3_LayoutElem_SetTextBoxed_80224D64        /* SetTextBoxed */
                         : fields[f].kind == 1 ? PSO3_LayoutElem_SetTextWrapped        /* SetTextWrapped */
                                               : PSO3_LayoutElem_SetTextRightAligned;       /* SetTextRightAligned */
            guest_call(ctx, fn, elem, fields[f].id, self + fields[f].off);
        }
        const u32 elem = h137_g2_elem(ctx, self);
        const u32 heading = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, 0x16);
        guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, elem, 0x77, heading);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802A30DC PSO3_TCCAdBattleResult_Team_BuildLayoutIntro (206 instructions). When +0x34 is 0, creates the layer (+0x64) from +0x60 and, if that worked, fills its text elements (labels from text group 0x29, team stat strings at self+0x114...) and the draw-callback element. */
void port_TCCAdBattleResult_Team_BuildLayoutIntro(CPUState* ctx) {
    static const struct { u32 fn; u32 id; u32 off; } texts[] = {
        { PSO3_LayoutElem_SetTextBoxed_80224D64, 0xBA, TEAM_LINE0_TEXT }, { PSO3_LayoutElem_SetTextWrapped, 0xAD, TEAM_PLAYTIME_STR }, { PSO3_LayoutElem_SetTextWrapped, 0xAF, TEAM_POINTS_STR },
        { PSO3_LayoutElem_SetTextRightAligned, 0xA5, RESULT_NAMES }, { PSO3_LayoutElem_SetTextRightAligned, 0xA6, 0x1A4 }, { PSO3_LayoutElem_SetTextWrapped, 0xA7, 0x1CC },
        { PSO3_LayoutElem_SetTextWrapped, 0xBB, 0x1E0 }, { PSO3_LayoutElem_SetTextWrapped, 0xBC, 0x1F4 }, { PSO3_LayoutElem_SetTextWrapped, 0xBD, 0x208 },
        { PSO3_LayoutElem_SetTextWrapped, 0xBE, 0x21C }, { PSO3_LayoutElem_SetTextWrapped, 0xA9, 0x230 }, { PSO3_LayoutElem_SetTextWrapped, 0xAA, 0x244 },
        { PSO3_LayoutElem_SetTextWrapped, 0xAB, 0x26C }, { PSO3_LayoutElem_SetTextWrapped, 0xBF, 0x280 }, { PSO3_LayoutElem_SetTextWrapped, 0xC0, 0x294 },
        { PSO3_LayoutElem_SetTextWrapped, 0xC1, 0x2A8 }, { PSO3_LayoutElem_SetTextWrapped, 0xC2, 0x2BC },
    }; /* 0x80224D64 SetTextBoxed, 0x80224D38 SetTextRightAligned, 0x80224DBC SetTextWrapped */
    const u32 self = ctx->gpr[3];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30); (void)sp;
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + BRES_LAYOUT_MODE) == 0) {
        const u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + TEAM_PKG_LAYOUT), 0x91, 0x10);
        g_w32(ctx, self + BRES_LAYER_INTRO, layer);
        ctx->gpr[26] = g_u32(ctx, self + BRES_LAYER_INTRO);
        if (ctx->gpr[26] != 0) {
            ctx->gpr[26] += AELAYER_EMBEDDED;
            u32 str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, 3);
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, ctx->gpr[26], 0xAC, str);
            ctx->gpr[27] = h137_g3_elem(ctx, self);
            str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, 4);
            guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, ctx->gpr[27], 0xAE, str);
            ctx->gpr[27] = G_CCAD_RESULT_TEXT_IDS; /* lis -0x7fbe; addi -0x12b0 : text ids */
            ctx->gpr[28] = G_CCAD_RESULT_INTRO_ELEM_IDS_A; /* lis -0x7fbe; addi -0x1338 : element ids A */
            ctx->gpr[29] = G_CCAD_RESULT_INTRO_ELEM_IDS_B; /* lis -0x7fbe; addi -0x1320 : element ids B */
            ctx->gpr[25] = 0;
            ctx->gpr[30] = 0;
            do {
                ctx->gpr[26] = h137_g3_elem(ctx, self);
                str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, g_u32(ctx, ctx->gpr[27] + ctx->gpr[30]));
                guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, ctx->gpr[26], g_u32(ctx, ctx->gpr[28] + ctx->gpr[30]), str);
                ctx->gpr[26] = h137_g3_elem(ctx, self);
                str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, g_u32(ctx, ctx->gpr[27] + ctx->gpr[30]));
                guest_call(ctx, PSO3_LayoutElem_SetTextWrapped, ctx->gpr[26], g_u32(ctx, ctx->gpr[29] + ctx->gpr[30]), str);
                ctx->gpr[25]++;
                ctx->gpr[30] += 4;
            } while ((s32)ctx->gpr[25] < 6);
            for (unsigned k = 0; k < sizeof texts / sizeof texts[0]; k++)
                guest_call(ctx, texts[k].fn, h137_g3_elem(ctx, self), texts[k].id, self + texts[k].off);
            ctx->gpr[26] = h137_g3_elem(ctx, self);
            str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x29, 0x16);
            guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk8, ctx->gpr[26], 0xC9, str);
        }
    }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802A7810 PSO3_TCCAdBattleResult_Team_Create (18 instructions). Allocates 0x2F8 bytes and constructs the team
 *  result screen with parent = r3. Returns the object or 0. */
void port_TCCAdBattleResult_Team_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2F8);
    if (obj) obj = guest_call(ctx, PSO3_TCCAdBattleResult_Team_Ctor, obj, arg);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* ---- names for the functions below (object field offsets, stack slots, constants) ---- */
enum {
    /* Deck_BuildShuffledOrder: the 4 candidate entries (0x20 bytes each) */
    DECK_ENTRY_COUNT = 4,
    DECK_ENTRY_SIZE = 0x20,
    DECK_ENTRY_FLAG_4 = 4,           /* word: with +0 set and this clear an entry is a random-pick candidate */
    DECK_ENTRY_FLAG_8 = 8,           /* word: set for the entries the priority passes 1 and 4 want */
    DECK_ENTRY_SHARED = 0xC,         /* word: non-zero when the card is already shared */
    DECK_ENTRY_OBJECT = 0x10,        /* pointer to the other card object (its id is at DECK_CARD_ID) */
    DECK_ENTRY_TYPE = 0x14,          /* 0..3, see the function comment */
    DECK_ENTRY_PRIORITY = 0x18,      /* s32: the value the best entry is chosen by */
    DECK_CARD_ID = 6,                /* s16 card id in a card object */
    STK_SHUFFLE_ANY = 8,             /* shuffle result slot of the last (any entry) random pick */
    STK_SHUFFLE_TYPE3 = 0xC,         /* shuffle result slot of the type-3 random pick */
    STK_SHUFFLE_SET8 = 0x10,         /* shuffle result slot of the +8-set random pick */
    STK_SHUFFLE_TYPE0 = 0x14,        /* shuffle result slot of the type-0 random pick */

    /* character-select screens (TAdChrSelSingle / AdSelectMenu / TAdChrSelASlot / TCCAdMultiPlyChrSelect) */
    CHRSEL_STATE = 0x20,             /* s32 screen state */
    CHRSEL_SAVE_SLOT = 0x38,         /* u32 save slot being handled */
    CHRSEL_REQUEST_50 = 0x50,        /* nonzero: go on to state 0x15 (cleared on re-create) */
    CHRSEL_CURSOR_SLOT = 0x58,       /* u32 selected slot */
    CHRSEL_PLATES = 0x5C,         /* the TAdEnter object (flags at +0x4EC..+0x4FC) */
    CHRSEL_PREVIEW = 0x60,       /* character preview object */
    CHRSEL_PARENT = 0x68,        /* parent / slot object (Parent_GetState, GetOrCreate) */
    CHRSEL_BSLOT_OBJ = 0x6C,         /* B-slot object (its Get1C value is tested) */
    CHRSEL_OK_MENU = 0x80,           /* OK menu window */
    CHRSEL_WINDOW = 0x84,            /* menu window, closed with Window_Close */
    CHRSEL_SMALL_WINDOW = 0x8C,
    CHRSEL_YESNO = 0x98,
    CHRSEL_FILESELECT_OBJ = 0xA0,    /* the TCCAdAeMultiPlyFileSelect object */
    CHRSEL_OBJ_A4 = 0xA4,            /* card object / move-file object */
    CHRSEL_STATE_FILE_SELECT = 0xC,
    SINGLE_STATE_BACK = 0x1A,
    SINGLE_STATE_PREVIEW = 0x1D,
    SINGLE_STATE_VERTICAL_MENU = 0x22,
    SINGLE_STATE_OK_MENU = 0x23,
    ADSEL_STATE_RELEASED = 0xB,
    ADSEL_STATE_BACK_OUT = 0xC,
    ADSEL_STATE_BUTTONS = 0xE,
    SAVE_SLOT_COUNT = 4,
    SEAT_SIZE = 0x50,                /* entry size of G_BATTLE_SEAT_TABLE */
    SEAT_PAD_STATE = 0x20,           /* pad state inside a seat entry */
    SE_CHRSEL_CANCEL = 0x51426,      /* sound effect id: cancel / back */
    STK_DIVMOD_ROW = 0xC,            /* DivMod4 outputs: quotient (row) and remainder (column) */
    STK_DIVMOD_COL = 8,

    /* TFileBrowserList */
    FBL_VIEW = 0x10,                 /* the scroll-list view object (its +0x28 is the scroll list) */
    FBL_VIEW_SCROLL_LIST = 0x28,     /* in the view object: the scroll list */
    FBL_VALUE_B = 0x24,              /* cached last-entry value B */
    FBL_VALUE_A = 0x28,              /* cached last-entry value A */
    FBL_ENTRIES = 0x88,              /* embedded list of folder entries */
    STK_CONV_RAND = 8,               /* int->double conversion temporaries: random number, count, fctiwz result */
    STK_CONV_COUNT = 0x10,
    STK_FCTIW_RESULT = 0x18,
    INT_SIGN_FLIP = 0x80000000u,
    F64_INT_EXPONENT = 0x43300000u,  /* high word of a double 2^52 (int->double trick) */
    POOL_F32_RAND_SCALE = 0x3750,    /* r2-0x3750: f32 1/32768 scale of the random number */
    POOL_F32_196 = 0x3910,           /* r2-0x3910: f32 196.0 passed to Popup_CreateYesNo0 */

    /* table with two slot words */
    TABLE_SLOTS = 0x70,
    TABLE_SLOT_COUNT = 2,

    /* player record summary buffer (Buffer_AllocCopy) */
    PLAYERBUF_SRC = 0x5C,            /* array of player records */
    PLAYERBUF_OUT = 0x60,            /* allocated summary buffer */
    PLAYERBUF_FREED = 0x64,
    PLAYERBUF_COUNT = 0x68,
    PSUM_SIZE = 0x220,               /* one summary entry */
    PSUM_HEADER_SIZE = 0x10,
    PREC_SIZE = 0x5A18,              /* one player record */

    /* TEff2DScreen */
    EFF2D_KIND = 0x1C,
    EFF2D_FIELD_20 = 0x20,
    EFF2D_ARG = 0x24,
    EFF2D_OBJECT_SIZE = 0x28,

    /* TCardPsoText2 */
    PSOTEXT_BUFFER_A = 0x1C,
    PSOTEXT_BUFFER_B = 0x20,
    PSOTEXT_FIELD_24 = 0x24,
    PSOTEXT_FIELD_28 = 0x28,
    PSOTEXT_ADXF = 0x30,             /* ADXF stream handle */
};
#define POPUP_STYLE_YESNO_A G_POPUP_STYLE_YESNO_A     /* popup style records (f32 225.0, 132.0, ...) */
#define POPUP_STYLE_YESNO_B G_POPUP_STYLE_YESNO_B
#define POPUP_MENU_OK G_POPUP_MENU_OK
#define POPUP_MENU_VERTICAL G_POPUP_MENU_VERTICAL
#define ADSEL_PLAYER_BUTTONS G_ADSEL_PLAYER_BUTTONS    /* 4 player button records of 8 bytes */
#define F64_INT_BIAS_ADDR G_CVT_BIAS_F64_DA0       /* f64 2^52 + 2^31 (4330000080000000) */

/** 802AC124 PSO3_Deck_BuildShuffledOrder (301 instructions). Picks which of the 4 entries (r5, 0x20 bytes each) is used next, by priority:
 * highest +0x18 value among type-3 entries with +0/+4/+8 set; else among type 1/2 entries with +0/+4 set and +8 clear; else (if an entry
 * with +0/+4 set and type 0 exists) the best unshared one (+0xC and +0x14 clear, its +0x10 object's id differs from the card id at
 * r4+6), else a random entry with +0 set and +4 clear; else (if a type 1/2 entry with all three set exists) a random one with +0 set,
 * +4 clear, +8 set; else (type-3 entry with +8 clear) the same random list; else any entry with +0 set and +4 clear; returns -1 when none. */
void port_Deck_BuildShuffledOrder(CPUState* ctx) {
    const u32 card = ctx->gpr[4], entries = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[28] = card;
    ctx->gpr[29] = entries;
    s32 bestVal = -1;                               /* r30 */
    u32 best = 0xFFFFFFFFu;                         /* r31 */
    ctx->gpr[31] = best;
    ctx->gpr[30] = (u32)bestVal;
    guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, (u32)(s32)(s16)g_u32(ctx, card + DECK_CARD_ID));
    u32 result = H137_G1_NONE;
    int done = 0;

    /* pass 1: type-3 entries with +0, +4, +8 set */
    for (u32 i = 0; i < DECK_ENTRY_COUNT; i++) {
        const u32 e = entries + i * DECK_ENTRY_SIZE;
        if (g_u32(ctx, e) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_4) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_8) != 0 && g_u32(ctx, e + DECK_ENTRY_TYPE) == 3 && g_s32(ctx, e + DECK_ENTRY_PRIORITY) > bestVal) {
            bestVal = g_s32(ctx, e + DECK_ENTRY_PRIORITY);
            best = (u32)(s32)(s16)i;
        }
    }
    if ((s16)best != -1) { result = best; done = 1; }

    /* 2: type-1/2 entries with +0, +4 set and +8 clear */
    if (!done) {
        for (u32 i = 0; i < DECK_ENTRY_COUNT; i++) {
            const u32 e = entries + i * DECK_ENTRY_SIZE;
            if (g_u32(ctx, e) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_4) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_8) == 0 &&
                (g_u32(ctx, e + DECK_ENTRY_TYPE) == 1 || g_u32(ctx, e + DECK_ENTRY_TYPE) == 2) && g_s32(ctx, e + DECK_ENTRY_PRIORITY) > bestVal) {
                bestVal = g_s32(ctx, e + DECK_ENTRY_PRIORITY);
                best = (u32)(s32)(s16)i;
            }
        }
        if ((s16)best != -1) { result = best; done = 1; }
    }

    if (!done) {
        /* 3: any type-0 entry with +0 and +4 set? */
        int hasType0 = 0;
        for (u32 i = 0; i < DECK_ENTRY_COUNT; i++) {
            const u32 e = entries + i * DECK_ENTRY_SIZE;
            if (g_u32(ctx, e) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_4) != 0 && g_u32(ctx, e + DECK_ENTRY_TYPE) == 0) { hasType0 = 1; break; }
        }
        if (hasType0) {
            for (u32 i = 0; i < DECK_ENTRY_COUNT; i++) {
                const u32 e = entries + i * DECK_ENTRY_SIZE;
                if (g_u32(ctx, e) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_4) != 0 && g_u32(ctx, e + DECK_ENTRY_SHARED) == 0 && g_u32(ctx, e + DECK_ENTRY_TYPE) == 0) {
                    const u32 other = g_u32(ctx, e + DECK_ENTRY_OBJECT);
                    if (g_s16(ctx, other + DECK_CARD_ID) != g_s16(ctx, card + DECK_CARD_ID) && g_s32(ctx, e + DECK_ENTRY_PRIORITY) > bestVal) {
                        bestVal = g_s32(ctx, e + DECK_ENTRY_PRIORITY);
                        best = (u32)(s32)(s16)i;
                    }
                }
            }
            if ((s16)best != -1) { result = best; done = 1; }
            else {
                /* random pick among entries with +0 set and +4 clear (shuffle result at sp+0x14) */
                const u32 r = h137_g1_pick(ctx, entries, sp, STK_SHUFFLE_TYPE0, 0);
                if (r != H137_G1_NONE) { result = r; done = 1; }
            }
        }
    }

    if (!done) {
        /* 4: any entry with +0, +4, +8 set and type 1/2? -> random among +0 set, +4 clear, +8 set (shuffle at sp+0x10) */
        int has = 0;
        for (u32 i = 0; i < DECK_ENTRY_COUNT; i++) {
            const u32 e = entries + i * DECK_ENTRY_SIZE;
            if (g_u32(ctx, e) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_4) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_8) != 0 &&
                (g_u32(ctx, e + DECK_ENTRY_TYPE) == 1 || g_u32(ctx, e + DECK_ENTRY_TYPE) == 2)) { has = 1; break; }
        }
        if (has) {
            const u32 r = h137_g1_pick(ctx, entries, sp, STK_SHUFFLE_SET8, 1);
            if (r != H137_G1_NONE) { result = r; done = 1; }
        }
    }

    if (!done) {
        /* 5: type-3 entry with +0, +4 set and +8 clear? -> same random list (shuffle at sp+0xC) */
        int has = 0;
        for (u32 i = 0; i < DECK_ENTRY_COUNT; i++) {
            const u32 e = entries + i * DECK_ENTRY_SIZE;
            if (g_u32(ctx, e) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_4) != 0 && g_u32(ctx, e + DECK_ENTRY_FLAG_8) == 0 && g_u32(ctx, e + DECK_ENTRY_TYPE) == 3) { has = 1; break; }
        }
        if (has) {
            const u32 r = h137_g1_pick(ctx, entries, sp, STK_SHUFFLE_TYPE3, 1);
            if (r != H137_G1_NONE) { result = r; done = 1; }
        }
    }

    if (!done) {
        /* 6: any entry with +0 set and +4 clear (shuffle at sp+8), else -1 */
        const u32 r = h137_g1_pick(ctx, entries, sp, STK_SHUFFLE_ANY, 0);
        result = r;                                 /* H137_G1_NONE (-1) when nothing qualified */
    }

    ctx->gpr[3] = result;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 802ACB20 PSO3_Popup_CreateYesNoB2 (26 instructions). Creates a Yes/No message window (r3 passed through, type 4),
 *  gives it text string (0x17, 9) with the popup style at 0x8041F588 and the float at -0x3910(r2), and sets the menu
 *  cursor to 1. Returns the window. */
void port_Popup_CreateYesNoB2(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 win = guest_call(ctx, PSO3_TWindowMessageYesNo_Create, arg, 4);
    ctx->gpr[31] = win;
    const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x17, 9);
    ctx->fpr[1] = ctx->ps1[1] = g_f32(ctx, GUEST_R2 - POOL_F32_196);
    guest_call(ctx, PSO3_Popup_CreateYesNo0, win, text, POPUP_STYLE_YESNO_B /* lis -0x7fbe; addi -0xa78 */);
    guest_call(ctx, PSO3_TWindowSub_SetMenuCursor, win, 1);
    ctx->gpr[3] = win;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Marks the objects at self+0x68 and self+0xA4 for deletion and clears the slots; returns the old value of +0xA4
 * (the original's r3 on exit). */

/** 802ACB88 PSO3_Popup_CreateYesNoA2 (26 instructions). Creates a yes/no message window (type 4) with text
 *  string 0x17/8 and a fixed handler, puts the cursor on item 1; returns the window. */
void port_Popup_CreateYesNoA2(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 win = guest_call(ctx, PSO3_TWindowMessageYesNo_Create, arg, 4);
    ctx->gpr[31] = win;
    const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x17, 8);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - POOL_F32_196));
    guest_call(ctx, PSO3_Popup_CreateYesNo0, win, text, POPUP_STYLE_YESNO_A /* lis -0x7fbe; addi -0xa80 */);
    guest_call(ctx, PSO3_TWindowSub_SetMenuCursor, win, 1);
    ctx->gpr[3] = win;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802ACFE8 PSO3_Scene_SetSubMode0B_Thunk (8 instructions). Calls PSO3_Scene_SetSubMode0B. */
void port_Scene_SetSubMode0B_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Scene_SetSubMode0B);
    port_frame_leave(ctx, 0x10);
}

/** 802AD2F0 PSO3_TAdChrSelSingle_HandleInputB (106 instructions). Character-select "B" screen input: B press
 *  goes back (state 0x1A), a short preview goes to state 0x1D, otherwise looks for a valid save slot (0..3) and
 *  opens the OK menu (state 0x23), or builds the vertical menu (state 0x22). */
void port_TAdChrSelSingle_HandleInputB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    u32 w = g_u32(ctx, self + CHRSEL_YESNO);
    if (w) {
        guest_call(ctx, PSO3_UIObject_DeleteWrap, w);
        g_w32(ctx, self + CHRSEL_YESNO, 0);
    }
    const u32 pad = guest_call(ctx, PSO3_TObjCMName_ReturnZeroB);
    /* lis -0x7fb6; addi 0x2ac8 = 0x804A2AC8, + pad*0x50 + 0x20 */
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_BATTLE_SEAT_TABLE + pad * SEAT_SIZE + SEAT_PAD_STATE, 2) != 0) {
        guest_call(ctx, PSO3_SE_Play_80130608, SE_CHRSEL_CANCEL, 0, 0, 0);   /* PSO3_SE_Play (host: sound) */
        ctx->gpr[3] = 0x1B;
        g_w32(ctx, self + 0x28, 0x1B);
        g_w32(ctx, self + CHRSEL_STATE, SINGLE_STATE_BACK);
    } else {
        const u32 v = guest_call(ctx, PSO3_Get1C_801a56a4, g_u32(ctx, self + CHRSEL_BSLOT_OBJ));
        if ((s32)v < 0x14) {
            const u32 st = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT));   /* ..._Parent_GetState */
            if ((s32)st < 0xE)
                g_w32(ctx, self + CHRSEL_CURSOR_SLOT, 0);
            g_w32(ctx, self + CHRSEL_STATE, SINGLE_STATE_PREVIEW);
        } else {
            u32 slot = 0;
            int found = 0;
            for (;;) {
                ctx->gpr[30] = slot;
                if (guest_call(ctx, PSO3_ItemRec_TransferIfSlotsValid, slot, g_u32(ctx, self + CHRSEL_SAVE_SLOT)) != 0) {
                    found = 1;
                    break;
                }
                slot++;
                if (slot >= SAVE_SLOT_COUNT) break;
            }
            if (found) {
                w = g_u32(ctx, self + CHRSEL_WINDOW);
                if (w) {
                    guest_call(ctx, PSO3_Window_Close, w);
                    g_w32(ctx, self + CHRSEL_WINDOW, 0);
                }
                w = g_u32(ctx, self + CHRSEL_OBJ_A4);
                if (w)
                    guest_call(ctx, PSO3_CardObj_PlaceAeWithParticles, w, g_u32(ctx, self + CHRSEL_SAVE_SLOT) - 4, slot + 4);
                g_w8(ctx, G_MPCS_ACTIVE_FLAG, 1);
                guest_call(ctx, PSO3_SaveSlot_SelectAndCopy, g_u32(ctx, self + CHRSEL_SAVE_SLOT));
                guest_call(ctx, PSO3_Object_Set110AndNotify, g_u32(ctx, self + CHRSEL_PREVIEW), slot);
                const u32 menu = guest_call(ctx, PSO3_AuctionUi_CreateOkMenu, self, POPUP_MENU_OK /* lis -0x7fbe; addi -0xaa0 */);
                g_w32(ctx, self + CHRSEL_OK_MENU, menu);
                guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 1);   /* ..._Preview_SetMode */
                guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_SetState, g_u32(ctx, self + CHRSEL_PARENT), 0x11);   /* ..._Parent_SetState */
                g_w32(ctx, self + CHRSEL_STATE, SINGLE_STATE_OK_MENU);
            } else {
                guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 1);
                if (g_u32(ctx, self + CHRSEL_WINDOW) == 0) {
                    const u32 menu = guest_call(ctx, PSO3_TWindow_BuildVerticalMenu, self, POPUP_MENU_VERTICAL /* lis -0x7fbe; addi -0xa98 */);
                    g_w32(ctx, self + CHRSEL_WINDOW, menu);
                }
                g_w32(ctx, self + CHRSEL_STATE, SINGLE_STATE_VERTICAL_MENU);
            }
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AEAA8 PSO3_AdSelectMenu_HandleAddPlayerAlt (97 instructions). Handles the "add player" screen: pad 0x804A2AE8
 *  button 2 pressed -> cancel sound, release the two sub-windows, state (self+0x20) 0xB. Otherwise, when the 1C
 *  value of self+0x6C is <= 1: cancel sound; if the parent's state is 1, reset the character-select slots and release
 *  everything (state 0xB), else state 0xC. Otherwise adds four player buttons (state 0xE). Plays a sound. */
void port_AdSelectMenu_HandleAddPlayerAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */, 2)) {
        guest_call(ctx, PSO3_SE_Play_80130608, SE_CHRSEL_CANCEL, 0, 0, 0);
        h137_g4_release_slots(ctx, self);
        g_w32(ctx, self + CHRSEL_STATE, ADSEL_STATE_RELEASED);
    } else if ((s32)guest_call(ctx, PSO3_Get1C_801a56a4, g_u32(ctx, self + CHRSEL_BSLOT_OBJ)) <= 1) {
        guest_call(ctx, PSO3_SE_Play_80130608, SE_CHRSEL_CANCEL, 0, 0, 0);
        const u32 state = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT));    /* ..._Parent_GetState */
        if (state == 1) {
            guest_call(ctx, PSO3_ChrSelPlate_ResetSlots);
            guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);
            h137_g4_release_slots(ctx, self);
            g_w32(ctx, self + CHRSEL_STATE, ADSEL_STATE_RELEASED);
        } else {
            g_w32(ctx, self + CHRSEL_STATE, ADSEL_STATE_BACK_OUT);
        }
    } else {
        for (u32 i = 0; i < 4; i++)
            guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + CHRSEL_PLATES), ADSEL_PLAYER_BUTTONS /* lis -0x7fbe; addi -0xb20 */ + i * 8, 2);
        g_w32(ctx, self + CHRSEL_STATE, ADSEL_STATE_BUTTONS);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AEEA0 PSO3_TAdChrSelASlot_RequestCreate (74 instructions). Resets the char-select A screen: releases the
 *  card object and slot table entries, deletes the sub-objects/windows, creates the slot object and the file-select
 *  object, and sets state 0. */
void port_TAdChrSelASlot_RequestCreate(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    u32 w = g_u32(ctx, self + CHRSEL_OBJ_A4);
    if (w)
        guest_call(ctx, PSO3_CardObjFlags_Set80_Thunk, w);
    g_w8(ctx, G_MPCS_ACTIVE_FLAG, 0);
    if ((s32)guest_call(ctx, PSO3_Pad_CountAssigned) > 0) {
        const u32 v = guest_call(ctx, PSO3_Table4_GetValidValue);
        const u32 c = guest_call(ctx, PSO3_Table80466b38_GetClamped, v);
        const u32 used = guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk3, c);
        if (!(used != 0 && (s32)g_u32(ctx, self + 0x54) != 0)) {
            const u32 v2 = guest_call(ctx, PSO3_Table4_GetValidValue);
            guest_call(ctx, PSO3_TableScale_DivMod4, v2, sp + STK_DIVMOD_ROW, sp + STK_DIVMOD_COL);
            guest_call(ctx, PSO3_MultiPlyChrSelect_ReleaseSlot_Thunk2);
            guest_call(ctx, PSO3_Object_Set4ec, g_u32(ctx, self + CHRSEL_PLATES), g_u32(ctx, sp + STK_DIVMOD_ROW));
            guest_call(ctx, PSO3_Table4ac_Set2D, g_u32(ctx, self + CHRSEL_PLATES), g_u32(ctx, sp + STK_DIVMOD_COL));
        }
    }
    w = g_u32(ctx, self + CHRSEL_BSLOT_OBJ);
    if (w) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, w);
        g_w32(ctx, self + CHRSEL_BSLOT_OBJ, 0);
    }
    w = g_u32(ctx, self + CHRSEL_WINDOW);
    if (w) {
        guest_call(ctx, PSO3_Window_Close, w);
        g_w32(ctx, self + CHRSEL_WINDOW, 0);
    }
    w = g_u32(ctx, self + CHRSEL_SMALL_WINDOW);
    if (w) {
        guest_call(ctx, PSO3_UIObject_DeleteWrap, w);
        g_w32(ctx, self + CHRSEL_SMALL_WINDOW, 0);
    }
    g_w32(ctx, self + CHRSEL_REQUEST_50, 0);
    g_w32(ctx, self + CHRSEL_PARENT, guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreate, self, 1));
    g_w32(ctx, self + CHRSEL_FILESELECT_OBJ, guest_call(ctx, PSO3_TCCAdAeMultiPlyFileSelect_Create, self));
    guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_RequestStateOne, g_u32(ctx, self + CHRSEL_FILESELECT_OBJ));   /* ..._RequestStateOne */
    guest_call(ctx, PSO3_Global_Set4d6c, g_u32(ctx, self + CHRSEL_PLATES), 0);
    guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + CHRSEL_PLATES));
    g_w32(ctx, self + CHRSEL_STATE, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802AEFC8 PSO3_TCCAdMultiPlyChrSelect_EnterFileSelect (32 instructions). Switches the multiplayer char select
 *  to the file-select stage: creates the slot, B-slot and move-file objects and sets state 0xC; returns 0. */
void port_TCCAdMultiPlyChrSelect_EnterFileSelect(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Global_Set4d6c, g_u32(ctx, self + CHRSEL_PLATES), 1);
    guest_call(ctx, PSO3_TCCAdObjChrPlayer_SetPoseByMode_Thunk, g_u32(ctx, self + CHRSEL_PREVIEW), 1);   /* ..._SetPoseByMode_Thunk */
    g_w32(ctx, self + CHRSEL_PARENT, guest_call(ctx, PSO3_TAdChrSelASlot_GetOrCreate, self, 2));
    g_w32(ctx, self + CHRSEL_BSLOT_OBJ, guest_call(ctx, PSO3_TAdChrSelBSlotGC_Create, self));
    g_w32(ctx, self + CHRSEL_OBJ_A4, guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_Create, self));
    guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_SetSubMenuStateOne, g_u32(ctx, self + CHRSEL_OBJ_A4));   /* ..._SetSubMenuStateOne */
    ctx->gpr[3] = 0;
    g_w8(ctx, G_MPCS_ACTIVE_FLAG, 0);
    g_w32(ctx, self + CHRSEL_STATE, CHRSEL_STATE_FILE_SELECT);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AF0D0 PSO3_TCCAdMultiPlyChrSelect_EnterFileSelectIfFlag (21 instructions). Sets the +0x5C sub-object's fields (+0x4EC=2, +0x4F4=2, +0x4F0=2, +0x4FC=1) and enters the file select. */
void port_TCCAdMultiPlyChrSelect_EnterFileSelectIfFlag(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_Set4ec, g_u32(ctx, self + CHRSEL_PLATES), 2);
    guest_call(ctx, PSO3_Object_Set4f0, g_u32(ctx, self + CHRSEL_PLATES), 2, 2);
    guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, g_u32(ctx, self + CHRSEL_PLATES));
    guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_EnterFileSelect, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BAC64 PSO3_TFileBrowserList_PickRandomEntry (43 instructions). Picks a random folder index among the
 *  entry count of list entry 1 and moves the cursor there (SetFolderAndCursor); returns 1, or 0 when empty. */
void port_TFileBrowserList_PickRandomEntry(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self;
    const u32 entry = guest_call(ctx, PSO3_List_GetEntry, self + FBL_ENTRIES, 1);
    const u32 count = guest_call(ctx, PSO3_Object_Get4, entry);
    ctx->gpr[31] = count;
    if ((s32)count <= 0) {
        ctx->gpr[3] = 0;
    } else {
        /* rand * (1/32768) * count -> fctiwz: random folder index in 0..count-1 (int->double via the 2^52 trick) */
        const u32 rnd = guest_call(ctx, SDK_rand);
        const u32 bias_addr = F64_INT_BIAS_ADDR;   /* lis -0x7fbe; addi 0xda0 */
        g_w32(ctx, sp + STK_CONV_RAND + 4, rnd ^ INT_SIGN_FLIP);
        g_w32(ctx, sp + STK_CONV_RAND, F64_INT_EXPONENT);
        g_w32(ctx, sp + STK_CONV_COUNT + 4, count ^ INT_SIGN_FLIP);
        g_w32(ctx, sp + STK_CONV_COUNT, F64_INT_EXPONENT);
        const double bias = read_f64(ctx, bias_addr);
        const double f2 = (float)(read_f64(ctx, sp + STK_CONV_RAND) - bias);
        const double f1 = (float)((double)g_f32(ctx, GUEST_R2 - POOL_F32_RAND_SCALE) * f2);
        const double f0 = (float)((double)(float)(read_f64(ctx, sp + STK_CONV_COUNT) - bias) * f1);
        set_fpr(ctx, 3, bias);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 1, f1);
        u64 r = 0;
        if (!ppc_fctiw(ctx, f0, true, &r)) r = 0; /* CHECK: float conversion refusal not mirrored (invalid -> fctiwz saturate) */
        { union { u64 u; double d; } x = { r }; ctx->fpr[0] = ctx->ps1[0] = x.d; }
        g_w32(ctx, sp + STK_FCTIW_RESULT, (u32)(r >> 32));
        g_w32(ctx, sp + STK_FCTIW_RESULT + 4, (u32)r);
        guest_call(ctx, PSO3_TFileBrowserList_SetFolderAndCursor, self, 1, g_u32(ctx, sp + STK_FCTIW_RESULT + 4));
        ctx->gpr[3] = 1;
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802BB0A4 PSO3_TFileBrowserList_SetFolderAndCursor (38 instructions). If the (folder r4, cursor r5) pair differs from the list's current last entry / Get2c value, rebuilds the 0x88 list with the folder, caches its entry values at +0x28/+0x24, clamps the cursor and resets the scroll list. */
void port_TFileBrowserList_SetFolderAndCursor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], folder = ctx->gpr[4], cursor = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self; ctx->gpr[29] = folder; ctx->gpr[30] = cursor;
    const u32 cur = guest_call(ctx, PSO3_Object_Get2c, self);
    ctx->gpr[31] = cur;
    const u32 last = guest_call(ctx, PSO3_List_GetLast28, self + FBL_ENTRIES);
    if (!((s32)folder == (s32)last && (s32)cursor == (s32)cur)) {
        guest_call(ctx, PSO3_Object_Clear50B, self + FBL_ENTRIES);
        guest_call(ctx, PSO3_List_AppendEntry5, self + FBL_ENTRIES, folder, 0);
        g_w32(ctx, self + FBL_VALUE_A, guest_call(ctx, PSO3_List_GetLastEntryValueA, self + FBL_ENTRIES));   /* GetLastEntryValueA */
        g_w32(ctx, self + FBL_VALUE_B, guest_call(ctx, PSO3_List_GetLastEntryValueB, self + FBL_ENTRIES));   /* GetLastEntryValueB */
        guest_call(ctx, PSO3_TFileBrowserList_SetCursorClamped, self, cursor);
        guest_call(ctx, PSO3_ScrollList_ResetCursorAndLayout, g_u32(ctx, g_u32(ctx, self + FBL_VIEW) + FBL_VIEW_SCROLL_LIST));
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802BC18C PSO3_Table_Get70SlotOrAny (21 instructions). Leaf. For idx 0 or 1 returns the word at self+0x70+4*idx;
 *  for any other idx returns 1 when either of the two words is nonzero, else 0. Args: r3 = self, r4 = idx. */
void port_Table_Get70SlotOrAny(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 idx = (s32)ctx->gpr[4];
    if (idx >= 0 && idx < TABLE_SLOT_COUNT) {
        ctx->gpr[3] = g_u32(ctx, self + TABLE_SLOTS + 4 * (u32)idx);
        return;
    }
    for (u32 i = 0; i < TABLE_SLOT_COUNT; i++) {
        if (g_u32(ctx, self + TABLE_SLOTS + 4 * i) != 0) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}

/** 802BC348 PSO3_Buffer_AllocCopy (72 instructions). When self+0x5C (source array of 0x5A18-byte player records) is
 *  set, allocates (count * 0x220 + 0x10) bytes (count = self+0x68), stores it at self+0x60 with a 16-byte header
 *  {count, 0, 0, 0}, and copies a 0x220-byte summary of every record into it. Returns the last memmove destination
 *  (self when nothing to copy at +0x5C, the count when count <= 0). */
void port_Buffer_AllocCopy(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[28] = self;
    if (g_u32(ctx, self + PLAYERBUF_SRC) == 0) {
        ctx->gpr[3] = self;
    } else {
        /* allocate header + one summary entry per player record */
        const u32 count = g_u32(ctx, self + PLAYERBUF_COUNT);
        const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, count * PSUM_SIZE + PSUM_HEADER_SIZE);
        g_w32(ctx, self + PLAYERBUF_OUT, buf);
        const u32 header = g_u32(ctx, self + PLAYERBUF_OUT);
        u32 entry = header + PSUM_HEADER_SIZE;
        u32 ret = g_u32(ctx, self + PLAYERBUF_COUNT);
        g_w32(ctx, header, ret);
        g_w32(ctx, header + 4, 0);
        g_w32(ctx, header + 8, 0);
        g_w32(ctx, header + 0xC, 0);
        /* copy a summary of each record into its entry */
        u32 rec = g_u32(ctx, self + PLAYERBUF_SRC);
        for (s32 i = 0; i < (s32)g_u32(ctx, self + PLAYERBUF_COUNT); i++) {
            guest_call(ctx, SDK_memset, entry, 0, PSUM_SIZE);
            g_w16(ctx, entry + 0, (u32)g_s16(ctx, rec + 0x1FE4));
            g_w16(ctx, entry + 2, (u32)g_s16(ctx, rec + 0x1FE6));
            g_w16(ctx, entry + 4, (u32)g_s8(ctx, rec + 0xA));
            g_w16(ctx, entry + 6, g_u32(ctx, rec + 4));
            g_w32(ctx, entry + 8, rec + 0x1DF0);
            g_w32(ctx, entry + 0xC, rec + 0x1E04);
            g_w32(ctx, entry + 0x10, rec + 0x1E18);
            g_w32(ctx, entry + 0x14, rec + 0x1E54);
            g_w16(ctx, entry + 0x18, (u32)g_s8(ctx, rec + 8));
            g_w16(ctx, entry + 0x1A, (u32)g_s8(ctx, rec + 9));
            g_w8(ctx, entry + 0x21C, g_u8(ctx, rec + 0x59DC));
            guest_call(ctx, SDK_memmove, entry + 0x1C, rec + 0xC, 0x100);
            ret = entry + 0x11C;
            guest_call(ctx, SDK_memmove, ret, rec + 0x1C68, 0x100);
            entry += PSUM_SIZE;
            rec += PREC_SIZE;
        }
        ctx->gpr[3] = ret;
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802BC468 PSO3_SysFreeIfNotNullViaThunkAlt (13 instructions). Runs the free-buffers routine, then sets the flag
 *  at +0x64 to 1. Arg: r3 = self. */
void port_SysFreeIfNotNullViaThunkAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SysFreeIfNotNullViaThunk, self);
    g_w32(ctx, self + PLAYERBUF_FREED, 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C72E8 PSO3_TEff2DScreen_Dtor (22 instructions). Destructor: when self is non-null sets the vtable
 *  (0x80480E98), runs the TObject destructor, and frees the memory if the delete flag (arg4, signed 16-bit) > 0.
 *  Returns self. */
void port_TEff2DScreen_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEff2DScreen);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0)
            guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C7340 PSO3_TEff2DScreen_Ctor (23 instructions). self = r3, r5 -> +0x1C, r6 -> +0x24. Runs the TObject
 *  constructor, sets the vtable (0x80480E98), the small-data word -0x69D0(r13) at +0 and clears +0x20. Returns self. */
void port_TEff2DScreen_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], kind = ctx->gpr[5], arg = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = self;
    ctx->gpr[30] = kind;
    ctx->gpr[31] = arg;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TEff2DScreen);                       /* vtable: lis -0x7fb8; addi 0xe98 */
    g_w32(ctx, self, g_u32(ctx, 0x80581F20u + (u32)(s32)-0x69D0));
    g_w32(ctx, self + EFF2D_KIND, kind);
    g_w32(ctx, self + EFF2D_FIELD_20, 0);
    g_w32(ctx, self + EFF2D_ARG, arg);
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802C739C PSO3_TEff2DScreen_New (33 instructions). Factory: kind 0 or 1 selects a small-data class pointer (-0x4074 / -0x4078); allocates 0x28 bytes and constructs a TEff2DScreen(kind, arg); returns the object (0 on a bad kind or failed alloc). */
void port_TEff2DScreen_New(CPUState* ctx) {
    const u32 kind = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = kind;
    ctx->gpr[30] = arg;
    u32 cls = 0, valid = 1;
    if (kind == 1) cls = g_u32(ctx, G_TEFF2DSCREEN_CLASS_KIND1);
    else if ((s32)kind >= 0 && (s32)kind < 1) cls = g_u32(ctx, G_CREATE_SINGLETON_8057DEAC);   /* kind == 0 */
    else valid = 0;
    if (!valid) {
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[31] = cls;
        const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, EFF2D_OBJECT_SIZE);
        if (mem != 0) guest_call(ctx, PSO3_TEff2DScreen_Ctor, mem, cls, kind, arg);   /* PSO3_TEff2DScreen_Ctor: returns the object */
        else ctx->gpr[3] = 0;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802C9048 PSO3_TCardPsoText2_Dtor (49 instructions). Destructor: frees the two buffers (+0x1C/+0x20), clears +0x24/+0x28, closes the ADXF handle at +0x30, clears the global instance pointer if it is self, runs the TObject dtor and frees self when arg4 > 0. Returns self. */
void port_TCardPsoText2_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], delete_flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = delete_flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TCardPsoText2);
        if (g_u32(ctx, self + PSOTEXT_BUFFER_A)) { guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, self + PSOTEXT_BUFFER_A)); g_w32(ctx, self + PSOTEXT_BUFFER_A, 0); }
        if (g_u32(ctx, self + PSOTEXT_BUFFER_B)) { guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, self + PSOTEXT_BUFFER_B)); g_w32(ctx, self + PSOTEXT_BUFFER_B, 0); }
        g_w32(ctx, self + PSOTEXT_FIELD_24, 0);
        g_w32(ctx, self + PSOTEXT_FIELD_28, 0);
        if (g_u32(ctx, self + PSOTEXT_ADXF)) { guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, self + PSOTEXT_ADXF)); g_w32(ctx, self + PSOTEXT_ADXF, 0); }
        if (g_u32(ctx, G_GAME_PSO_TEXT_CACHE) == self) g_w32(ctx, G_GAME_PSO_TEXT_CACHE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)delete_flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
