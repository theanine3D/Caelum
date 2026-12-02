/* ai_b2.c - readable ports of ten Episode III AI-planner helpers (0x80258228 .. 0x80259AA0).
 *
 * These are the board-search helpers of the AI planner: the seat/state copy that starts a
 * simulation, the threat and cost (flood-fill) maps over the 16x16 board, the warp-tile lookup,
 * and the enumeration of the targets an action could pick. See port.h for the rules of a port.
 * Every address constant is file-local (static const) so other drafts may define the same names. */
#include "port.h"

/* ---- game functions called from here ---- */
static const u32 K_memset                  = SDK_memset; /* (p, byte, n) */
static const u32 K_memmove                 = SDK_memmove; /* (dst, src, n) */
static const u32 K_OperatorNew             = PSO3_OperatorNew_800A5494; /* (size) -> block */
static const u32 K_SysAlloc                = PSO3_SysAlloc_8002C654; /* (size) -> block */
static const u32 K_GetRuleByte5            = PSO3_Battle_GetRuleByte5; /* () -> signed byte 5 of the battle rules */
static const u32 K_Card_GetSeatIndex       = PSO3_Card_GetSeatIndex_801DD2DC;
static const u32 K_CopyPlayerBlock         = PSO3_AI_CopyPlayerBlock; /* (dst, src) copies one 0x175C player block */
static const u32 K_Struct110_Copy          = PSO3_Struct110_Copy; /* (dst, src) */
static const u32 K_Board_IsValidSquare     = PSO3_Board_IsValidSquare; /* (board, x, y) */
static const u32 K_Board_GetSquareType     = PSO3_Board_GetSquareType; /* (board, x, y) -> s8, 1 = walkable */
static const u32 K_Board_IsPassable        = PSO3_Board_IsPassable; /* (x, y) */
static const u32 K_CostMap_Fill            = PSO3_CostMap_Fill; /* (map, byte) memset 0x100 */
static const u32 K_GridRegion_TestAnyBit   = PSO3_GridRegion_TestAnyBit; /* (region, row) */
static const u32 K_GridRegion_TestBit      = PSO3_GridRegion_TestBit; /* (region, x, y) */
static const u32 K_GridRegion_TestBitAt    = PSO3_GridRegion_TestBitAt; /* (sim, n, &a, &b, &flag) -> found */
static const u32 K_BuildLineSegments       = PSO3_AI_BuildLineSegments;
static const u32 K_BuildCostMap            = PSO3_AI_BuildCostMap;
static const u32 K_ResolveWarpTile         = PSO3_AI_Sim_ResolveWarpTile;
static const u32 K_Sim_ResetFour           = PSO3_AI_Sim_ResetFour; /* (values) */
static const u32 K_CardHandle_GetPlayerIdx = PSO3_CardHandle_GetPlayerIndex_80230910; /* (card handle) -> player index */
static const u32 K_Obj_GetD8               = PSO3_Obj_GetD8; /* (sim) -> battle context */
static const u32 K_BattleCtx_FindCardEntry = PSO3_BattleCtx_FindCardEntry; /* (battle ctx, card handle) -> entry */
static const u32 K_Sim_GetCardSlot         = PSO3_AI_Sim_GetCardSlot; /* (sim, player, 0) */
static const u32 K_ActionCtx_PrepareExec   = PSO3_ActionCtx_PrepareExec_801E50A4; /* (action ctx) */
static const u32 K_Record64_InitMinus1     = PSO3_Record64_InitMinus1; /* (action ctx) */
static const u32 K_ActionCtx_Copy          = PSO3_ActionCtx_Copy_801E23B4; /* (dst, src) */
static const u32 K_AbilityCtx_GetRecordById = PSO3_AbilityCtx_GetRecordById;
static const u32 K_Card_ComputeValidTargets = PSO3_Card_ComputeValidTargets; /* (bctx, act, targets, counts, totals, &groups) */
static const u32 K_Battle_ValidateAttack   = PSO3_Battle_ValidateAttack; /* (bctx, act) */
static const u32 K_Sim_GetPlayerField28    = PSO3_AI_Sim_GetPlayerField28; /* (sim, player) */
static const u32 K_TeamSlots_FindIndexById = PSO3_TeamSlots_FindIndexById; /* (bctx, card handle) -> s16 or -1 */
static const u32 K_Card_ComputeEffect      = PSO3_Card_ComputeEffect; /* (bctx, act, result act) */
static const u32 K_AppendSimValues         = PSO3_AI_AppendSimValues; /* (dst, s16 list, count) */

