/* ai_b3.c - readable ports of the AI board-simulation helpers and the AI phase driver
 * (PSO Episode III, 0x80259EF0 .. 0x8025B1D0). See port.h for the rules of a port.
 *
 * The "sim board" (PSO3_AI_BoardSim, 0x158 bytes) is the AI's private copy of the battle:
 *   +0x04 s32   seat index of the AI player
 *   +0x08/+0x0C copy of two battle values (see PSO3_AI_AllocSeatAndCopy)
 *   +0x10 ptr   four player records, B3_SIM_PLAYER_STRIDE bytes each
 *   +0x14 ptr   snapshot of a 0x108 byte struct
 *   +0x18 3x    GridRegion bitmaps (0x40 bytes each): team 0, team 1, union
 *   +0xD8 ptr   the TCardRulerStat snapshot the helpers query for move caps / grid positions
 *   +0xDC s32   number of warp line-segment points (2 per segment)
 *   +0xE0       the line segments: {s16 x, s16 y} pairs, 0x18 bytes per segment (see BuildLineSegments)
 *
 * The "AI object" PhaseDriver works on (the planner that owns a PSO3_AI_* phase machine):
 *   +0x18 ptr   vtable (slot 0x1C+4*phase = the phase handlers, 0x3C = on-enter-phase 1, 0x40 = overrun)
 *   +0x1C s16   player/seat number (only used in a log line)
 *   +0x28 s32   the phase the action list wants now
 *   +0x2C s32   the phase being run (8 = idle / none)
 *   +0x30 s32   the previous phase
 *   +0x34 s32   "phase was just entered" flag
 *   +0x38 ptr   the owner of the action list (0 = AI disabled)
 *   +0x3C u32   flags
 *   +0x40 s32   last seen Object_Get108 counter
 */
#include "port.h"
#include "layout.h"

/* r2-relative words that seed a stack Point before its two shorts are overwritten (zero-initialised
 * small data, value 0 in the file; the point's halves are always stored over it). */
#define B3_POINT_SEED_A  0x1CB4u   /* r2 - 0x1CB4: seed of the point in BuildLineSegmentsAndResolveWarp */
#define B3_POINT_SEED_B  0x1CB8u   /* r2 - 0x1CB8: seed of the point in Sim_PlaceCard */
#define B3_SIM_BYTES     0x158     /* size of a sim board allocation */
#define B3_PLAYEROBJ_FLAG3F 0x3F   /* live player object: signed byte read by IsValidPlayerIndex_Thunk */

