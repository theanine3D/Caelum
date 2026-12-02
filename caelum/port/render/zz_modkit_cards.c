/* Cards, card text, battle maps, rules and PAE: the game side of the Caelum Modkit's card, map, rule and opponent
 * editors. Read against the PAL instructions; compared with the original PPC code by tools/check_ports_generic.py.
 * See pso_ep3_caelum_modkit_port_scope.md, step 5 (sections 1.10-1.12). */
#include "port.h"
#include <string.h>

#define g_u32(c, a) mem_read32((c), (a))
#define g_u8(c, a) ((u32)mem_read8((c), (a)))
#define g_s8(c, a) ((s32)(int8_t)mem_read8((c), (a)))
#define g_s16(c, a) ((s32)(int16_t)mem_read16((c), (a)))
#define g_w32(c, a, v) mem_write32((c), (a), (u32)(v))
#define g_w16(c, a, v) mem_write16((c), (a), (u16)(v))
#define g_w8(c, a, v) mem_write8((c), (a), (u8)(v))

static const u32 K_memset = SDK_memset, K_memcpy = SDK_memmove, K_SysAlloc2 = PSO3_SysAlloc2_8002C6BC, K_SysFree = PSO3_SysFreeIfNotNull_8002C674,
                 K_sprintf = SDK_sprintf, K_File_GetSize = PSO3_File_GetSize_8004D4B4, K_Lang_GetFileSuffix = PSO3_Lang_GetFileSuffix,
                 K_RecordById = PSO3_CardTable_GetRecordById_b_8023FB34;

static u32 frame(CPUState* ctx, u32 size, u32 first, u32 offset, u32* keep) {
    for (u32 r = first; r < 32; r++) keep[r - first] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) g_w32(ctx, sp + offset + (r - first) * 4, keep[r - first]);
    return sp;
}
static void restore(CPUState* ctx, u32 first, const u32* keep) { for (u32 r = first; r < 32; r++) ctx->gpr[r] = keep[r - first]; }
static void no_float_args(CPUState* ctx) { ctx->cr &= ~(0x80000000u >> 6); }   /* crxor 6,6,6 before a varargs call */

/* Field offsets of the game objects used below (named by what the ported code does with them). */
enum {
    /* live card object (port_LiveCard_Construct) */
    LIVECARD_FIELD_24 = 24, LIVECARD_HP = 28, LIVECARD_HP_MAX = 32, LIVECARD_RECORD = 36, LIVECARD_PLAYER_INDEX = 40,
    LIVECARD_PLAYER = 44, LIVECARD_ID = 48, LIVECARD_OWNER_SLOT = 50, LIVECARD_PLAYER_SC_OWNER = 52,
    LIVECARD_SC_RECORD = 56, LIVECARD_PLAYER_44D = 60, LIVECARD_TEAM = 68, LIVECARD_ATTACK_BYTE = 126,
    LIVECARD_RANGE_BYTE = 127, LIVECARD_STRUCT10S = 204, LIVECARD_BATTLE = 464, LIVECARD_RULES = 468,
    LIVECARD_ATTACK = 472, LIVECARD_RANGE = 474, LIVECARD_DECK_WORD_A = 484, LIVECARD_DECK_WORD_B = 488,
    /* card table record */
    CARDREC_HP = 75, CARDREC_ATTACK = 79, CARDREC_RANGE = 83,
    /* battle object, its rules and player */
    BATTLE_RULES = 3548, BATTLE_PLAYERS = 3584, BATTLE_DECK_WORDS_A = 7040, BATTLE_DECK_WORDS_B = 7048,
    RULES_STORY_HP = 331, PLAYER_TEAM_BYTE = 589,
    /* player slot (272 bytes each at SLOTS) */
    SLOT_VALUE = 268, SLOT_CLEAR_BYTES = 128,
    /* map object (port_Map_SpawnCpuOpponents) */
    MAP_SEAT_KINDS = 23056, MAP_ENTRY_WORDS = 8432, MAPENT_NAME = 8168, MAPENT_DECK = 8192,
    /* stack slots: the opponent config built in port_Map_SpawnCpuOpponents (config itself at sp + 8) */
    STK_CFG_CHARACTER = 57, STK_CFG_WORD = 62, STK_CFG_NAME = 32, STK_CFG_DECK = 64,
    /* map list loader object */
    LOADER_FILE = 28, LOADER_DATA = 32, LOADER_FLAGS = 80, LOADER_LOADED = 84
};
#define BATTLE_ENTRY_TABLE G_BATTLE_ENTRY_TABLE   /* argument of 8028AD3C, the slot list redraw */
#define SEAT_TO_SLOT_TABLE G_SEAT_TO_SLOT_TABLE   /* 9 seats -> slot index (-1 none) */
#define SEAT_TARGET_TABLE G_SEAT_TARGET_TABLE    /* seats 1..3 -> target seat for SetConfig */

/** 8023541C PSO3_Rules_CheckAndResetInvalid. r3 rule record (signed bytes): each field outside its range is reset
 * (0: 0..36 else 6; 1: 0..120 else 60; 2: 0..3; 3, 4: 0..9; 5, 6: 0..1; 7: 0..99; 8: 0..2; 9: 0..1; 11: 0..2;
 * 12: 0..1, else 0); fields 3 / 4 are swapped when both are set and 3 > 4; field 4 in 1..2 forces 12 = 1.
 * Returns 1 when anything changed. */
void port_Rules_CheckAndResetInvalid(CPUState* ctx) {
    const u32 r = ctx->gpr[3];
    static const struct { u8 at; s8 max; s8 reset; } fields1[] = {{0, 36, 6}, {1, 120, 60}, {2, 3, 0}, {3, 9, 0}, {4, 9, 0}};
    static const struct { u8 at; s8 max; } fields2[] = {{5, 1}, {6, 1}, {7, 99}, {8, 2}, {9, 1}, {11, 2}, {12, 1}};
    u32 changed = 0;
    /* fields with a range and a reset value */
    for (u32 i = 0; i < 5; i++) {
        const s32 v = g_s8(ctx, r + fields1[i].at);
        if (v < 0 || v > fields1[i].max) { g_w8(ctx, r + fields1[i].at, (u32)fields1[i].reset); changed = 1; }
    }
    {
        const s32 a = g_s8(ctx, r + 3), b = g_s8(ctx, r + 4);
        if (a != 0 && b != 0 && a > b) { g_w8(ctx, r + 3, (u32)b); changed = 1; g_w8(ctx, r + 4, (u32)a); }
    }
    /* fields reset to 0 when out of range */
    for (u32 i = 0; i < 7; i++) {
        const s32 v = g_s8(ctx, r + fields2[i].at);
        if (v < 0 || v > fields2[i].max) { g_w8(ctx, r + fields2[i].at, 0); changed = 1; }
    }
    {
        const s32 v = g_s8(ctx, r + 4);
        if (v > 0 && v <= 2) { g_w8(ctx, r + 12, 1); changed = 1; }
    }
    ctx->gpr[3] = changed;
}