/* ---- game data ---- */
static const u32 K_Board         = G_GAME_BOARD_DIMS; /* board: s16 width at +0, s16 height at +2 */
static const u32 K_AiTables      = G_RANGE_START_TABLE; /* ring-offset descriptor: word 0 = first table index, +0xC = count */
static const u32 K_RingCounts    = G_RING_COUNTS; /* word[]: how many offsets lie on ring 0, 1, 2 ... */
static const u32 K_RingOffsets   = G_OFFSET_TABLE; /* s16 (dx, dy) pairs, indexed by 4 * K_AiTables word 0 */
static const u32 K_BfsQueue      = G_BFS_QUEUE; /* ring queue of 100 (s16 x, s16 y) entries for BuildCostMap */
static const u32 K_BfsQueueEnd   = 0x190u;      /* byte size of that queue */
static const u32 K_SeatBlockSize = 0x175Cu;     /* one player block of a simulation seat */
static const u32 K_MoveHistory   = G_MOVE_HISTORY; /* 8 records of 12 bytes (a shifting history) */
static const u32 K_ResetPairs    = G_RESET_PAIRS; /* 0x40 records of 8 bytes cleared at start */

/* ---- field offsets of the objects these functions touch ---- */
/* game board dimensions (K_Board): two halfwords */
enum { BOARD_DIM_A = 0x0, BOARD_DIM_B = 0x2 };
/* AI simulation state ("sim"), filled by AllocSeatAndCopy */
enum {
    AISIM_BLOCK_ALLOC = 0x00,   /* operator-new block we allocated (0 if the caller gave buffers) */
    AISIM_SEAT_INDEX  = 0x04,   /* seat index of the seat object */
    AISIM_SEAT_VALUE  = 0x08,   /* result of the seat object's virtual slot 0x18 */
    AISIM_RULE_BYTE5  = 0x0C,   /* battle rule byte 5 */
    AISIM_PLAYER_BLOCKS = 0x10, /* pointer to the 4 copied player blocks */
    AISIM_EXTRA_BLOCK = 0x14,   /* pointer to the 0x110 extra block */
    AISIM_WARP_COUNT  = 0xDC,   /* number of warp / line segment entries */
    AISIM_WARP_LIST   = 0xE0,   /* first of the 12-byte warp entries */
};
/* seat object the sim is copied from */
enum {
    AISEAT_VTABLE        = 0x08,   /* vtable pointer */
    AISEAT_PLAYER_BLOCKS = 0x220,  /* 4 player blocks of 0x175C bytes */
    AISEAT_EXTRA_BLOCK   = 0x5F90, /* 0x110-byte block */
    AISEAT_VSLOT_VALUE   = 0x18,   /* vtable byte offset of the virtual call used for AISIM_SEAT_VALUE */
};
/* one 12-byte warp entry (also the layout of a line segment) */
enum {
    WARP_X = 0, WARP_Y = 2, WARP_DEST_X = 4, WARP_DEST_Y = 6, WARP_ENABLED = 8, WARP_SIZE = 0xC,
};
/* action context built by EnumerateCandidateTargets */
enum {
    AIACT_PLAYER   = 0x00,  /* s16 acting player index */
    AIACT_BYTE     = 0x03,  /* byte copied from the caller */
    AIACT_ACTOR    = 0x04,  /* s16 actor card handle */
    AIACT_TARGET   = 0x08,  /* s16 target card handle (in the effect copy) */
    AIACT_ITEMS    = 0x50,  /* s16[] item ids of the plan */
};
enum { AIEFFECT_LIST = 0x08 }; /* s16[] effect list in a ComputeEffect result, ends with -1 */
enum { AIENTRY_BYTE_A = 8, AIENTRY_BYTE_B = 9 }; /* two bytes of the actor's card entry, set temporarily */
enum { AISLOT_CARD_HANDLE = 8 };                 /* s16 card handle in a Sim_GetCardSlot result */
enum { AIREC_KIND = 0x96, AIREC_KIND_SKIP = 0x22 }; /* ability record: kind 0x22 needs no target query */
/* the simulation value list EnumerateCandidateTargets appends to: lists of 0x50 bytes each */
enum { AIVALS_STRIDE = 0x50, AIVALS_LIST_TOTAL = 0x4C, AIVALS_LIST_COUNT = 0x140 };
/* stack slots */
enum {
    AISTK_CAND = 0x08,          /* BuildCostMap: candidate square s16[2] */
    AISTK_SCRATCH_54 = 0x08,    /* EvaluateMoveWrapper: 0x54-byte scratch */
    AISTK_LINE_FLAG = 0x08, AISTK_LINE_B = 0x0C, AISTK_LINE_A = 0x10, /* BuildLineSegments */
    AISTK_GROUPS = 0x08, AISTK_LIST_COUNT = 0x0C, AISTK_LIST_TOTAL = 0x1C,
    AISTK_EFF_A = 0x2C, AISTK_EFF_B = 0x90, AISTK_SCRATCH = 0xF4, AISTK_COMMON = 0x13C,
    AISTK_TARGETS = 0x184, AISTK_ACT = 0x1CC, AISTK_TOTALS = 0x230,
    AISTK_COUNTS = 0x2C0, AISTK_LISTS = 0x350,
};