/* ---- guest functions called from here ---- */
static const u32 K_ContainsShort7        = PSO3_List_ContainsShort7; /* (list, short) -> 1 if the list holds it */
static const u32 K_RecordInit36Minus1    = PSO3_Record_Init36Minus1; /* (list): 36 shorts = -1, count = 0 */
static const u32 K_GetCardGridPos        = PSO3_AI_Sim_GetCardGridPos; /* (battle, card, &x, &y) */
static const u32 K_GetPlayerMoveCap      = PSO3_Battle_GetPlayerMoveCap; /* (battle, player) */
static const u32 K_GetCardMovePoints     = PSO3_Card_GetMovePoints_8027469C; /* (battle, card) */
static const u32 K_BuildLineSegments     = PSO3_AI_BuildLineSegments; /* (sim) */
static const u32 K_ResolveWarpTile       = PSO3_AI_Sim_ResolveWarpTile; /* (sim, &point, 1) */
static const u32 K_GetLivePlayerIndex    = PSO3_CardHandle_GetLivePlayerIndex; /* (battle, card, x, y) */
static const u32 K_GetCardRecordById     = PSO3_CardTable_GetRecordById_Thunk_8022C7C0; /* (card id) -> card definition record */
static const u32 K_SlotStateCopy         = PSO3_CardSlotState_Copy_801EDB50; /* (dest slot, src slot) */
static const u32 K_SlotStateInit         = PSO3_CardSlotState_Init_801DEAC0; /* (slot) */
static const u32 K_SlotCopyAndInit2      = PSO3_CardSlotState_CopyAndInit2; /* (sim, player) */
static const u32 K_BuildOccupancyGrids   = PSO3_AI_Sim_BuildOccupancyGrids; /* (sim) */
static const u32 K_ResolveForPlayerSlot  = PSO3_AbilityCtx_ResolveForPlayerSlot; /* (battle, card, x, y) */
static const u32 K_GridRegionInit        = PSO3_GridRegion_Init; /* (region, 0) */
static const u32 K_GridRegionBuild       = PSO3_GridRegion_BuildFromBoardPassable; /* (region, a, b, c) */
static const u32 K_GridRegionIntersect   = PSO3_GridRegion_Intersect; /* (dest, a, b) */
static const u32 K_GridRegionPopCount    = PSO3_GridRegion_PopCount; /* (region) -> count */
static const u32 K_GridRegionClear       = PSO3_GridRegion_Clear; /* (region) */
static const u32 K_GridRegionSetBit      = PSO3_GridRegion_SetBit; /* (region, x, y) */
static const u32 K_GridRegionUnionOnto   = PSO3_GridRegion_UnionOnto; /* (dest, a, b) */
static const u32 K_GetPlayerTeam         = PSO3_AI_Sim_GetPlayerTeam; /* (sim, player) */
static const u32 K_GetPlayerField28      = PSO3_AI_Sim_GetPlayerField28; /* (sim, player) */
static const u32 K_IsValidPlayerIndex    = PSO3_AI_Sim_IsValidPlayerIndex; /* (player) */
static const u32 K_ObjectGet20D          = PSO3_Object_Get20D; /* (player object) -> value, -1 = none */
static const u32 K_SysAlloc              = PSO3_SysAlloc_8002C654;
static const u32 K_SysFree               = PSO3_SysFree_8002C634;
static const u32 K_GetPlayerObj          = PSO3_Battle_GetPlayerObj_801EC080; /* (player) */
static const u32 K_InitSeatsAndSnapshot  = PSO3_AI_InitSeatsAndSnapshot; /* (sim, player object) */
static const u32 K_AllocSeatAndCopy      = PSO3_AI_AllocSeatAndCopy; /* (sim, player object, 0, 0) */
static const u32 K_ConstructArray        = SDK___construct_array; /* (array, ctor, dtor, elemSize, count) */
static const u32 K_GridRegionCtor        = PSO3_GridRegion_Init_Thunk; /* the constructor handed to __construct_array */
static const u32 K_CreateAndSnapshot     = PSO3_TCardRulerStat_CreateAndSnapshot; /* (player object, 0) -> TCardRulerStat */
static const u32 K_MarkForDelete         = PSO3_UIObject_MarkForDelete_80017B74; /* (ui object) */
static const u32 K_DeleteAndFree2        = PSO3_Object_DeleteAndFree2; /* (sim, 0) */
static const u32 K_FindActiveViaThunk2   = PSO3_ActionList_FindActiveViaThunk2; /* (ai) -> phase 0..8 */
static const u32 K_IsNewPhase            = PSO3_AI_IsNewPhase; /* (ai) */
static const u32 K_IsEnabled             = PSO3_AI_IsEnabled; /* (ai) -> ai[+0x38] */
static const u32 K_FindActiveThunk2      = PSO3_ActionList_FindActive_Thunk2; /* (ai) -> active action */
static const u32 K_ObjectGet108          = PSO3_Object_Get108; /* (obj) -> obj[+0x108] */
static const u32 K_CallActiveVf78        = PSO3_ActionList_CallActiveVf78; /* (action list owner) */
static const u32 K_CommitPhaseEntry      = PSO3_AI_CommitPhaseEntry; /* (ai) */
static const u32 K_OSReport              = SDK_OSReport;

static const u32 K_PlayerObjTable        = G_PLAYER_TABLE; /* 4 pointers: the live player objects */
static const u32 K_PhaseOverrunFmt       = G_PHASE_OVERRUN_FMT; /* OSReport format string */

/* ---- sim board layout ---- */
enum {
    B3_SIM_SEAT        = 0x04,
    B3_SIM_PLAYERS     = 0x10,     /* ptr to the player records */
    B3_SIM_GRIDS       = 0x18,     /* 3 GridRegions of B3_GRID_SIZE */
    B3_SIM_BATTLE      = 0xD8,     /* TCardRulerStat snapshot */
    B3_SIM_SEG_COUNT   = 0xDC,
    B3_SIM_SEG_DATA    = 0xE0,
    B3_SIM_VALUE_LISTS = 0x00,     /* 4 value lists of 0x50 bytes at the START of a "value-list block" */
    B3_SIM_VALUE_COUNT = 0x140,    /* ... and their entry count (ResetFour / ScanSimEntries) */
    B3_GRID_SIZE       = 0x40,
    B3_GRID_UNION      = 0x98,     /* sim + 0x18 + 2*0x40 */
    B3_GRID_TEAM1      = 0x58,
    B3_GRID_TEAM0      = 0x18,
};

/* a value list: 36 shorts, entry count at +0x48 (PSO3_Record_Init36Minus1) */
enum { B3_LIST_STRIDE = 0x50, B3_LIST_COUNT = 0x48, B3_LIST_MAX = 0x24, B3_LIST_ENTRIES = 4 };

/* a player record inside the sim (4 of them) */
enum {
    B3_PLAYER_STRIDE   = 0x175C,
    B3_PR_FIELD28      = 0x28,
    B3_PR_TEAM         = 0x2C,
    B3_PR_SLOTS        = 0x30,     /* 16 card slots of B3_SLOT_SIZE; slot 0 is the hero/SC */
    B3_PR_SLOT0_ID     = 0x38,     /* slot 0 + 8 */
    B3_PR_SLOT0_FLAGS  = 0x54,     /* slot 0 + 0x24 */
    B3_PR_SLOT0_X      = 0x49,     /* slot 0 + 0x19 */
    B3_PR_SLOT0_Y      = 0x4A,     /* slot 0 + 0x1A */
    B3_PR_FOLLOWERS    = 0x244,    /* the 8 follower slots (slot index 7..14 in the 16 array) */
    B3_PR_SLOT14       = 0x458,    /* the temporary placement slot */
    B3_PR_SLOT15       = 0x4A4,    /* the special (type 5) card slot */
};