/** 80238E00 PSO3_LiveCard_Construct. r3 card object, r4 card id, r5 owner slot, r6 player index, r7 battle: the
 * reader base, vtable 8047ACC8, the player (battle +3584 + 4 * index), its rules (+3548), the table record
 * (8023FB34; a missing id becomes 9, or 86 with 8023CDDC), the HP (record +75; a story character card gets
 * rule HP, 15 when unset, plus the record value, clamped to 1..99), attack / range bytes (+79, +83), the deck
 * words +7040 / +7048, the team byte (player +589); a card that isn't the player's own SC is set up by 80237794. */
void port_LiveCard_Construct(CPUState* ctx) {
    u32 keep[5];
    const u32 o = ctx->gpr[3], id = ctx->gpr[4], owner = ctx->gpr[5], player = ctx->gpr[6], battle = ctx->gpr[7];
    frame(ctx, 0x20, 27, 0xC, keep);
    /* base object constructor, then vtable and links to battle / rules / player */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, o, battle, owner, player);
    g_w32(ctx, o + LIVECARD_FIELD_24, G_CARDRULER_HI - 21304);
    g_w32(ctx, o, g_u32(ctx, G_VTABLE_PTR_LIVECARD));
    g_w32(ctx, o + LIVECARD_BATTLE, battle);
    g_w32(ctx, o + LIVECARD_RULES, g_u32(ctx, g_u32(ctx, o + LIVECARD_BATTLE) + BATTLE_RULES));
    g_w16(ctx, o + LIVECARD_ID, id);
    g_w16(ctx, o + LIVECARD_OWNER_SLOT, owner);
    g_w16(ctx, o + LIVECARD_PLAYER_INDEX, player);
    g_w8(ctx, o + 84, 0); g_w8(ctx, o + 85, 0); g_w8(ctx, o + 86, 0); g_w8(ctx, o + 88, 0xFF);
    g_w32(ctx, o + 80, 0); g_w32(ctx, o + 504, 0);
    g_w32(ctx, o + LIVECARD_PLAYER, g_u32(ctx, g_u32(ctx, o + LIVECARD_BATTLE) + (u32)g_s16(ctx, o + LIVECARD_PLAYER_INDEX) * 4 + BATTLE_PLAYERS));
    guest_call(ctx, PSO3_CardState_ResetAndRef_80238A58, o);
    g_w32(ctx, o + LIVECARD_TEAM, guest_call(ctx, PSO3_Session_GetTeamIndex_80239FEC, g_u32(ctx, o + LIVECARD_PLAYER)));
    /* clear the nine 16-byte sub-structs */
    for (u32 k = 0; k < 9; k++) guest_call(ctx, PSO3_Struct10_Clear, o + LIVECARD_STRUCT10S + k * 16);
    g_w32(ctx, o + LIVECARD_RECORD, guest_call(ctx, K_RecordById, g_u32(ctx, o + LIVECARD_BATTLE), (u32)g_s16(ctx, o + LIVECARD_ID)));
    if (!g_u32(ctx, o + LIVECARD_RECORD)) {
        g_w16(ctx, o + LIVECARD_ID, guest_call(ctx, PSO3_Object_Get44D, g_u32(ctx, o + LIVECARD_PLAYER)) ? 86 : 9);
        g_w32(ctx, o + LIVECARD_RECORD, guest_call(ctx, K_RecordById, g_u32(ctx, o + LIVECARD_BATTLE), (u32)g_s16(ctx, o + LIVECARD_ID)));
    }
    g_w16(ctx, o + LIVECARD_PLAYER_SC_OWNER, guest_call(ctx, PSO3_Object_GetSignedHalf60_8023A274, g_u32(ctx, o + LIVECARD_PLAYER)));
    /* the player's story character record */
    const u32 sc = guest_call(ctx, PSO3_Object_GetSignedHalf5e, g_u32(ctx, o + LIVECARD_PLAYER));
    g_w32(ctx, o + LIVECARD_SC_RECORD, guest_call(ctx, K_RecordById, g_u32(ctx, o + LIVECARD_BATTLE), sc));
    g_w32(ctx, o + LIVECARD_PLAYER_44D, guest_call(ctx, PSO3_Object_Get44D, g_u32(ctx, o + LIVECARD_PLAYER)));
    {
        const s32 hp = g_s8(ctx, g_u32(ctx, o + LIVECARD_RECORD) + CARDREC_HP);
        g_w32(ctx, o + LIVECARD_HP, (u32)hp); g_w32(ctx, o + LIVECARD_HP_MAX, (u32)hp);
    }
    /* the player's own story character: HP = rule HP (15 when unset) + record HP, clamped 1..99 */
    if (g_s16(ctx, o + LIVECARD_PLAYER_SC_OWNER) == g_s16(ctx, o + LIVECARD_OWNER_SLOT)) {
        const s32 rule = g_s8(ctx, g_u32(ctx, o + LIVECARD_RULES) + RULES_STORY_HP);
        const s32 base = rule > 0 ? rule : 15;
        s32 hp = base + g_s8(ctx, g_u32(ctx, o + LIVECARD_RECORD) + CARDREC_HP);
        hp = hp < 1 ? 1 : hp > 99 ? 99 : hp;
        g_w32(ctx, o + LIVECARD_HP, (u32)hp); g_w32(ctx, o + LIVECARD_HP_MAX, (u32)hp);
    }
    /* attack / range bytes, deck words and team */
    g_w16(ctx, o + LIVECARD_ATTACK, (u32)g_s8(ctx, g_u32(ctx, o + LIVECARD_RECORD) + CARDREC_ATTACK));
    g_w16(ctx, o + LIVECARD_RANGE, (u32)g_s8(ctx, g_u32(ctx, o + LIVECARD_RECORD) + CARDREC_RANGE));
    g_w32(ctx, o + LIVECARD_DECK_WORD_A, g_u32(ctx, g_u32(ctx, o + LIVECARD_BATTLE) + g_u32(ctx, o + LIVECARD_TEAM) * 4 + BATTLE_DECK_WORDS_A));
    g_w32(ctx, o + LIVECARD_DECK_WORD_B, g_u32(ctx, g_u32(ctx, o + LIVECARD_BATTLE) + g_u32(ctx, o + LIVECARD_TEAM) * 4 + BATTLE_DECK_WORDS_B));
    g_w32(ctx, o + 500, 0); g_w32(ctx, o + 492, 1); g_w16(ctx, o + 496, 0); g_w16(ctx, o + 498, 0);
    g_w8(ctx, o + LIVECARD_ATTACK_BYTE, (u32)g_s16(ctx, o + LIVECARD_ATTACK));
    g_w8(ctx, o + LIVECARD_RANGE_BYTE, (u32)g_s16(ctx, o + LIVECARD_RANGE));
    g_w8(ctx, o + 86, g_u8(ctx, g_u32(ctx, o + LIVECARD_PLAYER) + PLAYER_TEAM_BYTE));
    if (g_s16(ctx, o + LIVECARD_PLAYER_SC_OWNER) != g_s16(ctx, o + LIVECARD_OWNER_SLOT)) guest_call(ctx, PSO3_Card_ReplicateState_80237794, o, 0);
    restore(ctx, 27, keep);
    ctx->gpr[3] = o;
    port_frame_leave(ctx, 0x20);
}