/* ---- tiny leaf helpers the originals call (pure memory, no side effects) ---- */
/* 0x802590A4 PSO3_Struct_Copy2SignedHalfs: copy two s16 */
static void copy2halfs(CPUState* ctx, u32 dst, u32 src) {
    g_w16(ctx, dst, (u32)g_s16(ctx, src));
    g_w16(ctx, dst + 2, (u32)g_s16(ctx, src + 2));
}

/* 0x8025871C PSO3_AI_CopyBlockThunk (30 ins): push a new record (a, b, c) onto the front of the
 * 8-record, 12-byte history table at 0x804EBBA8. Records 0..6 shift to 1..7 (record 7 falls off).
 * Args: r3, r4, r5 = the three words of the new record. No result. */
void port_AI_CopyBlockThunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    for (u32 i = 7; i >= 1; i--)
        guest_call(ctx, K_memmove, K_MoveHistory + i * 12, K_MoveHistory + (i - 1) * 12, 12);
    g_w32(ctx, K_MoveHistory + 0, a);
    g_w32(ctx, K_MoveHistory + 4, b);
    g_w32(ctx, K_MoveHistory + 8, c);
}

/* 0x80258804 PSO3_AI_StaticResetTables (29 ins): clear the 0x40 two-word records at 0x804EB9A8 to
 * zero, then set the 8 three-word records at 0x804EBBA8 to (-1, 0, 0). No args, no result. */
void port_AI_StaticResetTables(CPUState* ctx) {
    for (u32 i = 0; i < 0x40; i++) {
        g_w32(ctx, K_ResetPairs + i * 8, 0);
        g_w32(ctx, K_ResetPairs + i * 8 + 4, 0);
    }
    for (u32 i = 0; i < 8; i++) {
        g_w32(ctx, K_MoveHistory + i * 12 + 0, 0xFFFFFFFFu);
        g_w32(ctx, K_MoveHistory + i * 12 + 4, 0);
        g_w32(ctx, K_MoveHistory + i * 12 + 8, 0);
    }
}

/* 0x80258B70 PSO3_AI_GridDistance (17 ins): Manhattan distance |r3 - r5| + |r4 - r6|
 * (the original calls abs twice: the second difference first). Result in r3. */
void port_AI_GridDistance(CPUState* ctx) {
    const u32 x1 = ctx->gpr[3], y1 = ctx->gpr[4], x2 = ctx->gpr[5], y2 = ctx->gpr[6];
    s32 dy = (s32)(y1 - y2), dx = (s32)(x1 - x2);
    u32 ay = (u32)(dy < 0 ? -(u32)dy : (u32)dy);
    u32 ax = (u32)(dx < 0 ? -(u32)dx : (u32)dx);
    ctx->gpr[3] = ax + ay;
}

/* 0x80259820 PSO3_AI_Sim_ResolveWarpTile (30 ins): look the square *pos up in the simulation's
 * warp list (count at +0xDC, 12-byte entries from +0xE0: s16 x, s16 y, s16 destX, s16 destY,
 * u32 enabled). If found: when `needEnabled` is set and the entry is not enabled return 0,
 * otherwise overwrite *pos with the destination and return 1. Not found: 0.
 * Args: r3 = warp list owner, r4 = s16[2] position (in/out), r5 = needEnabled. Result in r3. */
void port_AI_Sim_ResolveWarpTile(CPUState* ctx) {
    const u32 list = ctx->gpr[3], pos = ctx->gpr[4], needEnabled = ctx->gpr[5];
    const s32 count = g_s32(ctx, list + AISIM_WARP_COUNT);
    u32 e = list + AISIM_WARP_LIST;
    for (s32 i = 0; i < count; i++, e += WARP_SIZE) {
        if (g_s16(ctx, pos) != g_s16(ctx, e + WARP_X) || g_s16(ctx, pos + 2) != g_s16(ctx, e + WARP_Y)) continue;
        if (needEnabled != 0 && g_u32(ctx, e + WARP_ENABLED) == 0) { ctx->gpr[3] = 0; return; }
        g_w16(ctx, pos, (u32)g_s16(ctx, e + WARP_DEST_X));
        g_w16(ctx, pos + 2, (u32)g_s16(ctx, e + WARP_DEST_Y));
        ctx->gpr[3] = 1;
        return;
    }
    ctx->gpr[3] = 0;
}