/* a card slot state (PSO3_CardSlotState) */
enum {
    B3_SLOT_SIZE       = 0x4C,
    B3_SLOT_OWNER      = 0x00,     /* s8 player index */
    B3_SLOT_KIND       = 0x01,     /* s8 */
    B3_SLOT_CARD_ID    = 0x06,     /* s16 */
    B3_SLOT_ID         = 0x08,     /* s16 instance id, -1 = empty */
    B3_SLOT_X          = 0x19,     /* s8 */
    B3_SLOT_Y          = 0x1A,     /* s8 */
    B3_SLOT_FLAGS      = 0x24,
    B3_SLOT_FLAG_DEAD  = 0x02,
    B3_SLOT_FLAG_MOVED = 0x80,
    B3_REC_KIND        = 0x44,     /* card definition record: card kind byte */
};

/* ---- AI object layout ---- */
enum {
    B3_AI_VTABLE       = 0x18,
    B3_AI_PLAYER       = 0x1C,
    B3_AI_WANTED_PHASE = 0x28,
    B3_AI_PHASE        = 0x2C,
    B3_AI_PREV_PHASE   = 0x30,
    B3_AI_NEW_PHASE    = 0x34,
    B3_AI_OWNER        = 0x38,
    B3_AI_FLAGS        = 0x3C,
    B3_AI_LAST_COUNTER = 0x40,
    B3_AI_PHASE_NONE   = 8,
    B3_VT_ON_ENTER     = 0x3C,
    B3_VT_PHASE0       = 0x1C,
    B3_VT_OVERRUN      = 0x40,
};

/* call virtual function `slot` of object `obj` (vtable at obj+0x18) with obj as the only argument */
static u32 ai_vcall(CPUState* ctx, u32 obj, u32 slot) {
    const u32 vtable = g_u32(ctx, obj + B3_AI_VTABLE);
    return guest_call(ctx, g_u32(ctx, vtable + slot), obj);
}

/* ---------------------------------------------------------------------------------------------
 * 0x80259EF0 PSO3_AI_ScanSimEntries (27 ins, loops): (sim, id) -> 1 if any of the sim's value lists
 * (count at sim[+0x140], 0x50 bytes each) contains the short `id`, else 0. The count is re-read each pass.
 */
void port_AI_ScanSimEntries(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], id = ctx->gpr[4];
    s32 i = 0;
    while (i < g_s32(ctx, sim + B3_SIM_VALUE_COUNT)) {
        if (guest_call(ctx, K_ContainsShort7, sim + (u32)i * B3_LIST_STRIDE, id) != 0) {
            ctx->gpr[3] = 1;
            return;
        }
        i++;
    }
    ctx->gpr[3] = 0;
}

/* 0x80259F5C PSO3_AI_Sim_ResetFour (20 ins, loops): (sim) empties the four 0x50-byte value lists
 * at sim+0, and sets the count at sim[+0x140] to 0. */
void port_AI_Sim_ResetFour(CPUState* ctx) {
    const u32 sim = ctx->gpr[3];
    for (u32 i = 0; i < B3_LIST_ENTRIES; i++)
        guest_call(ctx, K_RecordInit36Minus1, sim + i * B3_LIST_STRIDE);
    g_w32(ctx, sim + B3_SIM_VALUE_COUNT, 0);
}

/* 0x80259FE8 PSO3_AI_AppendSimValues (19 ins, loops): (list, shorts, count) appends `count` shorts
 * to the value list (36 max, entry count at list[+0x48]). Returns 1, or 0 as soon as the list is full
 * (the entries stored before that stay). count <= 0 appends nothing and returns 1. */
void port_AI_AppendSimValues(CPUState* ctx) {
    const u32 list = ctx->gpr[3], src = ctx->gpr[4];
    const s32 count = (s32)ctx->gpr[5];
    u32 srcOff = 0;
    for (s32 k = 0; k < count; k++) {
        const s32 n = g_s32(ctx, list + B3_LIST_COUNT);
        if (n >= B3_LIST_MAX) { ctx->gpr[3] = 0; return; }
        g_w16(ctx, list + ((u32)n << 1), (u32)g_s16(ctx, src + srcOff));
        srcOff += 2;
        g_w32(ctx, list + B3_LIST_COUNT, (u32)(g_s32(ctx, list + B3_LIST_COUNT) + 1));
    }
    ctx->gpr[3] = 1;
}

/* 0x8025A060 PSO3_AI_Sim_GetCardGridPos_Thunk (9 ins): (sim, card, &x, &y) -> GetCardGridPos on
 * the sim's battle snapshot (sim[+0xD8]); returns its result (1 = on a valid square). */