/* card definition array entries and the card table (hash of 32 list heads) */
enum { CARDDEF_SIZE = 296, CARDDEF_END_MARK = 68, CARDNODE_SIZE = 324, CARDTABLE_HASH_MASK = 0x7C /* id low 5 bits * 4 */ };
#define CARD_TABLE G_CARD_HASH_TABLE   /* the table's first word is non-zero once it exists */
/** 8023D51C PSO3_CardTable_LoadFromArray. r3 array of 296-byte card definitions ending at one whose byte +68 is
 * negative: with the table at 804E4070 present, each gets a 324-byte record (8023D7D4) in the table's list for
 * its id's low five bits; the count goes to r13-0x4358. */
void port_CardTable_LoadFromArray(CPUState* ctx) {
    u32 keep[7];
    const u32 arr = ctx->gpr[3];
    frame(ctx, 0x30, 25, 0x14, keep);
    /* count the definitions up to the end mark (a negative signed byte) */
    s32 n = 0;
    while (g_s8(ctx, arr + (u32)n * CARDDEF_SIZE + CARDDEF_END_MARK) >= 0) n++;
    const u32 table = CARD_TABLE;
    if (g_u32(ctx, table)) {
        /* a node per definition, linked into the list for the id's low five bits */
        for (s32 i = 0; i < n; i++) {
            const u32 def = arr + (u32)i * CARDDEF_SIZE, id = g_u32(ctx, def);
            if (guest_call(ctx, PSO3_Heap_Alloc_80134514, CARDNODE_SIZE))
                guest_call(ctx, PSO3_CardTable_InsertNode, ctx->gpr[3], def, g_u32(ctx, table + ((id << 2) & CARDTABLE_HASH_MASK)));
        }
        g_w32(ctx, G_CARD_TABLE_COUNT, (u32)n);   /* the card count */
    }
    restore(ctx, 25, keep);
    port_frame_leave(ctx, 0x30);
}

/** 8023FB34 PSO3_CardTable_GetRecordById_b: the record of card r4 (8023D5C8). */
void port_CardTable_GetRecordById_b(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, ctx->gpr[4]);
    port_frame_leave(ctx, 0x10);
}

static const u32 SLOTS = G_ENTRY_ROW_TABLE, SLOT_SIZE = 272;

/** 8028A4B4 PSO3_PlayerSlot_Clear. r3 slot 0..3, r4 old config (saved with 8028A58C when given), r5 value for
 * +268: the 128-byte slot cleared, refreshed (8028A7BC), the net copy updated (8028A3C0 when r13-0x4268 is set)
 * and the slot list redrawn (8028AD3C). Returns 1, or 0 for a bad slot. */