/* 0x80258228 PSO3_AI_AllocSeatAndCopy (57 ins): fill an AI-simulation state `this` from a seat
 * object. Uses the caller's two buffers (r5 = 4 seat blocks, r6 = the 0x108 extra block) or, if
 * either is 0, allocates them (0x8C28 bytes via operator new, 0x108 via SysAlloc; the seat blocks
 * start 0x175C into the first). Then: this+8 = seat->vtable[0x18/4](seat) (virtual call),
 * this+0xC = battle rule byte 5, this+4 = seat index, and the four 0x175C-byte player blocks
 * (seat+0x220...) and the 0x110 block (seat+0x5F90) are copied in.
 * Args: r3 = this, r4 = seat object, r5/r6 = optional buffers. Result: r3 = this.
 * Host-side effects: allocations. */
void port_AI_AllocSeatAndCopy(CPUState* ctx) {
    const u32 self = ctx->gpr[3], seat = ctx->gpr[4], bufA = ctx->gpr[5], bufB = ctx->gpr[6];
    if (bufA != 0 && bufB != 0) {
        g_w32(ctx, self + AISIM_PLAYER_BLOCKS, bufA);
        g_w32(ctx, self + AISIM_EXTRA_BLOCK, bufB);
        g_w32(ctx, self + AISIM_BLOCK_ALLOC, 0);
    } else {
        /* the first 0x175C bytes of the allocation are left unused; the blocks start after them */
        g_w32(ctx, self + AISIM_BLOCK_ALLOC, guest_call(ctx, K_OperatorNew, 0x10000u - 0x73D8u));
        g_w32(ctx, self + AISIM_PLAYER_BLOCKS, g_u32(ctx, self + AISIM_BLOCK_ALLOC) + K_SeatBlockSize);
        g_w32(ctx, self + AISIM_EXTRA_BLOCK, guest_call(ctx, K_SysAlloc, 0x108));
    }
    /* virtual call: vtable pointer at seat+8, slot at vtable+0x18 */
    const u32 vtable = g_u32(ctx, seat + AISEAT_VTABLE);
    g_w32(ctx, self + AISIM_SEAT_VALUE, guest_call(ctx, g_u32(ctx, vtable + AISEAT_VSLOT_VALUE), seat));
    /* battle rules and seat index */
    g_w32(ctx, self + AISIM_RULE_BYTE5, guest_call(ctx, K_GetRuleByte5));
    g_w32(ctx, self + AISIM_SEAT_INDEX, (u32)(s32)(int16_t)guest_call(ctx, K_Card_GetSeatIndex, seat));
    /* copy the four player blocks, then the 0x110 block */
    for (u32 i = 0; i < 4; i++)
        guest_call(ctx, K_CopyPlayerBlock, g_u32(ctx, self + AISIM_PLAYER_BLOCKS) + i * K_SeatBlockSize,
                   seat + i * K_SeatBlockSize + AISEAT_PLAYER_BLOCKS);
    guest_call(ctx, K_Struct110_Copy, g_u32(ctx, self + AISIM_EXTRA_BLOCK), seat + AISEAT_EXTRA_BLOCK);
    ctx->gpr[3] = self;
}

/* 0x80258BB4 PSO3_AI_BuildThreatMap (89 ins): fill a 16x16 byte map (index x*16+y) with a threat
 * score. Start from 0; for every board square (x, y) set in the `region` bitboard, walk the ring
 * offset table (count at K_AiTables+0xC, rings sized by K_RingCounts) and for each passable
 * on-board neighbour add (3 - ring) to the map.
 * Args: r3 = map (0x100 bytes), r4 = region. No result. */
void port_AI_BuildThreatMap(CPUState* ctx) {
    const u32 map = ctx->gpr[3], region = ctx->gpr[4];
    guest_call(ctx, K_CostMap_Fill, map, 0);
    for (s32 y = 0; y < g_s16(ctx, K_Board + BOARD_DIM_B); y++) {
        if (guest_call(ctx, K_GridRegion_TestAnyBit, region, (u32)y) == 0) continue;
        for (s32 x = 0; x < g_s16(ctx, K_Board + BOARD_DIM_A); x++) {
            if (guest_call(ctx, K_GridRegion_TestBit, region, (u32)x, (u32)y) == 0) continue;
            const s32 count = g_s32(ctx, K_AiTables + 0xC);
            u32 off = g_u32(ctx, K_AiTables + 0) * 4;       /* byte offset of the first pair */
            u32 ringPos = 0;                                /* byte index into K_RingCounts */
            s32 ring = 0, left = g_s32(ctx, K_RingCounts);  /* offsets left on this ring */
            for (s32 k = 0; k < count; k++, off += 4) {
                if (--left < 0) {                           /* next ring */
                    ringPos += 4;
                    ring++;
                    left = g_s32(ctx, K_RingCounts + ringPos);
                }
                const s32 nx = g_s16(ctx, K_RingOffsets + off) + x;
                const s32 ny = g_s16(ctx, K_RingOffsets + off + 2) + y;
                if (guest_call(ctx, K_Board_IsPassable, (u32)nx, (u32)ny) == 0) continue;
                if (nx < 0 || nx >= 16 || ny < 0 || ny >= 16) continue;
                const u32 at = map + (u32)nx * 16 + (u32)ny;
                g_w8(ctx, at, g_u8(ctx, at) + (u32)(3 - ring));
            }
        }
    }
}