void port_AI_Sim_GetCardGridPos_Thunk(CPUState* ctx) {
    const u32 sim = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, K_GetCardGridPos, g_u32(ctx, sim + B3_SIM_BATTLE),
                             ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
}

/* 0x8025A084 PSO3_AI_GetEffectiveMoveRange (25 ins): (sim, slot) -> min(the owner's move cap,
 * the card's move points). Both come from the battle snapshot; signed compare. */
void port_AI_GetEffectiveMoveRange(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], slot = ctx->gpr[4];
    const s32 owner = g_s8(ctx, slot + B3_SLOT_OWNER);
    const s32 cap = (s32)guest_call(ctx, K_GetPlayerMoveCap, g_u32(ctx, sim + B3_SIM_BATTLE), (u32)owner);
    const s32 points = (s32)guest_call(ctx, K_GetCardMovePoints, g_u32(ctx, sim + B3_SIM_BATTLE),
                                       (u32)g_s16(ctx, slot + B3_SLOT_ID));
    ctx->gpr[3] = (u32)(points > cap ? cap : points);
}

/* 0x8025A1B0 PSO3_AI_Sim_FindCardSlotById (23 ins, loops): (sim, id) -> address of the first card
 * slot whose instance id (s16 at +8) equals the short `id`, scanning the 16 slots of each of the 4
 * player records in order; 0 when not found or id == -1. */
void port_AI_Sim_FindCardSlotById(CPUState* ctx) {
    const u32 sim = ctx->gpr[3];
    const s32 id = (int16_t)ctx->gpr[4];
    if (id == -1) { ctx->gpr[3] = 0; return; }
    u32 rec = g_u32(ctx, sim + B3_SIM_PLAYERS);
    for (s32 p = 0; p < 4; p++) {
        u32 slot = rec + B3_PR_SLOTS;
        for (int i = 0; i < 16; i++) {
            if (g_s16(ctx, slot + B3_SLOT_ID) == id) { ctx->gpr[3] = slot; return; }
            slot += B3_SLOT_SIZE;
        }
        rec += B3_PLAYER_STRIDE;
    }
    ctx->gpr[3] = 0;
}

/* 0x8025A2F4 PSO3_AI_BuildLineSegmentsAndResolveWarp (35 ins): (sim, slot, x, y) rebuilds the sim's
 * warp line segments, resolves the warp tile for the point (x, y), stores the result into the slot's
 * grid position (+0x19, +0x1A), marks the slot as moved (flag 0x80) and returns
 * GetLivePlayerIndex(battle, slot id, x', y') where (x', y') is the resolved point. */
void port_AI_BuildLineSegmentsAndResolveWarp(CPUState* ctx) {
    enum { FRAME = 0x30, POINT = 8 };
    const u32 sim = ctx->gpr[3], slot = ctx->gpr[4], x = ctx->gpr[5], y = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const s32 slotId = g_s16(ctx, slot + B3_SLOT_ID);

    guest_call(ctx, K_BuildLineSegments, sim, slot, x, y);
    g_w32(ctx, sp + POINT, g_u32(ctx, GUEST_R2 - B3_POINT_SEED_A));  /* the point starts from a constant ... */
    g_w16(ctx, sp + POINT, x);                               /* ... both halves are then overwritten */
    g_w16(ctx, sp + POINT + 2, y);
    guest_call(ctx, K_ResolveWarpTile, sim, sp + POINT, 1);
    const s32 rx = g_s16(ctx, sp + POINT);
    const s32 ry = g_s16(ctx, sp + POINT + 2);
    g_w8(ctx, slot + B3_SLOT_X, (u32)rx);
    g_w8(ctx, slot + B3_SLOT_Y, (u32)ry);
    g_w32(ctx, slot + B3_SLOT_FLAGS, g_u32(ctx, slot + B3_SLOT_FLAGS) | B3_SLOT_FLAG_MOVED);
    ctx->gpr[3] = guest_call(ctx, K_GetLivePlayerIndex, g_u32(ctx, sim + B3_SIM_BATTLE),
                             (u32)slotId, (u32)rx, (u32)ry);
    port_frame_leave(ctx, FRAME);
}

/* 0x8025A380 PSO3_AI_Sim_PlaceCard (70 ins): (sim, slot, x, y) puts the card of `slot` onto the
 * sim board at tile (x, y). Only for slot kinds 1..6. A type-5 card is copied into slot 15 of player
 * `x`'s record (the argument is used as a player index here, as in the original); any other card
 * has its warp resolved first and is copied into slot 14 of the slot's owner. Then the slot is
 * reset, the owner's slots re-derived, the occupancy grids rebuilt and the ability context resolved. */