void port_PlayerSlot_Clear(CPUState* ctx) {
    u32 keep[4];
    const s32 slot = (s32)ctx->gpr[3];
    const u32 old = ctx->gpr[4], value = ctx->gpr[5];
    frame(ctx, 0x20, 28, 0x10, keep);
    u32 r = 0;
    if (slot > -1 && slot < 4) {
        const u32 p = SLOTS + (u32)slot * SLOT_SIZE;
        if (old) guest_call(ctx, PSO3_Record_CopyBlockAlt, old, p);
        guest_call(ctx, K_memset, p, 0, SLOT_CLEAR_BYTES);
        g_w8(ctx, p, 0);
        g_w8(ctx, p + 1, 0);
        guest_call(ctx, PSO3_BattlePrep_BuildSlotText, (u32)slot);
        g_w32(ctx, p + SLOT_VALUE, value);
        if (g_u32(ctx, G_RULE_SLOT_WIDGET_8057DCB8)) guest_call(ctx, PSO3_DeckSlotWidget_Setup, g_u32(ctx, G_RULE_SLOT_WIDGET_8057DCB8), (u32)slot);
        guest_call(ctx, PSO3_BattleEntry_BuildSlotTable, BATTLE_ENTRY_TABLE);
        r = 1;
    }
    restore(ctx, 28, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/** 8028A6E8 PSO3_PlayerSlot_SetConfig. r3 seat 0..8 (mapped to a slot by 8041E140, -1 = none), r4 new config,
 * r5 old config to save, r6 value for +268: the config is copied in (8028A58C), the slot refreshed, the net copy
 * updated, and the list redrawn when the config's first byte is 2. */
void port_PlayerSlot_SetConfig(CPUState* ctx) {
    u32 keep[4];
    const s32 seat = (s32)ctx->gpr[3];
    const u32 cfg = ctx->gpr[4], old = ctx->gpr[5], value = ctx->gpr[6];
    frame(ctx, 0x20, 28, 0x10, keep);
    if (seat >= 0 && seat < 9) {
        const s32 slot = (s32)g_u32(ctx, SEAT_TO_SLOT_TABLE + (u32)seat * 4);
        if (slot != -1) {
            if (old) guest_call(ctx, PSO3_Record_CopyBlockAlt, old, SLOTS + (u32)slot * SLOT_SIZE);
            guest_call(ctx, PSO3_Record_CopyBlockAlt, SLOTS + (u32)slot * SLOT_SIZE, cfg);
            guest_call(ctx, PSO3_BattlePrep_BuildSlotText, (u32)slot);
            g_w32(ctx, SLOTS + (u32)slot * SLOT_SIZE + SLOT_VALUE, value);
            if (g_u32(ctx, G_RULE_SLOT_WIDGET_8057DCB8)) guest_call(ctx, PSO3_DeckSlotWidget_Setup, g_u32(ctx, G_RULE_SLOT_WIDGET_8057DCB8), (u32)slot);
            if (g_u8(ctx, cfg) == 2) guest_call(ctx, PSO3_BattleEntry_BuildSlotTable, BATTLE_ENTRY_TABLE);
        }
    }
    restore(ctx, 28, keep);
    port_frame_leave(ctx, 0x20);
}

/** 8028C4EC PSO3_Map_SpawnCpuOpponents. r3 map: for seats 1..3 marked 3 (CPU) in the seat bytes (+23056), up to
 * three opponents in order: the map's opponent entry (88 bytes from +8168: name, then deck at +8192 whose first
 * half is the Story Character ID, at least 1) with its faction (80306834 of that ID) becomes a config {2, 2, 4, 4,
 * name, character byte at +49, deck, the entry's word at +8432} set into the seat (8041E1E0) with 8028A6E8.
 * Then seats marked 4 are cleared (8028A4B4). */
void port_Map_SpawnCpuOpponents(CPUState* ctx) {
    u32 keep[11];
    const u32 map = ctx->gpr[3];
    const u32 sp = frame(ctx, 0xC0, 21, 0x94, keep);
    u32 count = 0;
    /* walk seats 1..3: spawn a CPU opponent for each CPU seat */
    for (u32 seat = 1; seat < 4; seat++) {
        if (g_s8(ctx, map + MAP_SEAT_KINDS + seat * 2) != 3 || (s32)count >= 3) continue;
        const u32 entry = map + count * 88;
        const s32 v = g_s16(ctx, entry + MAPENT_DECK);
        if (v < 1) continue;
        const u32 chr = guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk4, (u32)v);
        if (chr == (u32)-1) continue;
        guest_call(ctx, K_memset, sp + 8, 0, 128);
        const s32 word = g_s16(ctx, map + MAP_ENTRY_WORDS + count * 2);
        g_w8(ctx, sp + 8, 2); g_w8(ctx, sp + 9, 2); g_w8(ctx, sp + 10, 4); g_w8(ctx, sp + 11, 4);
        g_w8(ctx, sp + STK_CFG_CHARACTER, chr);
        g_w16(ctx, sp + STK_CFG_WORD, (u32)word);
        guest_call(ctx, SDK_strncpy, sp + STK_CFG_NAME, entry + MAPENT_NAME, 25);
        guest_call(ctx, K_memcpy, sp + STK_CFG_DECK, entry + MAPENT_DECK, 62);
        const u32 target = g_u32(ctx, SEAT_TARGET_TABLE + seat * 4);
        count++;
        guest_call(ctx, PSO3_PlayerSlot_SetConfig, target, sp + 8, 0, 0);
    }
    for (u32 s = 0; s < 4; s++)
        if (g_s8(ctx, map + MAP_SEAT_KINDS + s * 2) == 4) guest_call(ctx, PSO3_PlayerSlot_Clear, s, 0, 0);
    restore(ctx, 21, keep);
    port_frame_leave(ctx, 0xC0);
}

/** 802BBB1C PSO3_TMapListLoader_WaitForMapInfoLoad. r3 loader: once loaded (+84), the PRS file (+28, size word
 * then data) is decompressed into a new buffer (+32), the file freed and the records relocated (802BBEB4).
 * Returns 1 then, else 0. */
void port_TMapListLoader_WaitForMapInfoLoad(CPUState* ctx) {
    u32 keep[2];
    const u32 o = ctx->gpr[3];
    frame(ctx, 0x10, 30, 0x8, keep);
    u32 r = 0;
    if (g_u32(ctx, o + LOADER_LOADED)) {
        const u32 file = g_u32(ctx, o + LOADER_FILE);
        g_w32(ctx, o + LOADER_DATA, guest_call(ctx, K_SysAlloc2, g_u32(ctx, file)));
        guest_call(ctx, PSO3_PRS_Decompress, file + 4, g_u32(ctx, o + LOADER_DATA));
        guest_call(ctx, K_SysFree, g_u32(ctx, o + LOADER_FILE));
        g_w32(ctx, o + LOADER_FILE, 0);
        guest_call(ctx, PSO3_Record_RelocatePointers, o);
        r = 1;
    }
    restore(ctx, 30, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/** 802BBB90 PSO3_TMapListLoader_StartMapInfoLoad. r3 loader: with a local map list (802BB3C0) it is built
 * directly (802BCA0C, 802BC9B8); otherwise the language's mapinf file ("<80420DA8 format>" with 80420DB8 and
 * the suffix of 802CB75C(5)) is registered for loading (8004DAD4) into a buffer of its size (+28, flags +84 /
 * +80). Returns 1. */
void port_TMapListLoader_StartMapInfoLoad(CPUState* ctx) {
    u32 keep[1];
    const u32 o = ctx->gpr[3];
    const u32 sp = frame(ctx, 0x40, 31, 0x3C, keep);
    if (guest_call(ctx, PSO3_Global_Check440cIs3, o)) {
        guest_call(ctx, PSO3_Packet_Init_Thunk4, sp + 8);
        guest_call(ctx, PSO3_Packet_Send_Thunk, sp + 8);
    } else {
        const u32 suffix = guest_call(ctx, K_Lang_GetFileSuffix, 5);
        no_float_args(ctx);
        guest_call(ctx, K_sprintf, sp + 24, G_STR_PCT_S_MAPINF_PCT_S_BIN, G_STR_CARD_BATTLE_MAP, suffix);
        const u32 size = guest_call(ctx, K_File_GetSize, sp + 24);
        g_w32(ctx, o + LOADER_FILE, guest_call(ctx, K_SysAlloc2, size));
        guest_call(ctx, PSO3_ADXF_RegisterFile_8004DAD4, sp + 24, g_u32(ctx, o + LOADER_FILE), o + LOADER_LOADED, o + LOADER_FLAGS);
    }
    restore(ctx, 31, keep);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x40);
}

/** 802BBEB4 PSO3_Record_RelocatePointers. r3 loader: in the mapinf data (+32: count, ..., +8 string base offset,
 * records of 544 bytes from +16) each record's four string offsets (+8 .. +20) get the string base added. */
void port_Record_RelocatePointers(CPUState* ctx) {
    const u32 p = g_u32(ctx, ctx->gpr[3] + 32);
    if (!p) return;
    const u32 base = p + g_u32(ctx, p + 8) + 16;
    u32 rec = p + 16;
    for (s32 i = 0; i < (s32)g_u32(ctx, p); i++, rec += 544)
        for (u32 k = 8; k <= 20; k += 4) g_w32(ctx, rec + k, g_u32(ctx, rec + k) + base);
}

/* label record (544 bytes) and the text group its strings come from */
enum { LABELREC_SIZE = 544, LABELREC_ID = 4, LABELREC_STR_A = 8, LABELREC_STR_B = 16, LABELREC_STR_C = 20, LABELREC_END_BYTE = 540,
       TEXT_GROUP_LABELS = 37 };
#define LABELREC_TABLE G_LABELREC_TABLE   /* 3 label records */
/** 802BC87C PSO3_Text_GetStringForLabel. r3 0..2: the 544-byte label record at 804F2760 + 544 * r3 gets the three
 * strings of text group 37 (3..5, 6..8 or 9..11, 8008DBDC) at +8 / +16 / +20, +4 = -1, +540 = 0xFF. Returns the
 * record (0 outside 0..2). */
void port_Text_GetStringForLabel(CPUState* ctx) {
    u32 keep[3];
    const s32 k = (s32)ctx->gpr[3];
    frame(ctx, 0x20, 29, 0x14, keep);
    u32 r = 0;
    if (k >= 0 && k < 3) {
        r = LABELREC_TABLE + (u32)k * LABELREC_SIZE;
        const u32 first = 3 + (u32)k * 3;   /* the record's three strings are consecutive entries of the group */
        const u32 a = guest_call(ctx, PSO3_Text_GetString_8008DBDC, TEXT_GROUP_LABELS, first);
        const u32 b = guest_call(ctx, PSO3_Text_GetString_8008DBDC, TEXT_GROUP_LABELS, first + 1);
        const u32 c = guest_call(ctx, PSO3_Text_GetString_8008DBDC, TEXT_GROUP_LABELS, first + 2);
        g_w16(ctx, r + LABELREC_ID, 0xFFFF);   /* no id yet (-1) */
        g_w8(ctx, r + LABELREC_END_BYTE, 0xFF);
        g_w32(ctx, r + LABELREC_STR_A, a); g_w32(ctx, r + LABELREC_STR_B, b); g_w32(ctx, r + LABELREC_STR_C, c);
    }
    restore(ctx, 29, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x20);
}

/** 802C520C PSO3_RuleMenu_GetDefaultTable: the default rule table, 80421874 or (when 8022D79C says so) 80421888. */
static u32 default_table(CPUState* ctx) { return guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) ? G_RULE_DEFAULTS_CARD : G_RULE_DEFAULTS_OTHER; }
void port_RuleMenu_GetDefaultTable(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = default_table(ctx);
    port_frame_leave(ctx, 0x10);
}

/** 802C5194 PSO3_RuleMenu_CompareDefaultTable: 1 when the default rule table differs from the current rules
 * (13 bytes at 804F2FD4, 80344070). */
void port_RuleMenu_CompareDefaultTable(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 t = guest_call(ctx, PSO3_RuleMenu_GetDefaultTable);
    ctx->gpr[3] = guest_call(ctx, SDK_memcmp, t, 0x804F2FD4u, 13) != 0;
    port_frame_leave(ctx, 0x10);
}

/** 802C5244 PSO3_RuleMenu_GetDefaultTableForPlayer: online (r13-0x4403, or 8022B2F0) the room's rules 804F35B0
 * when flag 8 of r13-0x4080 is set, else the default; offline the free-battle opponent's rules (802B6C50 +7644)
 * when 802857EC allows, else the default. */
void port_RuleMenu_GetDefaultTableForPlayer(CPUState* ctx) {
    u32 keep[1];
    frame(ctx, 0x10, 31, 0xC, keep);
    u32 r;
    if (g_s8(ctx, G_BATTLE_SPECIAL_MODE) != 0 || guest_call(ctx, PSO3_Battle_IsFlag4404Set)) {
        r = (g_u32(ctx, G_RULE_MENU_FLAGS) & 8) ? G_RULE_MENU_ALT_DEFAULT_TABLE : guest_call(ctx, PSO3_RuleMenu_GetDefaultTable);
    } else {
        const u32 p = guest_call(ctx, PSO3_GetGlobal4150);
        ctx->gpr[31] = p;
        r = p && guest_call(ctx, PSO3_TCDeckEdit_Get5A44) ? p + 7644 : guest_call(ctx, PSO3_RuleMenu_GetDefaultTable);
    }
    restore(ctx, 31, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0x10);
}

/* rule menu tables: 13 words of 4 bytes; map object fields */
enum { RULEMENU_TABLE_BYTES = 52, RULEMAP_RULES = 7644, RULEMAP_INHERIT_BYTE = 10 };
#define RULEMENU_BASE_COPY G_RULEMENU_BASE_COPY   /* receives a copy of the table at 804217D8 */
#define RULEMENU_BASE_SRC G_RULEMENU_BASE_SRC
#define RULEMENU_ITEM_FLAGS G_RULEMENU_ITEM_FLAGS
/** 802C5544 PSO3_RuleMenu_CopyDefaultTable. r3 map (none: nothing): the rule-menu item flags (804F357C) start
 * from 802C51D4's set with each rule the map fixes (map +7644, a byte that isn't negative) disabled; the map's
 * "inherit" bytes (negative; for fields 3, 4 and 7 also 0) take the default table's value; then the rules are
 * applied (802C514C) and the map's +10 byte passed to 8029E720. */
void port_RuleMenu_CopyDefaultTable(CPUState* ctx) {
    u32 keep[2];
    const u32 map = ctx->gpr[3];
    frame(ctx, 0x10, 30, 0x8, keep);
    if (map) {
        /* item flags: start from the allowed set, then disable each rule the map fixes */
        guest_call(ctx, K_memcpy, RULEMENU_BASE_COPY, RULEMENU_BASE_SRC, RULEMENU_TABLE_BYTES);
        const u32 items = guest_call(ctx, PSO3_Scene_IsCardBattle_Thunk3);
        guest_call(ctx, K_memcpy, RULEMENU_ITEM_FLAGS, items, RULEMENU_TABLE_BYTES);
        const u32 rules = map + RULEMAP_RULES;
        static const u8 field[13] = {0, 1, 2, 3, 4, 12, 5, 6, 7, 8, 9, 10, 11};
        static const u8 item[13] = {0, 4, 8, 16, 20, 24, 28, 32, 36, 40, 12, 44, 48};
        for (u32 i = 0; i < 13; i++) if (g_s8(ctx, rules + field[i]) >= 0) g_w32(ctx, RULEMENU_ITEM_FLAGS + item[i], 0);
        /* inherited fields take the default table's value */
        const u32 def = guest_call(ctx, PSO3_RuleMenu_GetDefaultTable);
        for (u32 i = 0; i < 13; i++) {
            const u32 f = field[i];
            u32 v = g_u8(ctx, rules + f);
            const int inherit = (f == 3 || f == 4 || f == 7) ? (int8_t)v <= 0 : (int8_t)v < 0;
            if (inherit) v = g_u8(ctx, def + f);
            g_w8(ctx, rules + f, v);
        }
        /* apply the rules, then hand the map's byte to 8029E720 */
        guest_call(ctx, PSO3_Mem_CopyStruct_Thunk3, rules);
        guest_call(ctx, PSO3_Global_Set407c, (u32)g_s8(ctx, map + RULEMAP_INHERIT_BYTE));
    }
    restore(ctx, 30, keep);
    port_frame_leave(ctx, 0x10);
}

/* stack slots: the temp-buffer key (copied from 8042AE40), the language-suffixed name and the file path */
enum { STK_PAE_KEY = 8, STK_PAE_KEY_W1 = 12, STK_PAE_KEY_H = 16, STK_PAE_KEY_B = 18, STK_PAE_NAME = 20, STK_PAE_PATH = 52,
       PAE_SHARED_MAX = 0x37000, PAE_EXTRA_BYTES = 32 };
#define PAE_KEY_SRC G_PAE_KEY_SRC     /* 11-byte key of the shared temporary buffer */
#define PAE_PATH_FORMAT G_PAE_PATH_FORMAT /* sprintf format of the PAE file path */
/** 802E514C PSO3_CardTexAram_LoadPae. r3 name, r4 add the language suffix (802CB75C of r5), r5 language: loads
 * "<8042AE58 format>" (the card's PAE) into the shared temporary buffer when it fits (0x37000, 8001B7E0 /
 * 8001B7E8 with the key at 8042AE40) or a new buffer, unpacks it into ARAM (802E58A0) and frees the buffers.
 * Returns 1 when that succeeded, 0 when the file is missing, couldn't be read or unpacked. */
void port_CardTexAram_LoadPae(CPUState* ctx) {
    u32 keep[6];
    const u32 name = ctx->gpr[3], lang = ctx->gpr[4], which = ctx->gpr[5];
    const u32 sp = frame(ctx, 0xD0, 26, 0xB8, keep);
    u32 r = 0, full = name;
    /* the file name, with the language suffix when asked */
    if (lang) {
        const u32 suffix = guest_call(ctx, K_Lang_GetFileSuffix, which);
        guest_call(ctx, PSO3_BuildAssetFileName, sp + STK_PAE_NAME, name, suffix);
        full = sp + STK_PAE_NAME;
    }
    no_float_args(ctx);
    guest_call(ctx, K_sprintf, sp + STK_PAE_PATH, PAE_PATH_FORMAT, full);
    const s32 size = (s32)guest_call(ctx, K_File_GetSize, sp + STK_PAE_PATH);
    if (size > 0) {
        u32 failed = 0, own = 0, shared = 0, buffer = 0;
        /* copy the temp-buffer key to the stack */
        g_w32(ctx, sp + STK_PAE_KEY, g_u32(ctx, PAE_KEY_SRC));
        g_w32(ctx, sp + STK_PAE_KEY_W1, g_u32(ctx, PAE_KEY_SRC + 4));
        g_w16(ctx, sp + STK_PAE_KEY_H, mem_read16(ctx, PAE_KEY_SRC + 8));
        g_w8(ctx, sp + STK_PAE_KEY_B, g_u8(ctx, PAE_KEY_SRC + 10));
        /* a file that fits goes into the shared temporary buffer, else into a new allocation */
        if (guest_call(ctx, PSO3_GetGlobal5DDC_8001B7E0) && size <= PAE_SHARED_MAX) { shared = guest_call(ctx, PSO3_TmpBuf_Alloc, sp + STK_PAE_KEY); buffer = shared; }
        if (!buffer) { own = guest_call(ctx, K_SysAlloc2, (u32)size + PAE_EXTRA_BYTES); buffer = own; }
        if (buffer && (s32)guest_call(ctx, PSO3_File_Read_8004D528, sp + STK_PAE_PATH, buffer) > 0) {
            /* unpack into ARAM, then free the buffers */
            if (!guest_call(ctx, PSO3_CardTexAram_StoreEntry_ThunkB, 1, name, buffer, (u32)size, 0)) failed = 1;
            guest_call(ctx, PSO3_Object_PollLoop);
            if (own) guest_call(ctx, K_SysFree, own);
            if (shared) guest_call(ctx, PSO3_TmpBuf_ReleaseByKey, sp + STK_PAE_KEY);
            r = failed == 0;
        }
    }
    restore(ctx, 26, keep);
    ctx->gpr[3] = r;
    port_frame_leave(ctx, 0xD0);
}

/* ---- card text drawing (CardText_*): line breaking and the formatting codes the text editor must keep ---- */

typedef double fd;
static fd lfs(CPUState* ctx, u32 a) {
    u32 b = g_u32(ctx, a);
    if ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu)) b |= 0x00400000u;   /* lfs quiets a signalling NaN */
    float f; memcpy(&f, &b, 4); return (fd)f;
}
static fd lfd(CPUState* ctx, u32 a) { u64 b = mem_read64(ctx, a); fd d; memcpy(&d, &b, 8); return d; }
static void stfs(CPUState* ctx, u32 a, fd v) { float f = (float)v; u32 b; memcpy(&b, &f, 4); g_w32(ctx, a, b); }
static fd fs(fd v) { return (fd)(float)v; }
#define K(off) lfs(ctx, ctx->gpr[2] + (u32)(s32)(off))
/* fctiwz + stfd + lwz of the low word, as the recompiler does it (a trapped conversion leaves the input's bits) */
static u32 to_int(CPUState* ctx, fd v) {
    u64 r; memcpy(&r, &v, 8);
    u64 out;
    if (ppc_fctiw(ctx, v, true, &out)) r = out;
    return (u32)r;
}
/* the 0x43300000:w double minus the magic constant (int -> float) */
static fd from_bits(u32 hi, u32 lo) { u64 b = (u64)hi << 32 | lo; fd d; memcpy(&d, &b, 8); return d; }
static const u32 MAGIC_UNSIGNED = G_GAME_MAGIC_U32_M, MAGIC_SIGNED = G_GAME_MAGIC_S32_M;
static void set_f(CPUState* ctx, int r, fd v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }
static void restore_fprs(CPUState* ctx, int first, const fd* f, const fd* p) {
    for (int r = first; r < 32; r++) { ctx->fpr[r] = f[r - first]; ctx->ps1[r] = fs(p[r - first]); }   /* psq_l restore */
}