/* 0x80258E54 PSO3_AI_BuildCostMap (148 ins): breadth-first flood fill of movement cost from a
 * start square over the 16x16 board, into a byte map (index x*16+y, 0x7F = unreached).
 * Args: r3 = map, r4 = start x, r5 = start y, r6 = maximum cost, r7 = region of squares that
 * cost extra (or 0), r8 = warp list (or 0, see ResolveWarpTile), r9 = mode (1, 2, 3).
 * A neighbour (from the 4-entry ring offset table) must be a valid square that is walkable
 * (type 1) or mode 1/2. Its step cost is 1; a square in `r7` (or not walkable) costs +1 in mode 1,
 * is free-to-enter in mode 2 and is rejected in mode 3. Reached squares are queued in a 100-entry
 * ring queue at 0x804EBC08; the search stops when the queue runs full.
 * A start outside the board does nothing. No meaningful result (r3 is not defined by the port).
 * The 0x60 frame holds the candidate square at sp+8 (the warp lookup may rewrite it). */
void port_AI_BuildCostMap(CPUState* ctx) {
    const u32 map = ctx->gpr[3];
    const s32 sx = (s32)ctx->gpr[4], sy = (s32)ctx->gpr[5];
    const s32 maxCost = (s32)ctx->gpr[6];
    const u32 region = ctx->gpr[7], warps = ctx->gpr[8];
    const s32 mode = (s32)ctx->gpr[9];
    if (sx < 0 || sx >= 16 || sy < 0 || sy >= 16) return;

    const u32 sp = port_frame_enter(ctx, 0x60);
    const u32 cand = sp + AISTK_CAND;                               /* s16 x, s16 y */
    const u32 qEnd = K_BfsQueue + K_BfsQueueEnd;

    guest_call(ctx, K_CostMap_Fill, map, 0x7F);
    g_w16(ctx, K_BfsQueue, (u32)sx);
    g_w16(ctx, K_BfsQueue + 2, (u32)sy);
    g_w8(ctx, map + (u32)sx * 16 + (u32)sy, 0);
    u32 head = K_BfsQueue, tail = K_BfsQueue + 4;
    const u32 dirs = K_RingOffsets + g_u32(ctx, K_AiTables + 4) * 4;

    while (head != tail) {
        const s32 cx = g_s16(ctx, head), cy = g_s16(ctx, head + 2);
        const s32 here = g_s8(ctx, map + (u32)cx * 16 + (u32)cy);
        bool full = false;
        for (u32 d = 0; d < 4; d++) {
            const u32 dir = dirs + d * 4;
            g_w16(ctx, cand, (u32)(g_s16(ctx, head) + g_s16(ctx, dir)));
            g_w16(ctx, cand + 2, (u32)(g_s16(ctx, head + 2) + g_s16(ctx, dir + 2)));
            if (guest_call(ctx, K_Board_IsValidSquare, K_Board, (u32)g_s16(ctx, cand),
                           (u32)g_s16(ctx, cand + 2)) == 0) continue;
            s32 type = (int8_t)guest_call(ctx, K_Board_GetSquareType, K_Board,
                                          (u32)g_s16(ctx, cand), (u32)g_s16(ctx, cand + 2));
            if (type != 1 && mode != 1 && mode != 2) continue;
            if (warps != 0)
                guest_call(ctx, K_ResolveWarpTile, warps, cand, (u32)(mode != 3));
            s32 step = 1;
            bool plain = false;     /* true when the square is an ordinary walkable, unmarked one */
            if (region == 0 ||
                guest_call(ctx, K_GridRegion_TestBit, region, (u32)g_s16(ctx, cand),
                           (u32)g_s16(ctx, cand + 2)) == 0) {
                type = (int8_t)guest_call(ctx, K_Board_GetSquareType, K_Board,
                                          (u32)g_s16(ctx, cand), (u32)g_s16(ctx, cand + 2));
                plain = (type == 1);
            }
            if (!plain) {
                if (mode == 3) step = 2;
                if (mode == 1) step += 1;
                else if (mode != 2) continue;
            }
            const s32 cost = here + step;
            if (cost > maxCost) continue;
            const u32 at = map + (u32)g_s16(ctx, cand) * 16 + (u32)g_s16(ctx, cand + 2);
            if (cost >= g_s8(ctx, at)) continue;
            g_w8(ctx, at, (u32)cost);
            copy2halfs(ctx, tail, cand);
            tail += 4;
            if (tail >= qEnd) tail = K_BfsQueue;
            if (head == tail) { full = true; break; }
        }
        if (full) break;
        head += 4;
        if (head >= qEnd) head = K_BfsQueue;
    }
    port_frame_leave(ctx, 0x60);
}