void port_AI_Sim_PlaceCard(CPUState* ctx) {
    enum { FRAME = 0x30, POINT = 8 };
    const u32 sim = ctx->gpr[3], slot = ctx->gpr[4], a = ctx->gpr[5], b = ctx->gpr[6];
    const s32 kind = g_s8(ctx, slot + B3_SLOT_KIND);
    const s32 slotId = g_s16(ctx, slot + B3_SLOT_ID);
    if (kind < 1 || kind >= 7) return;

    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 record = guest_call(ctx, K_GetCardRecordById, (u32)g_s16(ctx, slot + B3_SLOT_CARD_ID));
    const int special = g_u8(ctx, record + B3_REC_KIND) == 5;
    const u32 owner = (u32)g_s8(ctx, slot + B3_SLOT_OWNER);
    const u32 players = g_u32(ctx, sim + B3_SIM_PLAYERS);
    const u32 ownerRec = players + owner * B3_PLAYER_STRIDE;

    if (special) {
        guest_call(ctx, K_SlotStateCopy, players + a * B3_PLAYER_STRIDE + B3_PR_SLOT15, slot);
    } else {
        guest_call(ctx, K_BuildLineSegments, sim, slot, a, b);
        g_w32(ctx, sp + POINT, g_u32(ctx, GUEST_R2 - B3_POINT_SEED_B));
        g_w16(ctx, sp + POINT, a);
        g_w16(ctx, sp + POINT + 2, b);
        guest_call(ctx, K_ResolveWarpTile, sim, sp + POINT, 1);
        const s32 ry = g_s16(ctx, sp + POINT + 2);
        const s32 rx = g_s16(ctx, sp + POINT);
        g_w8(ctx, slot + B3_SLOT_X, (u32)rx);
        g_w8(ctx, slot + B3_SLOT_Y, (u32)ry);
        guest_call(ctx, K_SlotStateCopy, ownerRec + B3_PR_SLOT14, slot);
    }
    guest_call(ctx, K_SlotStateInit, slot);
    guest_call(ctx, K_SlotCopyAndInit2, sim, owner);
    guest_call(ctx, K_BuildOccupancyGrids, sim);
    guest_call(ctx, K_ResolveForPlayerSlot, g_u32(ctx, sim + B3_SIM_BATTLE), (u32)slotId, a, b);
    port_frame_leave(ctx, FRAME);
}

/* 0x8025A6CC PSO3_AI_Sim_EvalAreaOverlap (33 ins): (sim, a, b, c, team) -> number of grid squares
 * both in the board-passable region built from (a, b, c) and in the sim's occupancy grid of `team`
 * (sim + 0x18 + team*0x40). */
void port_AI_Sim_EvalAreaOverlap(CPUState* ctx) {
    enum { FRAME = 0xA0, REGION_A = 0x48, REGION_B = 0x08 };
    const u32 sim = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5], c = ctx->gpr[6], team = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, FRAME);
    guest_call(ctx, K_GridRegionInit, sp + REGION_A, 0);
    guest_call(ctx, K_GridRegionInit, sp + REGION_B, 0);
    guest_call(ctx, K_GridRegionBuild, sp + REGION_A, a, b, c);
    guest_call(ctx, K_GridRegionIntersect, sp + REGION_B, sp + REGION_A, sim + B3_SIM_GRIDS + (team << 6));
    ctx->gpr[3] = guest_call(ctx, K_GridRegionPopCount, sp + REGION_B);
    port_frame_leave(ctx, FRAME);
}

/* 0x8025A750 PSO3_AI_Sim_GetCardSlot (29 ins): (sim, player, n) -> address of card slot `n` of the
 * player's record: n == 0 is the hero slot (record+0x30), n >= 1 is slot index n+6 (the followers
 * at record+0x244...). 0 if the player index is invalid. */
void port_AI_Sim_GetCardSlot(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], player = ctx->gpr[4], n = ctx->gpr[5];
    if (guest_call(ctx, K_IsValidPlayerIndex, player) == 0) { ctx->gpr[3] = 0; return; }
    const s32 idx = (int16_t)player;
    u32 slot = g_u32(ctx, sim + B3_SIM_PLAYERS) + (u32)idx * B3_PLAYER_STRIDE + B3_PR_SLOTS;
    if (n != 0) slot += (n + 6) * B3_SLOT_SIZE;
    ctx->gpr[3] = slot;
}

/* 0x8025A7C4 PSO3_AI_Sim_CountLiveCards (40 ins, loops): (sim, player) -> how many of the player's
 * cards are on the board: 0 if the index is invalid or the hero slot carries flag 2, else
 * (hero id != -1) + number of the 8 follower slots whose id != -1. */
void port_AI_Sim_CountLiveCards(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], player = ctx->gpr[4];
    if (guest_call(ctx, K_IsValidPlayerIndex, player) == 0) { ctx->gpr[3] = 0; return; }
    const u32 rec = g_u32(ctx, sim + B3_SIM_PLAYERS) + (u32)(int16_t)player * B3_PLAYER_STRIDE;
    u32 count = 0;
    if (g_u32(ctx, rec + B3_PR_SLOT0_FLAGS) & B3_SLOT_FLAG_DEAD) { ctx->gpr[3] = 0; return; }
    if (g_s16(ctx, rec + B3_PR_SLOT0_ID) != -1) count = 1;
    for (u32 i = 0; i < 8; i++)
        if (g_s16(ctx, rec + B3_PR_FOLLOWERS + i * B3_SLOT_SIZE + B3_SLOT_ID) != -1) count++;
    ctx->gpr[3] = count;
}