/* text box and line style fields; the colour channels are floats at +20 .. +32 of the box */
enum { TEXTBOX_STYLES = 4, TEXTBOX_Z = 12, TEXTBOX_COL_A = 20, TEXTBOX_COL_B = 24, TEXTBOX_COL_C = 28, TEXTBOX_COL_D = 32,
       STYLE_SIZE = 60, STYLE_WIDTH = 8, STYLE_HEIGHT = 12, NEWLINE = 10 };
/* the text colour: the four float channels (+20 .. +32) times r2-0x4204 as 8-bit values packed (the original's
 * shifts keep the channels' higher bits too), then the GX colour handle 80228548(colour, r13-0x6D88) */
static u32 text_colour(CPUState* ctx, u32 o) {
    const fd k = K(-0x4204);
    const u32 a = to_int(ctx, fs(k * lfs(ctx, o + TEXTBOX_COL_A))), b = to_int(ctx, fs(k * lfs(ctx, o + TEXTBOX_COL_B)));
    const u32 c = to_int(ctx, fs(k * lfs(ctx, o + TEXTBOX_COL_C))), d = to_int(ctx, fs(k * lfs(ctx, o + TEXTBOX_COL_D)));
    const u32 colour = d | (((c << 8) & 0xFFFFFF00u) | (((a << 24) & 0xFF000000u) | ((b << 16) & 0xFFFF0000u)));
    return guest_call(ctx, PSO3_Color_Modulate_80228548, colour, g_u32(ctx, G_GAME_TEXT_TINT));
}
/* a two-byte character's lead byte (0x80-0x9F or 0xE0-0xFF with a byte after it), in the Japanese text mode */
static int lead_byte(u32 c) { return (c & 0xE0) == 0x80 || (c & 0xE0) == 0xE0; }