/* 0x80259224 PSO3_AI_Sim_EvaluateMoveWrapper (32 ins): zero a 0x54-byte scratch on its frame
 * (unused afterwards), rebuild the line segments if a warp/line owner (r8) is given, then run
 * BuildCostMap with the same seven arguments r3..r9. */
void port_AI_Sim_EvaluateMoveWrapper(CPUState* ctx) {
    const u32 a3 = ctx->gpr[3], a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6];
    const u32 a7 = ctx->gpr[7], a8 = ctx->gpr[8], a9 = ctx->gpr[9];
    const u32 sp = port_frame_enter(ctx, 0x80);
    guest_call(ctx, K_memset, sp + AISTK_SCRATCH_54, 0, 0x54);
    if (a8 != 0) guest_call(ctx, K_BuildLineSegments, a8);
    guest_call(ctx, K_BuildCostMap, a3, a4, a5, a6, a7, a8, a9);
    port_frame_leave(ctx, 0x80);
}

/* AISEG fields (named in readability round 3). */
enum {
    AISEG_TO = 0x4,   /* s16 x, s16 y: first segment end point (line end B) */
    AISEG_FLAG = 0x8,   /* u32 flag from GridRegion_TestBitAt, first segment */
    AISEG2_FROM = 0xC,   /* s16 x, s16 y: reverse segment start (= line end B) */
    AISEG2_TO = 0x10,   /* s16 x, s16 y: reverse segment end (= line end A) */
    AISEG2_FLAG = 0x14,   /* u32 flag, reverse segment */
};

/* 0x80259898 PSO3_AI_BuildLineSegments (49 ins): rebuild the simulation's line-segment list.
 * Clears the 0x78 bytes at this+0xE0 and the count at this+0xDC, then for each of the 5 lines
 * that GridRegion_TestBitAt reports, appends two 12-byte segments (a -> b, then b -> a, each
 * s16 x, s16 y, u32 flag) and adds 2 to the count. Arg: r3 = sim state. No result. */