/* 0x8025A864 PSO3_AI_Sim_PlayerIsTeamZero (14 ins): (sim, player) -> -1 if the player's team is -1
 * (invalid player), else 1 if team == 0, else 0. */
void port_AI_Sim_PlayerIsTeamZero(CPUState* ctx) {
    const u32 team = guest_call(ctx, K_GetPlayerTeam, ctx->gpr[3], ctx->gpr[4]);
    ctx->gpr[3] = team == 0xFFFFFFFFu ? 0xFFFFFFFFu : (team == 0 ? 1u : 0u);
}

/* 0x8025A89C PSO3_AI_Sim_GetPlayerTeam (22 ins): (sim, player) -> the player record's team (+0x2C),
 * or -1 for an invalid player index. */
void port_AI_Sim_GetPlayerTeam(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], player = ctx->gpr[4];
    if (guest_call(ctx, K_IsValidPlayerIndex, player) == 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
    ctx->gpr[3] = g_u32(ctx, g_u32(ctx, sim + B3_SIM_PLAYERS) + (u32)(int16_t)player * B3_PLAYER_STRIDE + B3_PR_TEAM);
}

/* 0x8025A8F4 PSO3_AI_Sim_GetPlayerField28 (22 ins): (sim, player) -> the player record's word at
 * +0x28, or -1 for an invalid player index. */
void port_AI_Sim_GetPlayerField28(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], player = ctx->gpr[4];
    if (guest_call(ctx, K_IsValidPlayerIndex, player) == 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
    ctx->gpr[3] = g_u32(ctx, g_u32(ctx, sim + B3_SIM_PLAYERS) + (u32)(int16_t)player * B3_PLAYER_STRIDE + B3_PR_FIELD28);
}

/* 0x8025A94C PSO3_AI_Sim_IsValidPlayerIndex_Thunk (22 ins): (player) -> the signed byte at +0x3F of
 * the live player object of that index, or 0 when the index is not a live player. */
void port_AI_Sim_IsValidPlayerIndex_Thunk(CPUState* ctx) {
    const u32 player = ctx->gpr[3];
    if (guest_call(ctx, K_IsValidPlayerIndex, player) == 0) { ctx->gpr[3] = 0; return; }
    const u32 obj = g_u32(ctx, K_PlayerObjTable + ((u32)(int16_t)player << 2));
    ctx->gpr[3] = (u32)g_s8(ctx, obj + B3_PLAYEROBJ_FLAG3F);
}

/* 0x8025A9A4 PSO3_AI_Sim_IsValidPlayerIndex (26 ins): (player) -> 1 if the short is 0..3, the live
 * player object table has an object for it and that object's PSO3_Object_Get20D is not -1; else 0. */
void port_AI_Sim_IsValidPlayerIndex(CPUState* ctx) {
    const s32 player = (int16_t)ctx->gpr[3];
    if (player < 0 || player >= 4) { ctx->gpr[3] = 0; return; }
    const u32 obj = g_u32(ctx, K_PlayerObjTable + ((u32)player << 2));
    if (obj == 0) { ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = guest_call(ctx, K_ObjectGet20D, obj) == 0xFFFFFFFFu ? 0u : 1u;
}

/* 0x8025AA0C PSO3_AI_Sim_IsValidPlayerIndex_Thunk2 (17 ins): (sim, player) stores the player index
 * (sign-extended) into sim[+4] (the AI seat) when it is a valid player index; otherwise nothing. */
void port_AI_Sim_IsValidPlayerIndex_Thunk2(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], player = ctx->gpr[4];
    if (guest_call(ctx, K_IsValidPlayerIndex, player) != 0)
        g_w32(ctx, sim + B3_SIM_SEAT, (u32)(int16_t)player);
}

/* 0x8025AA50 PSO3_AI_Sim_BuildOccupancyGrids (72 ins, loops): (sim) clears the three grids at
 * sim+0x18 (team 0, team 1, spare), then for each valid player (0..3) with team 0 or 1 sets, in
 * that team's grid, the bit of the hero's tile and - if the player's field28 == 1 - the tiles of
 * its 8 follower slots that hold a card. Finally the union of the grids goes to sim+0x98.
 * Quirk kept from the original: a player whose hero slot has flag 2 makes the whole function return
 * right there (the union is not built). */