/* stack slots of port_CardText_DrawSmallAtPoint: the position vector, its working copy and the line buffer */
enum { STK_LINE_POS = 8, STK_POS_X = 20, STK_POS_Y = 24, STK_POS_Z = 28, STK_LINE_BUF = 32 };
/** 80222920 PSO3_CardText_DrawSmallAtPoint. r3 text box, r4 line style (60-byte entries at [+4]: width +8),
 * r5 string: draws the string in lines no wider than the style's width (800524B4 measures), breaking at
 * '\n' or before the character that would overflow; each line with 800523B4 at the box position (+12 for z),
 * one line height (r2-0x4200) lower each time. No formatting codes. */
void port_CardText_DrawSmallAtPoint(CPUState* ctx) {
    u32 keep[6];
    fd kf[3], kp[3];
    for (int r = 29; r < 32; r++) { kf[r - 29] = ctx->fpr[r]; kp[r - 29] = ctx->ps1[r]; }
    const u32 o = ctx->gpr[3], style = g_u32(ctx, o + TEXTBOX_STYLES) + ctx->gpr[4] * STYLE_SIZE;
    u32 s = ctx->gpr[5];
    const u32 sp = frame(ctx, 0x3D0, 26, 0x388, keep);
    const int wide_chars = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0;
    const fd width = lfs(ctx, style + STYLE_WIDTH);
    /* the line position (0, 0, box z) as the first vector, copied to the second */
    stfs(ctx, sp + STK_POS_X, K(-0x4210)); stfs(ctx, sp + STK_POS_Y, K(-0x4210));
    stfs(ctx, sp + STK_POS_Z, lfs(ctx, o + TEXTBOX_Z));
    const u32 colour = text_colour(ctx, o);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_LINE_POS, sp + STK_POS_X);
    const fd line_height = K(-0x4200), magic = lfd(ctx, MAGIC_UNSIGNED);
    u32 line_start = s;
    while (g_u8(ctx, s)) {
        /* one line: copy characters into the line buffer until it is full or a newline comes */
        u32 out = sp + STK_LINE_BUF;
        while (g_u8(ctx, s)) {
            const u32 c = g_u8(ctx, s);
            if (c == NEWLINE) { g_w8(ctx, out, 0); s++; line_start = s; break; }
            if (wide_chars && lead_byte(c) && g_u8(ctx, s + 1)) { g_w8(ctx, out, g_u8(ctx, s)); s++; out++; }
            g_w8(ctx, out, g_u8(ctx, s)); s++;
            g_w8(ctx, out + 1, 0); out++;
            const u32 w = guest_call(ctx, PSO3_FontSmall_MeasureTextWidth_Thunk, sp + STK_LINE_BUF);
            /* too wide: cut before this character and start the next line there */
            if (fs(from_bits(0x43300000u, w) - magic) > width) {
                g_w8(ctx, out - (s - line_start), 0);
                s = line_start;
                break;
            }
            line_start = s;
        }
        /* draw the line at the current position, then move down one line height */
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_LINE_POS, sp + STK_LINE_POS);
        set_f(ctx, 1, lfs(ctx, sp + STK_LINE_POS)); set_f(ctx, 2, lfs(ctx, sp + STK_LINE_POS + 4)); set_f(ctx, 3, lfs(ctx, sp + STK_LINE_POS + 8));
        guest_call(ctx, PSO3_FontSmall_DrawString, colour, sp + STK_LINE_BUF);
        stfs(ctx, sp + STK_LINE_POS + 4, fs(lfs(ctx, sp + STK_LINE_POS + 4) + line_height));
    }
    restore_fprs(ctx, 29, kf, kp);
    restore(ctx, 26, keep);
    port_frame_leave(ctx, 0x3D0);
}