void port_AI_BuildLineSegments(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 pa = sp + AISTK_LINE_A, pb = sp + AISTK_LINE_B, flag = sp + AISTK_LINE_FLAG;   /* s16[2], s16[2], u32 */
    u32 out = self + AISIM_WARP_LIST;
    guest_call(ctx, K_memset, out, 0, 0x78);
    g_w32(ctx, self + AISIM_WARP_COUNT, 0);
    for (u32 i = 0; i < 5; i++) {
        if (guest_call(ctx, K_GridRegion_TestBitAt, self, i, pa, pb, flag) == 0) continue;
        copy2halfs(ctx, out + 0x00, pa);
        copy2halfs(ctx, out + AISEG_TO, pb);
        g_w32(ctx, out + AISEG_FLAG, g_u32(ctx, flag));
        copy2halfs(ctx, out + AISEG2_FROM, pb);
        copy2halfs(ctx, out + AISEG2_TO, pa);
        g_w32(ctx, out + AISEG2_FLAG, g_u32(ctx, flag));
        out += 0x18;
        g_w32(ctx, self + AISIM_WARP_COUNT, g_u32(ctx, self + AISIM_WARP_COUNT) + 2);
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x80259AA0 PSO3_AI_EnumerateCandidateTargets (276 ins): for an action the AI is considering,
 * find which cards it can hit and write them into the simulation value list.
 *
 * Args: r3 = sim, r4 = value list (output, cleared first), r5/r6 = two bytes temporarily stored
 * in the actor's card entry (+8, +9) while the target check runs (restored afterwards),
 * r7 = byte stored in the action context (+0xF), r8 = s16 plan [actor card handle, then item
 * ids], r9 = plan length n (items = n - 1).
 *
 * Builds an action context (0x1CC) with the actor, the item ids, and asks ComputeValidTargets
 * once per item (or once for n == 1). If any item is unknown / has no valid target / the attack
 * fails ValidateAttack it returns 0. Otherwise the targets are grouped: groups whose count equals
 * the total (or single-target groups that resolve to an effect list) go to one common list, the
 * others each form their own list; these are appended to the value list (with the per-list
 * counts stored at +0x4C + k*0x50 and the list count at +0x140).
 * Result r3 = the total number of target values appended.
 * Frame 0x4C0 (locals in guest memory; the callees fill and read them):
 *   0x008 s32 groups   0x00C s32[4] listCount   0x01C s32[4] listTotal
 *   0x02C/0x090 action ctx (effect)   0x0F4 s16[] scratch   0x13C s16[] common list
 *   0x184 s16[] targets   0x1CC action ctx   0x230 s32[] totals   0x2C0 s32[] counts
 *   0x350 s16[][0x24] per-group lists
 * Host-side effects: none known (callees compute only). */
void port_AI_EnumerateCandidateTargets(CPUState* ctx) {
    const u32 sim = ctx->gpr[3], out = ctx->gpr[4];
    const u32 byteA = ctx->gpr[5], byteB = ctx->gpr[6], byteC = ctx->gpr[7];
    const u32 plan = ctx->gpr[8];
    const s32 n = (s32)ctx->gpr[9];
    s32 totalOk = (s32)ctx->gpr[17];  /* r17 is only assigned when a target query runs; the original
                                         reads the caller's value if none did (n == 0) */
    const u32 sp = port_frame_enter(ctx, 0x4C0);
    const u32 L_groups = sp + AISTK_GROUPS, L_listCount = sp + AISTK_LIST_COUNT, L_listTotal = sp + AISTK_LIST_TOTAL;
    const u32 L_effA = sp + AISTK_EFF_A, L_effB = sp + AISTK_EFF_B, L_scratch = sp + AISTK_SCRATCH,
              L_common = sp + AISTK_COMMON;
    const u32 L_targets = sp + AISTK_TARGETS, L_act = sp + AISTK_ACT, L_totals = sp + AISTK_TOTALS;
    const u32 L_counts = sp + AISTK_COUNTS, L_lists = sp + AISTK_LISTS;

    guest_call(ctx, K_Sim_ResetFour, out);
    const u32 player = guest_call(ctx, K_CardHandle_GetPlayerIdx, (u32)g_s16(ctx, plan));
    const u32 bctx = guest_call(ctx, K_Obj_GetD8, sim);
    const u32 entry = guest_call(ctx, K_BattleCtx_FindCardEntry, bctx, (u32)g_s16(ctx, plan));
    const u32 slot = guest_call(ctx, K_Sim_GetCardSlot, sim, player, 0);
    guest_call(ctx, K_BattleCtx_FindCardEntry, bctx, (u32)g_s16(ctx, slot + AISLOT_CARD_HANDLE));
    guest_call(ctx, K_ActionCtx_PrepareExec, L_act);
    guest_call(ctx, K_Record64_InitMinus1, L_act);
    g_w16(ctx, L_act + AIACT_PLAYER, player);
    const s32 items = n - 1;
    bool ok = true;
    g_w16(ctx, L_act + AIACT_ACTOR, (u32)g_s16(ctx, plan));
    g_w8(ctx, L_act + AIACT_BYTE, byteC);
    const u32 saveA = g_u8(ctx, entry + AIENTRY_BYTE_A), saveB = g_u8(ctx, entry + AIENTRY_BYTE_B);
    g_w8(ctx, entry + AIENTRY_BYTE_A, byteA);
    g_w8(ctx, entry + AIENTRY_BYTE_B, byteB);

    /* the item ids are put into the action one at a time and each is checked */
    for (s32 i = 0; i < items; i++) {
        const u32 id = (u32)g_s16(ctx, plan + 2 + (u32)i * 2);
        g_w16(ctx, L_act + AIACT_ITEMS + (u32)i * 2, id);
        const u32 rec = guest_call(ctx, K_AbilityCtx_GetRecordById, bctx, id);
        if (rec == 0) { ok = false; break; }
        if (g_s16(ctx, rec + AIREC_KIND) != AIREC_KIND_SKIP) {
            totalOk = (s32)guest_call(ctx, K_Card_ComputeValidTargets, bctx, L_act, L_targets,
                                      L_counts, L_totals, L_groups);
            if (totalOk <= 0) { ok = false; break; }
        }
    }
    if (items == 0)
        totalOk = (s32)guest_call(ctx, K_Card_ComputeValidTargets, bctx, L_act, L_targets,
                                  L_counts, L_totals, L_groups);
    if (ok && totalOk <= 0) ok = false;
    if (ok && guest_call(ctx, K_Battle_ValidateAttack, bctx, L_act) == 0) ok = false;
    if (!ok) {
        g_w8(ctx, entry + AIENTRY_BYTE_A, saveA);
        g_w8(ctx, entry + AIENTRY_BYTE_B, saveB);
        port_frame_leave(ctx, 0x4C0);
        ctx->gpr[3] = 0;
        return;
    }

    /* sort the target groups into the common list and the per-group lists */
    u32 tgt = L_targets;
    s32 commonCount = 0, listsOut = 0;
    u32 commonOff = 0, outOff = 0, listOff = 0;
    const s32 groups = g_s32(ctx, L_groups);
    for (s32 g = 0; g < groups; g++) {
        const s32 cnt = g_s32(ctx, L_counts + (u32)g * 4);
        const s32 tot = g_s32(ctx, L_totals + (u32)g * 4);
        s32 copied = 0, total;
        bool toCommon;
        if (cnt == 1 &&
            guest_call(ctx, K_Sim_GetPlayerField28, sim,
                       guest_call(ctx, K_CardHandle_GetPlayerIdx, (u32)g_s16(ctx, tgt))) == 0 &&
            (int16_t)guest_call(ctx, K_TeamSlots_FindIndexById, bctx, (u32)g_s16(ctx, tgt)) != -1) {
            /* a single card: find what the attack would do to it */
            guest_call(ctx, K_ActionCtx_PrepareExec, L_effB);
            guest_call(ctx, K_ActionCtx_PrepareExec, L_effA);
            guest_call(ctx, K_ActionCtx_Copy, L_effB, L_act);
            g_w16(ctx, L_effB + AIACT_TARGET, (u32)g_s16(ctx, tgt));
            guest_call(ctx, K_Card_ComputeEffect, bctx, L_effB, L_effA);
            for (u32 k = 0; k < 0x24; k++) {
                const s32 v = g_s16(ctx, L_effA + AIEFFECT_LIST + k * 2);
                if (v == -1) break;
                g_w16(ctx, L_scratch + k * 2, (u32)v);
                copied++;
            }
            total = copied;
            toCommon = true;
        } else {
            total = tot;
            toCommon = (tot == cnt);
            for (s32 k = 0; k < cnt; k++) {
                g_w16(ctx, L_scratch + (u32)k * 2, (u32)g_s16(ctx, tgt + (u32)k * 2));
                copied++;
            }
        }
        if (toCommon) {
            for (s32 k = 0; k < copied; k++) {
                g_w16(ctx, L_common + commonOff, (u32)g_s16(ctx, L_scratch + (u32)k * 2));
                commonCount++;
                commonOff += 2;
            }
        } else {
            for (s32 k = 0; k < copied; k++)
                g_w16(ctx, L_lists + listOff + (u32)k * 2, (u32)g_s16(ctx, L_scratch + (u32)k * 2));
            g_w32(ctx, L_listTotal + outOff, (u32)total);
            g_w32(ctx, L_listCount + outOff, (u32)copied);
            listsOut++;
            listOff += 0x48;
            outOff += 4;
        }
        tgt += (u32)cnt * 2;
    }

    g_w8(ctx, entry + AIENTRY_BYTE_A, saveA);
    g_w8(ctx, entry + AIENTRY_BYTE_B, saveB);
    s32 result = 0;
    if (commonCount > 0) {
        guest_call(ctx, K_AppendSimValues, out, L_common, (u32)commonCount);
        g_w32(ctx, out + AIVALS_LIST_TOTAL, 0);
        result = commonCount;
        g_w32(ctx, out + AIVALS_LIST_COUNT, 1);
    }
    u32 lo = 0, ls = 0;
    for (s32 g = 0; g < listsOut; g++, lo += 0x48, ls += 4) {
        const s32 total = g_s32(ctx, L_listTotal + ls);
        const u32 idx = g_u32(ctx, out + AIVALS_LIST_COUNT);
        guest_call(ctx, K_AppendSimValues, out + idx * AIVALS_STRIDE, L_lists + lo, g_u32(ctx, L_listCount + ls));
        const u32 idx2 = g_u32(ctx, out + AIVALS_LIST_COUNT);
        result += total;
        g_w32(ctx, out + idx2 * AIVALS_STRIDE + AIVALS_LIST_TOTAL, (u32)total);
        g_w32(ctx, out + AIVALS_LIST_COUNT, g_u32(ctx, out + AIVALS_LIST_COUNT) + 1);
    }
    port_frame_leave(ctx, 0x4C0);
    ctx->gpr[3] = (u32)result;
}