void port_AI_Sim_BuildOccupancyGrids(CPUState* ctx) {
    const u32 sim = ctx->gpr[3];
    for (u32 i = 0; i < 3; i++)
        guest_call(ctx, K_GridRegionClear, sim + B3_SIM_GRIDS + i * B3_GRID_SIZE);

    for (s32 player = 0; (int16_t)player < 4; player++) {
        const s32 team = (s32)guest_call(ctx, K_GetPlayerTeam, sim, (u32)player);
        if (team == -1 || team >= 2) continue;
        const u32 rec = g_u32(ctx, sim + B3_SIM_PLAYERS) + (u32)(int16_t)player * B3_PLAYER_STRIDE;
        const u32 grid = sim + (((u32)team << 6) + B3_SIM_GRIDS);
        if (g_u32(ctx, rec + B3_PR_SLOT0_FLAGS) & B3_SLOT_FLAG_DEAD) return;
        guest_call(ctx, K_GridRegionSetBit, grid, (u32)g_s8(ctx, rec + B3_PR_SLOT0_X),
                   (u32)g_s8(ctx, rec + B3_PR_SLOT0_Y));
        if (guest_call(ctx, K_GetPlayerField28, sim, (u32)player) != 1) continue;
        u32 slot = rec + B3_PR_FOLLOWERS;
        for (u32 i = 0; i < 8; i++, slot += B3_SLOT_SIZE) {
            if (g_s16(ctx, slot + B3_SLOT_ID) == -1) continue;
            guest_call(ctx, K_GridRegionSetBit, grid, (u32)g_s8(ctx, slot + B3_SLOT_X),
                       (u32)g_s8(ctx, slot + B3_SLOT_Y));
        }
    }
    guest_call(ctx, K_GridRegionUnionOnto, sim + B3_GRID_UNION, sim + B3_GRID_TEAM0, sim + B3_GRID_TEAM1);
}

/* 0x8025AB70 PSO3_AI_BoardSim_Create (23 ins): (player) allocates a 0x158 byte sim board, fills it
 * from the player's object (InitSeatsAndSnapshot) and builds its occupancy grids. Returns the board
 * (0 if the allocation failed - the original still calls BuildOccupancyGrids(0) then). */
void port_AI_BoardSim_Create(CPUState* ctx) {
    const u32 player = ctx->gpr[3];
    u32 sim = guest_call(ctx, K_SysAlloc, B3_SIM_BYTES);
    if (sim != 0) {
        const u32 obj = guest_call(ctx, K_GetPlayerObj, (u32)(int16_t)player);
        sim = guest_call(ctx, K_InitSeatsAndSnapshot, sim, obj);
    }
    guest_call(ctx, K_BuildOccupancyGrids, sim);
    ctx->gpr[3] = sim;
}

/* 0x8025ABCC PSO3_AI_BoardSim_Release (24 ins): (sim, free) tears a sim board down: marks its
 * snapshot object for deletion and clears the pointer, deletes the board's own allocations, and
 * frees the board itself when `free` (a short) is > 0. A null board does nothing. Returns sim. */
void port_AI_BoardSim_Release(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], freeIt = ctx->gpr[4];
    if (sim != 0) {
        guest_call(ctx, K_MarkForDelete, g_u32(ctx, sim + B3_SIM_BATTLE));
        g_w32(ctx, sim + B3_SIM_BATTLE, 0);
        guest_call(ctx, K_DeleteAndFree2, sim, 0);
        if ((int16_t)freeIt > 0) guest_call(ctx, K_SysFree, sim);
    }
    ctx->gpr[3] = sim;
}

/* 0x8025AC2C PSO3_AI_InitSeatsAndSnapshot (26 ins): (sim, player object) copies the seats
 * (AllocSeatAndCopy), constructs the 3 GridRegion bitmaps at sim+0x18, and stores a fresh
 * TCardRulerStat snapshot of the object in sim[+0xD8]. Returns sim. */
void port_AI_InitSeatsAndSnapshot(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], obj = ctx->gpr[4];
    guest_call(ctx, K_AllocSeatAndCopy, sim, obj, 0, 0);
    guest_call(ctx, K_ConstructArray, sim + B3_SIM_GRIDS, K_GridRegionCtor, 0, B3_GRID_SIZE, 3);
    g_w32(ctx, sim + B3_SIM_BATTLE, guest_call(ctx, K_CreateAndSnapshot, obj, 0));
    ctx->gpr[3] = sim;
}

/* 0x8025ADF0 PSO3_AI_Ctx_HasFlag (5 ins): (ai, mask) -> 1 if any bit of mask is set in ai[+0x3C]. */
void port_AI_Ctx_HasFlag(CPUState* ctx) {
    ctx->gpr[3] = (g_u32(ctx, ctx->gpr[3] + B3_AI_FLAGS) & ctx->gpr[4]) != 0;
}

/* 0x8025AE78 PSO3_AI_IsNewPhase (6 ins): (ai) -> 1 if the previous phase (+0x30) differs from the
 * wanted phase (+0x28). */
void port_AI_IsNewPhase(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    ctx->gpr[3] = (g_u32(ctx, ai + B3_AI_PREV_PHASE) - g_u32(ctx, ai + B3_AI_WANTED_PHASE)) != 0;
}