/* stack slots of draw_formatted: the wide-character mode word, the line position, its source, the scissor scope, the line buffer */
enum { STK_WIDE_MODE = 8, STK_FLINE_POS = 12, STK_FPOS_X = 24, STK_FPOS_Y = 28, STK_FPOS_Z = 32, STK_SCISSOR = 36, STK_FLINE_BUF = 56 };
/* the scissor box (80221718) for the style's area and the line loop shared by the two formatted drawers:
 * 800A2068 consumes one formatting code ("\t..." colours / sizes) or nothing, a plain character is copied,
 * 800A239C measures; lines end at '\n' (no width breaking here). `centre`: the Alt version only shifts lines
 * wider than the box. The shift is (width - ((r13-0x4488 jitter * 4) mod (line + width))) as the original
 * computes it. */
static void draw_formatted(CPUState* ctx, int alt) {
    u32 keep[5];
    const int first_f = alt ? 28 : 27;
    fd kf[5], kp[5];
    for (int r = first_f; r < 32; r++) { kf[r - first_f] = ctx->fpr[r]; kp[r - first_f] = ctx->ps1[r]; }
    const u32 o = ctx->gpr[3], idx = ctx->gpr[4];
    u32 s = ctx->gpr[5];
    const u32 size = alt ? 0x3F0 : 0x400;
    const u32 sp = frame(ctx, size, 27, 0x39C, keep);
    u32 jitter = 0;
    g_w32(ctx, sp + STK_WIDE_MODE, 0);
    if (g_u32(ctx, G_GAME_SPRITE_VIEW)) jitter = guest_call(ctx, PSO3_Object_Get12c_80227904, g_u32(ctx, G_GAME_SPRITE_VIEW));
    const u32 style = g_u32(ctx, o + TEXTBOX_STYLES) + idx * STYLE_SIZE;
    const fd width = lfs(ctx, style + STYLE_WIDTH);
    /* scissor box: (0, 0) and the style's width and height */
    set_f(ctx, 1, K(-0x4210)); set_f(ctx, 2, K(-0x4210)); set_f(ctx, 3, width); set_f(ctx, 4, lfs(ctx, style + STYLE_HEIGHT));
    guest_call(ctx, PSO3_ScissorScope_Ctor_80221718, sp + STK_SCISSOR, 1, 1);
    stfs(ctx, sp + STK_FPOS_X, K(-0x4210)); stfs(ctx, sp + STK_FPOS_Y, K(-0x4210));
    stfs(ctx, sp + STK_FPOS_Z, lfs(ctx, o + TEXTBOX_Z));
    if (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0) g_w32(ctx, sp + STK_WIDE_MODE, 1);   /* two-byte characters */
    const u32 colour = text_colour(ctx, o);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + STK_FLINE_POS, sp + STK_FPOS_X);
    const fd line_height = K(-0x4200), magic = lfd(ctx, MAGIC_UNSIGNED);
    jitter <<= 2;
    while (g_s8(ctx, s) != 0) {
        fd line = K(-0x4210);
        u32 out = sp + STK_FLINE_BUF;
        while (g_s8(ctx, s) != 0) {
            /* a formatting code fills the buffer (code != 0); otherwise copy one plain character or end the line */
            s = guest_call(ctx, PSO3_TNECFontEORFunction_ParseEscapeCodes_800A2068, s, sp + STK_WIDE_MODE, 0, out);
            const u32 code = g_u8(ctx, out);
            if ((int8_t)code == 0 && g_u8(ctx, s) == NEWLINE) { g_w8(ctx, out, 0); s++; break; }
            if ((int8_t)code == 0) {
                if (g_u32(ctx, sp + STK_WIDE_MODE) && lead_byte(g_u8(ctx, s)) && g_s8(ctx, s + 1) != 0) { g_w8(ctx, out, g_u8(ctx, s)); s++; out++; }
                const u32 c = g_u8(ctx, s); s++;
                g_w8(ctx, out, c); g_w8(ctx, out + 1, 0); out++;
            }
            const u32 w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, sp + STK_FLINE_BUF);
            line = fs(from_bits(0x43300000u, w) - magic);
        }
        /* the horizontal shift of the line (see above) */
        fd shift;
        if (!alt || line > width) {
            const u32 span = to_int(ctx, fs(line + width));
            const u32 rem = jitter - (span ? jitter / span : 0) * span;
            shift = fs(width - fs(from_bits(0x43300000u, rem ^ 0x80000000u) - lfd(ctx, MAGIC_SIGNED)));
        } else {
            shift = K(-0x4210);
        }
        /* draw the line, then move down one line height */
        set_f(ctx, 1, fs(lfs(ctx, sp + STK_FLINE_POS) + shift)); set_f(ctx, 2, lfs(ctx, sp + STK_FLINE_POS + 4)); set_f(ctx, 3, lfs(ctx, sp + STK_FLINE_POS + 8));
        guest_call(ctx, PSO3_Font_DrawString_800A2C18, sp + STK_FLINE_BUF, colour, 6);
        stfs(ctx, sp + STK_FLINE_POS + 4, fs(lfs(ctx, sp + STK_FLINE_POS + 4) + line_height));
    }
    guest_call(ctx, PSO3_ScissorScope_Dtor_802216B4, sp + STK_SCISSOR, (u32)-1);
    restore_fprs(ctx, first_f, kf, kp);
    restore(ctx, 27, keep);
    port_frame_leave(ctx, size);
}
/** 80222B4C PSO3_CardText_DrawFormattedInScissor: r3 text box, r4 line style, r5 string with formatting codes. */
void port_CardText_DrawFormattedInScissor(CPUState* ctx) { draw_formatted(ctx, 0); }
/** 80222E38 PSO3_CardText_DrawFormattedInScissorAlt: the same, shifting only lines wider than the box. */
void port_CardText_DrawFormattedInScissorAlt(CPUState* ctx) { draw_formatted(ctx, 1); }