/* 0x8025AE90 PSO3_AI_CommitPhaseEntry (23 ins): (ai) asks the action list which phase it wants
 * (+0x28 = FindActiveViaThunk2). If that phase, the running phase (+0x2C) are both real (not 8)
 * and different, the running phase becomes the previous one (+0x30) and +0x2C is set to idle (8). */
void port_AI_CommitPhaseEntry(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];
    g_w32(ctx, ai + B3_AI_WANTED_PHASE, guest_call(ctx, K_FindActiveViaThunk2, ai));
    const u32 wanted = g_u32(ctx, ai + B3_AI_WANTED_PHASE);
    ctx->gpr[3] = wanted;
    if (wanted == B3_AI_PHASE_NONE) return;
    const u32 running = g_u32(ctx, ai + B3_AI_PHASE);
    if (running == B3_AI_PHASE_NONE || wanted == running) return;
    g_w32(ctx, ai + B3_AI_PREV_PHASE, running);
    g_w32(ctx, ai + B3_AI_PHASE, B3_AI_PHASE_NONE);
}

/* 0x8025AF90 PSO3_AI_PhaseDriver (145 ins, indirect calls): (ai) the per-frame phase machine.
 *  - AI disabled (ai[+0x38] == 0): drop the running phase (prev = running, running = 8).
 *  - otherwise read the action list's counter (Object_Get108); if it changed and went UP, log it
 *    (OSReport) and call vtable slot 0x40; remember it. A counter above 5 ends the phase at once.
 *  - else commit the wanted phase (CommitPhaseEntry); when idle, adopt the wanted phase and flag
 *    whether it is new; call slot 0x3C when a new phase 1 starts; then run phase handler
 *    (vtable slot 0x1C + 4*phase, phase 0..7; any other value counts as "finished"). A non-zero
 *    result ends the phase (prev = running, running = 8) and notifies the action list (Vf78).
 * Host-side effect: OSReport (log only). The phase handlers are virtual game code. */
void port_AI_PhaseDriver(CPUState* ctx) {
    const u32 ai = ctx->gpr[3];

    if (guest_call(ctx, K_IsEnabled, ai) == 0) {
        const u32 running = g_u32(ctx, ai + B3_AI_PHASE);
        if (running != B3_AI_PHASE_NONE) {
            g_w32(ctx, ai + B3_AI_PREV_PHASE, running);
            g_w32(ctx, ai + B3_AI_PHASE, B3_AI_PHASE_NONE);
        }
        return;
    }

    u32 overrun = 0;
    const u32 active = guest_call(ctx, K_FindActiveThunk2, ai);
    const s32 counter = (s32)guest_call(ctx, K_ObjectGet108, active);
    const s32 last = g_s32(ctx, ai + B3_AI_LAST_COUNTER);
    if (last != counter) {
        if (counter > last) {
            guest_call(ctx, K_OSReport, K_PhaseOverrunFmt, (u32)g_s16(ctx, ai + B3_AI_PLAYER));
            ai_vcall(ctx, ai, B3_VT_OVERRUN);
        }
        g_w32(ctx, ai + B3_AI_LAST_COUNTER, (u32)counter);
    }
    if (counter > 5) overrun = 1;

    if (overrun != 0) {
        g_w32(ctx, ai + B3_AI_PREV_PHASE, g_u32(ctx, ai + B3_AI_PHASE));
        g_w32(ctx, ai + B3_AI_PHASE, B3_AI_PHASE_NONE);
        guest_call(ctx, K_CallActiveVf78, guest_call(ctx, K_IsEnabled, ai));
        return;
    }

    guest_call(ctx, K_CommitPhaseEntry, ai);
    if (g_u32(ctx, ai + B3_AI_PHASE) == B3_AI_PHASE_NONE) {
        g_w32(ctx, ai + B3_AI_PHASE, g_u32(ctx, ai + B3_AI_WANTED_PHASE));
        g_w32(ctx, ai + B3_AI_NEW_PHASE, guest_call(ctx, K_IsNewPhase, ai));
    }
    const u32 phase = g_u32(ctx, ai + B3_AI_PHASE);
    if (phase == B3_AI_PHASE_NONE) return;
    if (g_u32(ctx, ai + B3_AI_NEW_PHASE) != 0 && phase == 1)
        ai_vcall(ctx, ai, B3_VT_ON_ENTER);

    const u32 current = g_u32(ctx, ai + B3_AI_PHASE);
    u32 finished = 1;
    if (current <= 7)
        finished = ai_vcall(ctx, ai, B3_VT_PHASE0 + 4 * current);
    g_w32(ctx, ai + B3_AI_NEW_PHASE, 0);
    if (finished != 0) {
        g_w32(ctx, ai + B3_AI_PREV_PHASE, g_u32(ctx, ai + B3_AI_PHASE));
        g_w32(ctx, ai + B3_AI_PHASE, B3_AI_PHASE_NONE);
        guest_call(ctx, K_CallActiveVf78, guest_call(ctx, K_IsEnabled, ai));
    }
}
