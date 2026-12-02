/* Hot-function batch111 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch111.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* The battle context (the "this" of the card helpers; same names as battle/card.c and battle/card_8.c): the board
 * geometry record, per-seat lists and the four team units with their team ids. */
enum {
    CC_PLAYER_TABLE = 0x1C,           /* u32[4] + seat*4: per-seat entry (word +8 bit 0x80 = flag) */
    BATCTX_SEAT_LEADER = 0x2C,        /* u32[4]: the seat's card entry list (also the 4 "unit objects" of a team) */
    CC_LIVE_LISTS = 0x4C,             /* u32[4] + seat*4: the live-state blocks (+4 = s16 card handle) */
    BOARD_GEOMETRY = 0x6C,            /* -> square grid: 16-byte rows of squares, byte +4 = flags */
    BATCTX_ASSIST_LIST = 0x74,        /* assist-effect list object */
    BATCTX_SEAT_TEAM = 0x78,          /* u32[4]: team id per seat */
    BATCTX_ERROR_CODE = 0x90,         /* s32: negative code of the last rejected attack validation */
    BOARDGEO_WIDTH = 0, BOARDGEO_HEIGHT = 2,   /* s16 size of the geometry record in squares */
    BOARD_SQUARE_FLAGS = 4,
    BOARD_SQUARE_HAS_UNIT = 0x10,     /* flag: a unit stands on the square */
    UNIT_X = 8, UNIT_Y = 9,           /* s8 board position */
    UNIT_SUBS = 0x70,                 /* 8 sub-entries of UNIT_SUB_STRIDE bytes (also positioned) */
    UNIT_SUB_STRIDE = 0x10,
    LIVE_HANDLE = 4,                  /* live-state block: s16 card handle */
    ENTRY_FLAGS = 4,                  /* card entry: u32 flags */
    ACT_CARD = 4,                     /* action record: s16 acting card handle */
    ACT_COND_IDS = 0x50,              /* action record: s16 condition card ids, -1 terminated */
    CARDREC_KIND = 0x44,              /* card record: s8 card kind (4 = action card) */
    VIEWER_COLUMN = 0, VIEWER_ROW = 1 /* viewer record bytes (VIEWER_DIRECTION below) */
};

/* helper from draft 2 */
static u32 h111_g2_occupied(CPUState* ctx, const u32 live[12], u32 board, u32 x, u32 y, u32 team) {
    for (int i = 0; i < 12; i++) ctx->gpr[20 + i] = live[i];
    return guest_call(ctx, PSO3_Board_IsSquareOccupiedByTeam, board, x, y, team);
}
#define H111_G2_REG(n) live[(n) - 20]

/* The common frame of the four line-of-sight scans: for each cell (x, y) of the 9x9 grid (row stride 9) the board
 * coordinates are tx = p[0] + x - 4 (column) and ty = p[1] + y - 4 (row), p = the viewer record (bytes: 0 column,
 * 1 row, 2 direction). Cells outside the board are skipped (a negative coordinate skips the cell; a row beyond the
 * board height ends everything, a column beyond the board width ends the row). A visible cell (nonzero byte) beyond
 * the viewer in the scan direction is cleared when some square between it and the viewer holds a unit of `team`
 * (board squares are tested with PSO3_Board_IsSquareOccupiedByTeam). Each function returns the r3 value the
 * original leaves, and `old` holds the entry values of r20..r31. */

/* direction 0: cells to the left of the viewer column, the squares tx+1 .. p[0]-1 of the cell's row ty are tested */
static u32 h111_g2_dir0(CPUState* ctx, u32 board, u32 grid, u32 p, u32 team, const u32 old[12]) {
    u32 r3 = board;
    for (s32 y = 0; y < 9; y++) {
        const u32 rowoff = (u32)y * 9;
        const s32 ty = g_s8(ctx, p + VIEWER_ROW) + y - 4;
        if (ty < 0) continue;
        r3 = g_u32(ctx, board + BOARD_GEOMETRY);
        if (ty >= g_s16(ctx, r3 + BOARDGEO_HEIGHT)) return r3;
        const u32 row = grid + rowoff;
        for (s32 x = 0; x < 9; x++) {
            const s32 viewer = g_s8(ctx, p);
            const s32 tx = viewer + x - 4;
            if (tx < 0) continue;
            r3 = g_u32(ctx, board + BOARD_GEOMETRY);
            if (tx >= g_s16(ctx, r3)) break;
            if (tx >= viewer - 1) continue;
            if (g_s8(ctx, row + (u32)x) == 0) continue;
            s32 blocked = 0;
            for (s32 cur = tx + 1; cur < g_s8(ctx, p); cur++) {
                u32 live[12];
                for (int i = 0; i < 12; i++) live[i] = old[i];
                H111_G2_REG(21) = (u32)blocked; H111_G2_REG(22) = rowoff; H111_G2_REG(23) = board;
                H111_G2_REG(24) = grid; H111_G2_REG(25) = p; H111_G2_REG(26) = team;
                H111_G2_REG(27) = row + (u32)x; H111_G2_REG(28) = (u32)x; H111_G2_REG(29) = (u32)y;
                H111_G2_REG(30) = (u32)ty; H111_G2_REG(31) = (u32)cur;
                r3 = h111_g2_occupied(ctx, live, board, (u32)cur, (u32)ty, team);
                if (r3) { blocked = 1; break; }
            }
            if (blocked) g_w8(ctx, row + (u32)x, 0);
        }
    }
    return r3;
}

/* direction 1: cells above the viewer row (ty < p[1]-1), the squares ty+1 .. p[1]-1 of the cell's column tx are tested */
static u32 h111_g2_dir1(CPUState* ctx, u32 board, u32 grid, u32 p, u32 team, const u32 old[12]) {
    u32 r3 = board;
    for (s32 y = 0; y < 9; y++) {
        const u32 rowoff = (u32)y * 9;
        const s32 ty = g_s8(ctx, p + VIEWER_ROW) + y - 4;
        if (ty < 0) continue;
        r3 = g_u32(ctx, board + BOARD_GEOMETRY);
        if (ty >= g_s16(ctx, r3 + BOARDGEO_HEIGHT)) return r3;
        const u32 row = grid + rowoff;
        for (s32 x = 0; x < 9; x++) {
            const s32 tx = g_s8(ctx, p) + x - 4;
            if (tx < 0) continue;
            r3 = g_u32(ctx, board + BOARD_GEOMETRY);
            if (tx >= g_s16(ctx, r3)) break;
            r3 = (u32)g_s8(ctx, p + VIEWER_ROW);
            if (ty >= (s32)r3 - 1) continue;
            if (g_s8(ctx, row + (u32)x) == 0) continue;
            s32 blocked = 0;
            for (s32 cur = ty + 1; cur < g_s8(ctx, p + VIEWER_ROW); cur++) {
                u32 live[12];
                for (int i = 0; i < 12; i++) live[i] = old[i];
                H111_G2_REG(20) = (u32)blocked; H111_G2_REG(21) = (u32)cur; H111_G2_REG(22) = rowoff;
                H111_G2_REG(23) = board; H111_G2_REG(24) = grid; H111_G2_REG(25) = p; H111_G2_REG(26) = team;
                H111_G2_REG(27) = (u32)tx; H111_G2_REG(28) = (u32)ty; H111_G2_REG(29) = (u32)x;
                H111_G2_REG(30) = row + (u32)x; H111_G2_REG(31) = (u32)y;
                r3 = h111_g2_occupied(ctx, live, board, (u32)tx, (u32)cur, team);
                if (r3) { blocked = 1; break; }
            }
            if (blocked) g_w8(ctx, row + (u32)x, 0);
        }
    }
    return r3;
}

/* direction 2: cells right of the viewer column (tx > p[0]+1), the squares tx-1 down to p[0]+1 of the cell's row are tested */
static u32 h111_g2_dir2(CPUState* ctx, u32 board, u32 grid, u32 p, u32 team, const u32 old[12]) {
    u32 r3 = board;
    for (s32 y = 0; y < 9; y++) {
        const u32 rowoff = (u32)y * 9;
        const s32 ty = g_s8(ctx, p + VIEWER_ROW) + y - 4;
        if (ty < 0) continue;
        r3 = g_u32(ctx, board + BOARD_GEOMETRY);
        if (ty >= g_s16(ctx, r3 + BOARDGEO_HEIGHT)) return r3;
        const u32 row = grid + rowoff;
        for (s32 x = 0; x < 9; x++) {
            const s32 viewer = g_s8(ctx, p);
            const s32 tx = viewer + x - 4;
            if (tx < 0) continue;
            r3 = g_u32(ctx, board + BOARD_GEOMETRY);
            if (tx >= g_s16(ctx, r3)) break;
            if (tx <= viewer + 1) continue;
            if (g_s8(ctx, row + (u32)x) == 0) continue;
            s32 blocked = 0;
            for (s32 cur = tx - 1; cur > g_s8(ctx, p); cur--) {
                u32 live[12];
                for (int i = 0; i < 12; i++) live[i] = old[i];
                H111_G2_REG(20) = (u32)cur; H111_G2_REG(21) = (u32)blocked; H111_G2_REG(22) = rowoff;
                H111_G2_REG(23) = board; H111_G2_REG(24) = grid; H111_G2_REG(25) = p; H111_G2_REG(26) = team;
                H111_G2_REG(27) = (u32)ty; H111_G2_REG(28) = row + (u32)x; H111_G2_REG(29) = (u32)x;
                H111_G2_REG(31) = (u32)y;
                r3 = h111_g2_occupied(ctx, live, board, (u32)cur, (u32)ty, team);
                if (r3) { blocked = 1; break; }
            }
            if (blocked) g_w8(ctx, row + (u32)x, 0);
        }
    }
    return r3;
}

/* direction 3: cells below the viewer row (ty > p[1]+1), the squares ty-1 down to p[1]+1 of the cell's column are tested */
static u32 h111_g2_dir3(CPUState* ctx, u32 board, u32 grid, u32 p, u32 team, const u32 old[12]) {
    u32 r3 = board;
    for (s32 y = 0; y < 9; y++) {
        const u32 rowoff = (u32)y * 9;
        const s32 ty = g_s8(ctx, p + VIEWER_ROW) + y - 4;
        if (ty < 0) continue;
        r3 = g_u32(ctx, board + BOARD_GEOMETRY);
        if (ty >= g_s16(ctx, r3 + BOARDGEO_HEIGHT)) return r3;
        const u32 row = grid + rowoff;
        for (s32 x = 0; x < 9; x++) {
            const s32 tx = g_s8(ctx, p) + x - 4;
            if (tx < 0) continue;
            r3 = g_u32(ctx, board + BOARD_GEOMETRY);
            if (tx >= g_s16(ctx, r3)) break;
            r3 = (u32)g_s8(ctx, p + VIEWER_ROW);
            if (ty <= (s32)r3 + 1) continue;
            if (g_s8(ctx, row + (u32)x) == 0) continue;
            s32 blocked = 0;
            for (s32 cur = ty - 1; cur > g_s8(ctx, p + VIEWER_ROW); cur--) {
                u32 live[12];
                for (int i = 0; i < 12; i++) live[i] = old[i];
                H111_G2_REG(20) = (u32)cur; H111_G2_REG(21) = (u32)blocked; H111_G2_REG(22) = rowoff;
                H111_G2_REG(23) = board; H111_G2_REG(24) = grid; H111_G2_REG(25) = p; H111_G2_REG(26) = team;
                H111_G2_REG(27) = (u32)ty; H111_G2_REG(28) = (u32)tx; H111_G2_REG(29) = (u32)x;
                H111_G2_REG(30) = row + (u32)x; H111_G2_REG(31) = (u32)y;
                r3 = h111_g2_occupied(ctx, live, board, (u32)tx, (u32)cur, team);
                if (r3) { blocked = 1; break; }
            }
            if (blocked) g_w8(ctx, row + (u32)x, 0);
        }
    }
    return r3;
}

/* helper from draft 3 */
static u32 h111g3_fail(CPUState* ctx, u32 bat, s32 code) {
    g_w32(ctx, bat + BATCTX_ERROR_CODE, (u32)code);
    return 0;
}

/* Body of Battle_ValidateAttack. r16..r31 of the original are kept in locals and written to ctx->gpr before every call,
 * so the callees' saved-register frames hold what the original's did; the caller restores the entry values. */
static u32 h111g3_validate(CPUState* ctx, u32 bat, u32 atk) {
    u32 r16 = ctx->gpr[16], r17 = ctx->gpr[17], r18 = ctx->gpr[18], r19 = ctx->gpr[19];
    u32 r20 = ctx->gpr[20], r21 = ctx->gpr[21], r22 = ctx->gpr[22], r23 = ctx->gpr[23];
    u32 r24 = ctx->gpr[24], r25 = ctx->gpr[25], r26 = ctx->gpr[26], r27 = ctx->gpr[27];
    u32 r28 = ctx->gpr[28], r29 = ctx->gpr[29], r30 = bat, r31 = atk;
#define H111_SYNC() do { ctx->gpr[16] = r16; ctx->gpr[17] = r17; ctx->gpr[18] = r18; ctx->gpr[19] = r19; \
    ctx->gpr[20] = r20; ctx->gpr[21] = r21; ctx->gpr[22] = r22; ctx->gpr[23] = r23; ctx->gpr[24] = r24; \
    ctx->gpr[25] = r25; ctx->gpr[26] = r26; ctx->gpr[27] = r27; ctx->gpr[28] = r28; ctx->gpr[29] = r29; \
    ctx->gpr[30] = r30; ctx->gpr[31] = r31; } while (0)
    r23 = r31 + ACT_COND_IDS;                                   /* the target list (halfword handles, -1 terminated) */
    r22 = (u32)g_s16(ctx, atk);                         /* attacking player index */
    r25 = (u32)g_s16(ctx, atk + ACT_CARD);                     /* attacking card handle */
    if ((s32)r22 == -1) return h111g3_fail(ctx, bat, -0x72);
    r26 = r22 << 2;
    {
        const u32 slot = g_u32(ctx, bat + r26 + CC_PLAYER_TABLE);
        if (slot && (g_u32(ctx, slot + 8) & 0x80)) return h111g3_fail(ctx, bat, -0x70);
    }
    H111_SYNC();
    if (!guest_call(ctx, PSO3_Global_Return1C, bat, atk)) return h111g3_fail(ctx, bat, -0x5E);
    H111_SYNC();
    r17 = guest_call(ctx, PSO3_BattleCtx_FindCardEntry, bat, r25);        /* FindCardEntry */
    u32 flags = 0;
    int ok = 0;
    if (r17 != 0) {
        H111_SYNC();
        if (guest_call(ctx, PSO3_Card_CanAct, bat, r25) != 0) {   /* Card_CanAct */
            flags = g_u32(ctx, r17 + ENTRY_FLAGS);
            ok = (flags & 0x500) == 0;
        }
    }
    if (!ok) return h111g3_fail(ctx, bat, -0x6F);
    if (flags & 2) return h111g3_fail(ctx, bat, -0x60);
    H111_SYNC();
    r28 = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, bat, r25);        /* the card's ability record */
    H111_SYNC();
    const u32 live = guest_call(ctx, PSO3_Card_GetLiveState, bat, r25);   /* Card_GetLiveState */
    ok = 0;
    if (live != 0 && g_s16(ctx, live + LIVE_HANDLE) == (s32)r25 && r28 != 0) {
        const s32 kind = (s8)g_u8(ctx, r28 + CARDREC_KIND);
        ok = kind == 0 || kind == 1 || kind == 3 || kind == 2;
    }
    if (!ok) return h111g3_fail(ctx, bat, -0x6F);
    r24 = (u32)g_s16(ctx, live + 6);
    if ((s32)r24 == -1) r24 = r25;
    r19 = 0;
    H111_SYNC();
    r17 = guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, bat + BATCTX_ASSIST_LIST), r22);      /* AssistList_Rebuild: entry count */
    for (r18 = 0; (s32)r18 < (s32)r17; r18++) {
        H111_SYNC();
        const u32 code = guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, bat + BATCTX_ASSIST_LIST), r18);
        if ((s32)code == 0x17) r19 = 1;
        else if ((s32)code == 0x13) return h111g3_fail(ctx, bat, -0x6E);
    }
    r20 = 0; r21 = 0; r29 = 0;
    for (;;) {
        r27 = r23 + r29;
        const u32 handle = (u32)g_s16(ctx, r27);
        if ((s32)handle == -1) break;
        H111_SYNC();
        const u32 owner = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, handle);          /* CardHandle_GetPlayerIndex */
        if ((s32)(s16)owner != (s32)r22) return h111g3_fail(ctx, bat, -0x6D);
        if (r21 == 0) {
            H111_SYNC();
            r18 = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, bat, r24);
        } else {
            const u32 prev = (u32)g_s16(ctx, r27 - 2);
            H111_SYNC();
            r18 = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, bat, prev);
        }
        {
            const u32 h = (u32)g_s16(ctx, r27);
            H111_SYNC();
            const u32 rec = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, bat, h);
            const u32 kind = g_u8(ctx, rec + CARDREC_KIND);
            r17 = rec;
            if (kind != 4) return h111g3_fail(ctx, bat, -0x6C);
        }
        if (r18 == 0 || r17 == 0) return h111g3_fail(ctx, bat, -0x6C);
        r16 = 0;
        {
            const u32 aidx = (u32)g_s16(ctx, atk + ACT_CARD);
            H111_SYNC();
            const s32 pl = (s16)guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, aidx);
            if (pl != -1) {
                const u32 pcard = g_u32(ctx, bat + ((u32)pl << 2) + CC_LIVE_LISTS);
                const u32 pid = (u32)g_s16(ctx, pcard + LIVE_HANDLE);
                H111_SYNC();
                r16 = guest_call(ctx, PSO3_AbilityCtx_GetRecordById, bat, pid);
            }
        }
        H111_SYNC();
        if (!guest_call(ctx, PSO3_Card_AttrCompatible, r17, r18, r16, r19)) return h111g3_fail(ctx, bat, -0x6B);   /* AttrCompatible */
        {
            const u32 h = (u32)g_s16(ctx, r27);
            H111_SYNC();
            if (!guest_call(ctx, PSO3_StatusSlot_EvalConditionByHandles_802788F0, bat, h, r25, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu))
                return h111g3_fail(ctx, bat, -0x6A);
        }
        {
            const u32 h = (u32)g_s16(ctx, r27);
            H111_SYNC();
            if (guest_call(ctx, PSO3_AbilityCtx_GetRecordById_Thunk2, bat, h)) r20++;
        }
        if ((s32)r21 > 8) return h111g3_fail(ctx, bat, -0x69);
        r21++;
        r29 += 2;
    }
    if ((s8)g_u8(ctx, r28 + CARDREC_KIND) != 0) return 1;
    if (r21 != 0 && r21 == r20) return 1;
    r18 = 7;
    r16 = g_u32(ctx, bat + r26 + BATCTX_SEAT_LEADER);
    r17 = UNIT_SUBS;
    do {
        const u32 h = (u32)g_s16(ctx, r16 + r17);
        H111_SYNC();
        if (guest_call(ctx, PSO3_Card_CanAct, bat, h)) return h111g3_fail(ctx, bat, -0x68);
        r18++;
        r17 += UNIT_SUB_STRIDE;
    } while ((s32)r18 < 0xF);
    return 1;
#undef H111_SYNC
}

/* helper from draft 5 */
/** helpers of group 5 */

/* r2-relative float constant address: lfs fN, off(r2) */

static float h111_g5_fmadds(CPUState* c, float a, float cc, float b) {
    double out = 0;
    ppc_fma(c, a, cc, b, true, false, false, &out);
    return (float)out;
}
static float h111_g5_fmsubs(CPUState* c, float a, float cc, float b) {
    double out = 0;
    ppc_fma(c, a, cc, b, true, true, false, &out);
    return (float)out;
}

/* fctiwz fpr[dst] = (int)value; stfd fpr[dst] -> [at]; returns the low word (the integer) */
static u32 h111_g5_fctiwz(CPUState* c, unsigned dst, double value, u32 at) {
    u64 v = 0, bits;
    if (ppc_fctiw(c, value, true, &v)) {
        union { u64 u; double d; } x; x.u = v; c->fpr[dst] = x.d;
    }
    {
        union { u64 u; double d; } x; x.d = c->fpr[dst]; bits = x.u;
    }
    g_w32(c, at, (u32)(bits >> 32));
    g_w32(c, at + 4, (u32)bits);
    return (u32)bits;
}

/* lfd into the ps0 half of fpr[r] only */
static void h111_g5_lfd(CPUState* c, unsigned r, u32 a) { c->fpr[r] = read_f64(c, a); }

enum { VEC3_X = 0, VEC3_Z = 8 };

/** 8002C480 PSO3_Vec3_NormalizeXZ (53 instructions). Normalises the X and Z floats (offsets 0 and 8) of the vector at
 *  r3 in place: v = v * (1 / sqrt(x*x + z*z)). A zero length writes the zero
 *  constant to X and Z, and so does a 1/sqrt that is infinite or NaN. Y (offset 4) is never touched. Arguments: r3 =
 *  vector. Result: r3 unchanged (or the IsInfOrNan result); f1 = the last float computed. The callee-saved f28-f31 are
 *  saved and restored (ps0 exact, ps1 through a single, as the psq_l / lfd epilogue does). */
void port_Vec3_NormalizeXZ(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    double old_ps0[4], old_ps1[4];
    for (int n = 0; n < 4; n++) { old_ps0[n] = ctx->fpr[28 + n]; old_ps1[n] = ctx->ps1[28 + n]; }
    port_frame_enter(ctx, 0x50);
    ctx->gpr[31] = self;
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x7CA4));               /* f32 0.0: the zero constant */
    set_fpr(ctx, 30, g_f32(ctx, self + VEC3_Z));                 /* z */
    set_fpr(ctx, 31, g_f32(ctx, self + VEC3_X));                 /* x */
    set_fpr(ctx, 0, (float)(ctx->fpr[30] * ctx->fpr[30]));        /* z*z */
    fmadds_to_fpr(ctx, 29, 31, 31, 0);                                 /* f29 = x*x + z*z */
    if (ctx->fpr[1] == ctx->fpr[29]) {                          /* length squared == 0 (NaN: not equal) */
        write_f32(ctx, self + VEC3_X, ctx->fpr[1]);
        write_f32(ctx, self + VEC3_Z, ctx->fpr[1]);
    } else {
        set_fpr(ctx, 1, ctx->fpr[29]);
        guest_call(ctx, PSO3_sqrtf_80015100);                           /* PSO3_sqrtf(f1) */
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x7C9C));           /* 1.0 */
        set_fpr(ctx, 28, (float)(ctx->fpr[0] / ctx->fpr[1]));     /* f28 = 1 / sqrt */
        set_fpr(ctx, 1, ctx->fpr[28]);
        if (guest_call(ctx, PSO3_TCameraCtrl_IsInfOrNan)) {                     /* PSO3_TCameraCtrl_IsInfOrNan(f1) */
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x7CA4));
            write_f32(ctx, self + VEC3_X, ctx->fpr[1]);
            write_f32(ctx, self + VEC3_Z, ctx->fpr[1]);
        } else {
            set_fpr(ctx, 2, (float)(ctx->fpr[31] * ctx->fpr[28]));
            set_fpr(ctx, 0, (float)(ctx->fpr[30] * ctx->fpr[28]));
            set_fpr(ctx, 1, (float)(ctx->fpr[29] * ctx->fpr[28]));
            write_f32(ctx, self + VEC3_X, ctx->fpr[2]);
            write_f32(ctx, self + VEC3_Z, ctx->fpr[0]);
        }
    }
    for (int n = 0; n < 4; n++) { ctx->fpr[28 + n] = old_ps0[n]; ctx->ps1[28 + n] = (double)(float)old_ps1[n]; }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

/* Float timer fields (port_Float_AccumulateByState). */
enum {
    FTIMER_VALUE = 0x0C, FTIMER_LIMIT = 0x10, FTIMER_STEP = 0x14, FTIMER_STATE = 0x18
};

/** 8009FF04 PSO3_Float_AccumulateByState (43 instructions). Accumulates the float at +0x14 into the one at +0xC of a
 * timer-like object, depending on the state word at +0x18: state 0 wraps the value down by the limit at +0x10 once it
 * reaches it; state 2 clamps it to limit - 1.0 (r2 constant) and sets the state word to 1 (Object_Set18One); other states
 * leave it unchanged (the sum is then not stored). Arg r3 = object. */
void port_Float_AccumulateByState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const f64 s0 = ctx->fpr[31], s1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, sp + 0x10, 31);
    ctx->gpr[31] = self;
    const s32 state = g_s32(ctx, self + FTIMER_STATE);
    set_fpr(ctx, 1, g_f32(ctx, self + FTIMER_VALUE));
    set_fpr(ctx, 0, g_f32(ctx, self + FTIMER_STEP));
    set_fpr(ctx, 31, (float)(ctx->fpr[1] + ctx->fpr[0]));
    if (state == 0) {
        set_fpr(ctx, 0, g_f32(ctx, self + FTIMER_LIMIT));
        if (ctx->fpr[31] > ctx->fpr[0] || ctx->fpr[31] == ctx->fpr[0])      /* fcmpo f31,f0; cror gt|eq */
            set_fpr(ctx, 31, (float)(ctx->fpr[31] - ctx->fpr[0]));
        write_f32(ctx, self + FTIMER_VALUE, ctx->fpr[31]);
    } else if (state == 2) {
        set_fpr(ctx, 1, g_f32(ctx, self + FTIMER_LIMIT));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x6E04));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
        if (ctx->fpr[31] > ctx->fpr[0] || ctx->fpr[31] == ctx->fpr[0]) {
            set_fpr(ctx, 31, ctx->fpr[0]);
            guest_call(ctx, PSO3_Object_Set18One, self);                            /* Object_Set18One: [+0x18] = 1 */
        }
        write_f32(ctx, self + FTIMER_VALUE, ctx->fpr[31]);
    }
    ctx->gpr[31] = old31;
    ctx->fpr[31] = s0; ctx->ps1[31] = (f64)(f32)s1;
    port_frame_leave(ctx, 0x20);
}

/* TODragonfly fields. */
enum {
    DFLY_STATE = 0xAC,         /* state number */
    DFLY_PERCH_TIMER = 0xCC,   /* calls spent perching */
    DFLY_SPEED_SCALE = 0x6C    /* f32 distance scale used for the new destination */
};

/** 800B3DFC PSO3_TODragonfly_State2_Perch (64 instructions). State 2 of the dragonfly: the perch timer (+0xCC) counts
 *  up each call; once it exceeds the limit the dragonfly picks a new destination, either fleeing (a player is within
 *  range: state 3) or a random one (state 1), and resets the timer. Argument: r3 = dragonfly object. */
void port_TODragonfly_State2_Perch(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 BIAS = G_BIAS; /* lis -0x7fc1; lfd -0x4180: the int-to-float magic double */
    ctx->gpr[31] = self;
    set_fpr(ctx, 2, g_f32(ctx, G_F32_30_0_06D0));              /* the perch time limit */
    ctx->fpr[1] = read_f64(ctx, BIAS);                              /* lfd: ps0 only */
    const u32 timer = g_u32(ctx, self + DFLY_PERCH_TIMER);
    g_w32(ctx, sp + 8, 0x43300000u);
    g_w32(ctx, sp + 0xC, timer ^ 0x80000000u);
    g_w32(ctx, self + DFLY_PERCH_TIMER, timer + 1);                          /* the timer counts up */
    const float timer_f = (float)(read_f64(ctx, sp + 8) - read_f64(ctx, BIAS));
    const float limit = (float)ctx->fpr[2];
    if (!(limit < timer_f)) {                                    /* fcmpo + bge: not over the limit yet */
        ctx->gpr[3] = self;
    } else {
        set_fpr(ctx, 1, g_f32(ctx, G_F32_1225_0));          /* the player-proximity radius */
        if (guest_call(ctx, PSO3_TODragonfly_AnyPlayerWithin, self) == 1) {           /* AnyPlayerWithin(self, radius) */
            set_fpr(ctx, 1, (float)(g_f32(ctx, G_F32_30_0_06D0) + g_f32(ctx, self + DFLY_SPEED_SCALE)));
            if (guest_call(ctx, PSO3_TODragonfly_PickNewDestination, self) == 1) {       /* PickNewDestination(self, distance) */
                ctx->gpr[3] = 3;                                 /* state 3 */
                g_w32(ctx, self + DFLY_STATE, 3);
                g_w32(ctx, self + DFLY_PERCH_TIMER, 0);
            }
        } else {
            const u32 r = guest_call(ctx, SDK_rand);          /* rand() */
            g_w32(ctx, sp + 0xC, r ^ 0x80000000u);
            g_w32(ctx, sp + 8, 0x43300000u);
            ctx->fpr[1] = read_f64(ctx, BIAS);
            const float rf = (float)(read_f64(ctx, sp + 8) - read_f64(ctx, BIAS));
            const float scaled = g_f32(ctx, G_DFLY_RAND_SCALE) * rf;
            const float spread = h111_g5_fmsubs(ctx, g_f32(ctx, G_F32_TWO_06E4), scaled,
                                                g_f32(ctx, G_F32_ONE_06C0));
            set_fpr(ctx, 1, (float)(g_f32(ctx, self + DFLY_SPEED_SCALE) * spread));
            if (guest_call(ctx, PSO3_TODragonfly_PickNewDestination, self) == 1) {       /* PickNewDestination(self, distance) */
                ctx->gpr[3] = 1;                                 /* state 1 */
                g_w32(ctx, self + DFLY_STATE, 1);
                g_w32(ctx, self + DFLY_PERCH_TIMER, 0);
            }
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* Field offsets used by the rain object, the rain drops and the camera object it follows. */
enum {
    RAIN_VTABLE = 0x18,        /* vtable word */
    RAIN_DROPS = 0x1C,         /* first drop slot */
    RAIN_DROP_COUNT = 0x21C,   /* number of drop slots (at most 16) */
    RAIN_DROP_STRIDE = 0x20,   /* bytes per drop slot */
    DROP_ACTIVE = 0,           /* word: 1 = active */
    DROP_X = 4, DROP_Y = 8, DROP_Z = 0xC,                 /* f32 position */
    DROP_VX = 0x10, DROP_VY = 0x14, DROP_VZ = 0x18,       /* f32 drift / fall speed */
    DROP_START = 0x1C,         /* f32 start value */
    CAMOBJ_X = 0x178, CAMOBJ_Y = 0x17C, CAMOBJ_Z = 0x180, /* f32 camera object position */
    CAMOBJ_ANGLE = 0x194       /* angle of the camera object */
};

/** 800C00A4 PSO3_TObjRain_SpawnDrops (149 instructions). Fills every rain-drop slot (32 bytes each, from +0x1C, count at
 *  +0x21C) with a random position on a ring around the camera object (global at r13-0x5DB8: position +0x178..+0x180,
 *  angle +0x194), a random fall speed/drift, a start value and the "active" flag. Callee-saved f20..f31 are saved in the
 *  0x110 frame (stfd + psq_st) and given back at exit; the port keeps its working values in C locals. */
static float h111_g4_rand_scaled(CPUState* ctx, u32 at, double bias, double scale, u32* xored) {
    const u32 r = guest_call(ctx, SDK_rand);              /* rand() */
    const u32 x = r ^ 0x80000000u;                           /* xoris r, r, 0x8000 */
    g_w32(ctx, at, 0x43300000u);                             /* magic double 0x43300000:x */
    g_w32(ctx, at + 4, x);
    *xored = x;
    const float v = (float)(read_f64(ctx, at) - bias);          /* fsubs: the signed random value */
    return (float)(scale * v);                               /* fmuls */
}

void port_TObjRain_SpawnDrops(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x110);
    double save0[32], save1[32];
    for (unsigned r = 20; r <= 31; r++) {
        save0[r] = ctx->fpr[r]; save1[r] = ctx->ps1[r];
        port_save_fpr(ctx, sp + 0x50 + 0x10 * (r - 20), r);    /* stfd rN, off ; psq_st rN, off+8 */
    }
    const double bias = read_f64(ctx, G_RAIN_BIAS_S32_F64);              /* lis -0x7fc1; lfd -0x2ff8: 2^52+2^31 magic */
    u32 xored = ctx->gpr[3];
    const double f26 = g_f32(ctx, GUEST_R2 - 0x6ADC);         /* scale: random value -> unit range */
    const double f27 = g_f32(ctx, GUEST_R2 - 0x6AE0);
    const double f28 = g_f32(ctx, GUEST_R2 - 0x6AD4);
    const double f29 = g_f32(ctx, GUEST_R2 - 0x6AD8);
    const double f30 = g_f32(ctx, GUEST_R2 - 0x6AD0);
    const double f31 = g_f32(ctx, GUEST_R2 - 0x6ACC);
    const double f22 = g_f32(ctx, GUEST_R2 - 0x6AC4);
    const double f23 = g_f32(ctx, GUEST_R2 - 0x6AC8);
    const double f24 = g_f32(ctx, GUEST_R2 - 0x6AC0);
    u32 drop = self + RAIN_DROPS;                                   /* r28: the current slot */
    for (u32 i = 0; i < g_u32(ctx, self + RAIN_DROP_COUNT); i++) {
        /* radius */
        const double radius = (float)(f27 * h111_g4_rand_scaled(ctx, sp + 8, bias, f26, &xored));   /* f21 */
        /* angle: (f29 * (f28 - f27 * rnd)) truncated, minus the camera angle */
        const double rnd = h111_g4_rand_scaled(ctx, sp + 0x10, bias, f26, &xored);
        const u32 camobj = g_u32(ctx, G_GAME_CAMERA_OBJ);
        ctx->gpr[3] = camobj;
        const u32 camAngle = g_u32(ctx, camobj + CAMOBJ_ANGLE);
        double v;
        ppc_fma(ctx, f27, rnd, f28, true, true, true, &v);    /* fnmsubs f0, f27, f0, f28 */
        v = (float)(f29 * v);                                 /* fmuls */
        u64 bits;
        if (!ppc_fctiw(ctx, v, true, &bits)) { union { double d; u64 u; } q = { v }; bits = q.u; }   /* fctiwz */
        g_w32(ctx, sp + 0x18, (u32)(bits >> 32));             /* stfd f0, 0x18(r1) */
        g_w32(ctx, sp + 0x1C, (u32)bits);
        const u32 angle = g_u32(ctx, sp + 0x1C) - camAngle;   /* r29 */
        ctx->gpr[3] = angle;
        guest_call(ctx, PSO3_Nj_Cos_8038479C, angle);
        const double dx = (float)(radius * ctx->fpr[1]);      /* f20 */
        ctx->gpr[3] = angle;
        guest_call(ctx, PSO3_Nj_Sin_80384780, angle);
        set_fpr(ctx, 1, (float)(radius * ctx->fpr[1]));         /* f1 = radius * sin */
        ctx->gpr[3] = g_u32(ctx, G_GAME_CAMERA_OBJ);
        write_f32(ctx, drop + DROP_X, (float)(g_f32(ctx, ctx->gpr[3] + CAMOBJ_X) + dx));
        ctx->gpr[3] = g_u32(ctx, G_GAME_CAMERA_OBJ);
        write_f32(ctx, drop + DROP_Y, (float)(f30 + g_f32(ctx, ctx->gpr[3] + CAMOBJ_Y)));
        ctx->gpr[3] = g_u32(ctx, G_GAME_CAMERA_OBJ);
        write_f32(ctx, drop + DROP_Z, (float)(g_f32(ctx, ctx->gpr[3] + CAMOBJ_Z) + ctx->fpr[1]));
        /* drift x */
        v = (float)(f31 * h111_g4_rand_scaled(ctx, sp + 0x20, bias, f26, &xored));
        write_f32(ctx, drop + DROP_VX, v);
        /* fall speed: -(f22 * rnd + f23) */
        const double rnd2 = h111_g4_rand_scaled(ctx, sp + 0x28, bias, f26, &xored);
        ppc_fma(ctx, f22, rnd2, f23, true, false, true, &v);  /* fnmadds f0, f22, f0, f23 */
        write_f32(ctx, drop + DROP_VY, v);
        /* drift z */
        v = (float)(f31 * h111_g4_rand_scaled(ctx, sp + 0x30, bias, f26, &xored));
        write_f32(ctx, drop + DROP_VZ, v);
        ctx->gpr[3] = xored;                                  /* the last xoris went into r3 */
        write_f32(ctx, drop + DROP_START, f24);
        g_w32(ctx, drop + DROP_ACTIVE, 1);                                  /* slot is active */
        drop += RAIN_DROP_STRIDE;
    }
    for (unsigned r = 20; r <= 31; r++) {
        ctx->fpr[r] = save0[r];
        ctx->ps1[r] = (double)(float)save1[r];                /* psq_l: ps1 through a single */
    }
    port_frame_leave(ctx, 0x110);
}

/** 800C0338 PSO3_TObjRain_Dtor (22 instructions). Destructor: sets the vtable word (+0x18) to the base class's, runs the
 *  object base destructor and frees the block when the delete flag (arg4, signed 16 bit) is positive. Returns self. */
void port_TObjRain_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (self) {
        g_w32(ctx, self + RAIN_VTABLE, VTABLE_TObjRain);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/** 800C0390 PSO3_TObjRain_Ctor (25 instructions). Constructs a rain object: runs the TObject constructor
 *  (self, parent = arg4), installs the rain vtable (0x8044F340) and the class word, stores the drop count
 *  (arg5, at most 16) at +0x21C and spawns the drops. Returns self. */
void port_TObjRain_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], count = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = count;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);
    g_w32(ctx, self + RAIN_VTABLE, VTABLE_TObjRain);   /* vtable */
    g_w32(ctx, self, g_u32(ctx, G_PTR_CLASSNAME_TOBJRAIN));
    g_w32(ctx, self + RAIN_DROP_COUNT, count > 0x10 ? 0x10 : count);            /* number of drops, capped at 16 */
    guest_call(ctx, PSO3_TObjRain_SpawnDrops, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Player object fields used by the photon chair action. */
enum {
    PCHAIR_ENABLED = 0x328,       /* s16: non-zero = the chair action may be started */
    PCHAIR_TIMERS = 0x34C,        /* embedded sub-object holding the two net-send timers */
    PCHAIR_BUTTON_MAP = 0x550,    /* embedded action-button map */
    /* stack: the two net records built in the frame (header at +0, object id at +2, value at +4) */
    STK_PCHAIR_REC_AF = 8, STK_PCHAIR_REC_AF_ID = 0x0A, STK_PCHAIR_REC_AF_VALUE = 0x0C,
    STK_PCHAIR_REC_B0 = 0x10, STK_PCHAIR_REC_B0_ID = 0x12, STK_PCHAIR_REC_B0_VALUE = 0x14,
    STK_PCHAIR_SAVED_F31 = 0x20   /* callee-saved f31 */
};
#define PCHAIR_SEND_THRESHOLD (GUEST_R2 - 0x6908)   /* f32 0.1: smallest button-map float that sends record 0xAF */

/** 800DE59C PSO3_Object_ProcessSub34cC (9 instructions). Calls PSO3_Object_GetCC on the sub-object embedded at
 *  offset 0x34C of r3 and returns its result. */
void port_Object_ProcessSub34cC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    /* a tail call: GetCC of the timer sub-object, its result stays in r3 */
    guest_call(ctx, PSO3_Object_GetCC, self + PCHAIR_TIMERS);
    port_frame_leave(ctx, 0x10);
}

/** 800DE9DC PSO3_PlayerAct_PhotonChair_Control (106 instructions). Per-frame control of the photon chair player
 * action: while no flag-0x100 is set and the player halfword at +0x328 is non-zero, the action button (map index 2) or
 * the Ctrl+key shortcuts (0x24 / 0x18 keys) start action 1 (DoAction(self, 1, 5)); otherwise it counts down the two
 * timers at +0x34C and, when a timer is idle, sends a net record 0xB0 (button 4 pressed) or 0xAF (float at the
 * sub-object >= r2 constant). Net send (PSO3_Net_SendViaDispatch) and keyboard queue reads are host-side effects. */
void port_PlayerAct_PhotonChair_Control(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const f64 saved_f31_ps0 = ctx->fpr[31], saved_f31_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + STK_PCHAIR_SAVED_F31, 31);
    ctx->gpr[30] = self;
    /* step 1: decide whether the chair action starts (button map index 2, or the Ctrl key shortcuts) */
    int start_action = 0;
    if (!guest_call(ctx, PSO3_TObj_HasFlag334_100, self) && g_s16(ctx, self + PCHAIR_ENABLED) != 0) {
        if (guest_call(ctx, PSO3_ActionButtonMap_IsPressed, self + PCHAIR_BUTTON_MAP, 2)) start_action = 1;
        else {
            if (!guest_call(ctx, PSO3_Object_Get334Bit27, self) && guest_call(ctx, PSO3_Kbd_IsCtrlHeldGlobal) &&
                guest_call(ctx, PSO3_Kbd_HasQueuedChar, 0x24)) start_action = 1;
            if (!start_action && guest_call(ctx, PSO3_Object_Get334Bit27, self) && guest_call(ctx, PSO3_Kbd_IsCtrlHeldGlobal) &&
                guest_call(ctx, PSO3_Kbd_HasQueuedChar, 0x18)) start_action = 1;
        }
    }
    /* step 2: start the action, or run the two timers that send the net records */
    if (start_action) {
        guest_call(ctx, PSO3_TObjPlayer_DoAction, self, 1, 5);
    } else {
        /* r31 keeps the button map value that goes into the net records, f31 the map float */
        ctx->gpr[31] = guest_call(ctx, PSO3_Object_GetSubField1c, self + PCHAIR_BUTTON_MAP);
        const u32 map_value = ctx->gpr[31];
        guest_call(ctx, PSO3_Object_GetSubFloat24, self + PCHAIR_BUTTON_MAP);
        ctx->fpr[31] = ctx->fpr[1]; ctx->ps1[31] = ctx->ps1[1];
        /* timer 8 running: count down, else a pressed button 4 sends record 0xB0 (timer 8 = 8); then the same with timer 6 and record 0xAF (map float >= 0.1) */
        if (!guest_call(ctx, PSO3_Object_IsTimer8Zero, self + PCHAIR_TIMERS)) {
            guest_call(ctx, PSO3_Object_DecTimer8, self + PCHAIR_TIMERS);                   /* timer 8 counts down */
        } else if (!guest_call(ctx, PSO3_TObj_HasFlag334_100, self) && guest_call(ctx, PSO3_ActionButtonMap_IsPressed, self + PCHAIR_BUTTON_MAP, 4)) {
            guest_call(ctx, PSO3_Object_Set8Eight, self + PCHAIR_TIMERS);                   /* timer 8 = 8 */
            guest_call(ctx, PSO3_Record_InitKindB0, sp + STK_PCHAIR_REC_B0);                      /* record kind 0xB0 */
            const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
            g_w16(ctx, sp + STK_PCHAIR_REC_B0_ID, id);
            g_w32(ctx, sp + STK_PCHAIR_REC_B0_VALUE, map_value);
            guest_call(ctx, PSO3_Net_SendViaDispatch_Thunk7, sp + STK_PCHAIR_REC_B0);                      /* send */
        } else if (!guest_call(ctx, PSO3_Object_IsTimer6Zero, self + PCHAIR_TIMERS)) {
            guest_call(ctx, PSO3_Object_DecTimer6, self + PCHAIR_TIMERS);                   /* timer 6 counts down */
        } else {
            set_fpr(ctx, 0, g_f32(ctx, PCHAIR_SEND_THRESHOLD));
            if (ctx->fpr[31] > ctx->fpr[0] || ctx->fpr[31] == ctx->fpr[0]) {
                guest_call(ctx, PSO3_Object_Set6Eight, self + PCHAIR_TIMERS);               /* timer 6 = 8 */
                guest_call(ctx, PSO3_Record_InitKindAF, sp + STK_PCHAIR_REC_AF);                     /* record kind 0xAF */
                const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, self);
                g_w16(ctx, sp + STK_PCHAIR_REC_AF_ID, id);
                g_w32(ctx, sp + STK_PCHAIR_REC_AF_VALUE, map_value);
                guest_call(ctx, PSO3_Net_SendViaDispatch_Thunk8, sp + STK_PCHAIR_REC_AF);                     /* send */
            }
        }
    }
    /* step 3: give the callee-saved registers back */
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->fpr[31] = saved_f31_ps0; ctx->ps1[31] = (f64)(f32)saved_f31_ps1;
    port_frame_leave(ctx, 0x30);
}

/* The two s16 countdown timers of the photon chair sub-object. */
enum { OBJTIMER_6 = 6, OBJTIMER_8 = 8 };

/** 800DEBE4 PSO3_Object_IsTimer6Zero (6 instructions). Returns 1 when the signed halfword at offset 6 of r3 is zero
 *  (or negative: cntlzw gives 0 for a negative value and the rotate-mask of 1 by 0 is 1 as well), else 0. */
void port_Object_IsTimer6Zero(CPUState* ctx) {
    const s32 timer = g_s16(ctx, ctx->gpr[3] + OBJTIMER_6);
    /* cntlzw / rlwnm idiom reduced to a compare: 1 when the timer is zero or negative */
    ctx->gpr[3] = timer <= 0 ? 1 : 0;
}

/** 800DEC5C PSO3_Object_IsTimer8Zero (6 instructions). Returns 1 when the s16 at +8 is zero or negative
 *  (cntlzw + rlwnm idiom: rotate 1 left by the leading-zero count, keep bit 0), else 0. Argument: r3 = object. */
void port_Object_IsTimer8Zero(CPUState* ctx) {
    const s32 value = g_s16(ctx, ctx->gpr[3] + OBJTIMER_8);
    /* cntlzw: number of leading zero bits (32 for zero) */
    const u32 leading_zeros = value ? (u32)__builtin_clz((u32)value) : 32u;
    const u32 rotate_count = leading_zeros & 31u;
    /* rlwnm 1 rotated left by the count: bit 0 is set only when the count is 32 (the value was zero) */
    const u32 rotated = rotate_count ? ((1u << rotate_count) | (1u >> (32 - rotate_count))) : 1u;
    /* r0 and r3 both end up holding the result */
    ctx->gpr[0] = rotated & 1u;
    ctx->gpr[3] = rotated & 1u;
}

/* Stack slot of the word read from the quest-opcode stream. */
enum { STK_STREAM_WORD = 8 };

/** 8010A234 PSO3_MoveAndByteSwap32_2 (19 instructions). Reads the next 32-bit word from the input stream
 *  (buffer pointer at r13-0x5510, position at r13-0x54F0) into a stack slot, advances the position by 4,
 *  byte-swaps the word in place and returns it. */
void port_MoveAndByteSwap32_2(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* step 1: the next word of the stream lies at buffer pointer + position */
    const u32 stream_ptr = g_u32(ctx, G_TEXT_MARKUP_BASE_8057CA10) + g_u32(ctx, G_QOPC_SCRIPT_POS);
    /* step 2: copy it to the stack slot and advance the position */
    guest_call(ctx, SDK_memmove, sp + STK_STREAM_WORD, stream_ptr, 4);                    /* memmove(word, buffer + position, 4) */
    g_w32(ctx, G_QOPC_SCRIPT_POS, g_u32(ctx, G_QOPC_SCRIPT_POS) + 4);
    /* step 3: swap it in place and return it */
    guest_call(ctx, PSO3_ByteSwap32InPlace, sp + STK_STREAM_WORD);
    ctx->gpr[3] = g_u32(ctx, sp + STK_STREAM_WORD);
    port_frame_leave(ctx, 0x10);
}

/* Save slot table (pointer in the small-data area at r13-0x5414): 7 slots of SAVESLOT_STRIDE bytes. */
enum {
    SAVESLOT_COUNT = 7,
    SAVESLOT_STRIDE = 0x39B4,
    SAVESLOT_WORD_368 = 0x368,    /* copied to the info block */
    SAVESLOT_SUMMARY = 0x374,     /* its address goes to the info block */
    SAVESLOT_WORD_39AC = 0x39AC,  /* copied to the info block */
    SAVESLOT_WORD_42C = 0x42C,    /* copied to the info block */
    SAVESLOT_RECORD = 0x420       /* the slot record Thunk7 returns the address of */
};
#define SAVESLOT_INFO_BLOCK G_SAVESLOT_INFO_BLOCK   /* 4 words filled for the caller */

/** 80116410 PSO3_SaveSlot_IsUsed_Thunk (33 instructions). For a used save slot (index < 7) copies four words of the slot
 *  (address of slot+0x374 and the words at +0x368, +0x39AC, +0x42C) into the global block at 0x804A7BE0 and returns
 *  that block's address; returns 0 for an unused or out-of-range slot. Argument: r3 = slot index. */
void port_SaveSlot_IsUsed_Thunk(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = index;
    if (index >= SAVESLOT_COUNT) {
        ctx->gpr[3] = 0;
    } else if (guest_call(ctx, PSO3_SaveSlot_IsUsed, g_u32(ctx, G_SAVE_BLOCK_B_8057CB0C), index) == 0) {   /* SaveSlot_IsUsed */
        ctx->gpr[3] = 0;
    } else {
        /* a used slot: fill the info block with four words of the slot and return its address */
        const u32 slot = g_u32(ctx, G_SAVE_BLOCK_B_8057CB0C) + index * SAVESLOT_STRIDE;
        const u32 block = SAVESLOT_INFO_BLOCK;                           /* lis -0x7fb6; stwu 0x7be0 */
        g_w32(ctx, block, slot + SAVESLOT_SUMMARY);
        g_w32(ctx, block + 4, g_u32(ctx, slot + SAVESLOT_WORD_368));
        g_w32(ctx, block + 8, g_u32(ctx, slot + SAVESLOT_WORD_39AC));
        g_w32(ctx, block + 0xC, g_u32(ctx, slot + SAVESLOT_WORD_42C));
        ctx->gpr[3] = block;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80116494 PSO3_SaveSlot_IsUsed_Thunk7 (21 instructions). Returns the address of the used save slot's record at
 *  slot+0x420 (slot = table + index*0x39B4), or 0 when the slot is not used. Argument: r3 = slot index. */
void port_SaveSlot_IsUsed_Thunk7(CPUState* ctx) {
    const u32 index = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = index;
    /* a used slot returns the address of its record, an unused one 0 */
    if (guest_call(ctx, PSO3_SaveSlot_IsUsed, g_u32(ctx, G_SAVE_BLOCK_B_8057CB0C), index) != 0)   /* SaveSlot_IsUsed */
        ctx->gpr[3] = g_u32(ctx, G_SAVE_BLOCK_B_8057CB0C) + (index * SAVESLOT_STRIDE + SAVESLOT_RECORD);
    else
        ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TAdChrMoveEffectGC: a trail of MFX_TRAIL_COUNT strips of MFX_ENTRY_SIZE bytes; entry i starts at self + i * MFX_ENTRY_SIZE. */
enum {
    MFX_STARTED = 0x1C,           /* s32: number of strips started so far */
    MFX_ACTIVE = 0x20,            /* s32: the effect is running */
    MFX_TRAIL_COUNT = 0x10,
    MFX_ENTRY_SIZE = 0x38,
    MFX_RESTART_AT = 0x28,        /* started count after which the strips are reset */
    MFX_MOVE_FRAMES = 0x1E,       /* frames a strip moves before it holds its end values */
    /* fields of one entry, relative to the entry */
    MFX_START_X = 0x24, MFX_START_Y = 0x28,       /* f32 start position */
    MFX_END_X = 0x2C, MFX_END_Y = 0x30,           /* f32 end position */
    MFX_START_COLOR = 0x34, MFX_END_COLOR = 0x38, /* 4 colour bytes each */
    MFX_SIZE_X = 0x3C, MFX_SIZE_Y = 0x40,         /* f32 strip extent */
    MFX_POS_X = 0x44, MFX_POS_Y = 0x48,           /* f32 current position */
    MFX_COLOR = 0x4C,             /* 4 current colour bytes */
    MFX_FADE = 0x50,              /* u8 fade value */
    MFX_FLAGS = 0x54,             /* bit 0 = the strip has started */
    MFX_AGE = 0x58,               /* s32 frames since the strip started */
    /* DrawStrips stack: the strip description handed to DrawColoredStrip2D and its arrays */
    STK_MFX_COLOR_ARRAY = 8,      /* 4 vertex colours */
    STK_MFX_STRIP = 0x18,         /* description: +0 -> positions, +4 -> colours, +8 flags (0), +0xC vertex count (4) */
    STK_MFX_STRIP_COLORS = 0x1C, STK_MFX_STRIP_FLAGS = 0x20, STK_MFX_STRIP_COUNT = 0x24,
    STK_MFX_POS_ARRAY = 0x28,     /* 4 vertex positions */
    STK_MFX_MAGIC_HI = 0x48, STK_MFX_MAGIC_LO = 0x4C   /* int -> float magic double */
};
#define MFX_FADE_SLOPE (GUEST_R2 - 0x4C14)    /* f32 1e-5: fade slope per entry index */
#define MFX_FADE_BASE (GUEST_R2 - 0x4C18)     /* f32 -1.01: fade value of entry 0 */
#define MFX_STEP_DIV CONST_POOL(-0x4C10)      /* f32 14.4: divisor of the per-frame step */
#define MFX_FRAMES_F CONST_POOL(-0x4C0C)      /* f32 30.0: MFX_MOVE_FRAMES as a float */
#define MFX_HALF CONST_POOL(-0x4C08)          /* f32 0.5: rounding offset of the colour steps */

/** 801CA530 PSO3_TAdChrMoveEffectGC_DrawStrips (102 instructions). If the effect is active (+0x20), draws one coloured 2D
 *  strip for each of its 16 trail entries (0x38 bytes each from +0x40) whose flag bit 0 (+0x54) is set: builds a 4-vertex
 *  strip description on the stack (vertex array at sp+8, position array at sp+0x28; sp+0x18 / sp+0x1C point at them) and
 *  calls PSO3_Gfx_DrawColoredStrip2D with a fade value derived from the entry index. */
void port_TAdChrMoveEffectGC_DrawStrips(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x70);
    /* only a running effect draws */
    if (g_s32(ctx, self + MFX_ACTIVE) != 0) {
        u32 off = 0;                                          /* r28: 0x38 * index */
        for (s32 i = 0; i < MFX_TRAIL_COUNT; i++, off += MFX_ENTRY_SIZE) {
            const u32 e = self + off;                         /* r31: the trail entry (fields at e+0x3C..e+0x54) */
            /* one coloured strip per started trail entry */
            if (!(g_u32(ctx, e + MFX_FLAGS) & 1)) continue;
            /* build the strip description: positions, colours, flags 0, 4 vertices */
            g_w32(ctx, sp + STK_MFX_STRIP, sp + STK_MFX_POS_ARRAY);
            g_w32(ctx, sp + STK_MFX_STRIP_COLORS, sp + STK_MFX_COLOR_ARRAY);
            g_w32(ctx, sp + STK_MFX_STRIP_FLAGS, 0);
            g_w32(ctx, sp + STK_MFX_STRIP_COUNT, 4);
            /* vertex 0 of the positions = the entry position; its colour = the entry colour with the fade byte as 4th channel */
            guest_call(ctx, PSO3_Vec2_Copy_8002AE98, sp + STK_MFX_POS_ARRAY, e + MFX_POS_X, 0, sp + STK_MFX_COLOR_ARRAY);
            const u32 colour = e + MFX_COLOR;                      /* r27 */
            guest_call(ctx, PSO3_Copy4Bytes_b, g_u32(ctx, sp + STK_MFX_STRIP_COLORS), colour);
            g_w8(ctx, g_u32(ctx, sp + STK_MFX_STRIP_COLORS) + 3, g_u8(ctx, e + MFX_FADE));
            g_w32(ctx, g_u32(ctx, sp + STK_MFX_STRIP) + 8, g_u32(ctx, e + MFX_POS_X));    /* lfs/stfs of the same word */
            write_f32(ctx, g_u32(ctx, sp + STK_MFX_STRIP) + 0xC, (float)((double)g_f32(ctx, e + MFX_POS_Y) + g_f32(ctx, e + MFX_SIZE_Y)));
            guest_call(ctx, PSO3_Copy4Bytes_b, g_u32(ctx, sp + STK_MFX_STRIP_COLORS) + 4, colour);
            g_w8(ctx, g_u32(ctx, sp + STK_MFX_STRIP_COLORS) + 7, g_u8(ctx, e + MFX_FADE));
            write_f32(ctx, g_u32(ctx, sp + STK_MFX_STRIP) + 0x10, (float)((double)g_f32(ctx, e + MFX_POS_X) + g_f32(ctx, e + MFX_SIZE_X)));
            write_f32(ctx, g_u32(ctx, sp + STK_MFX_STRIP) + 0x14, (float)((double)g_f32(ctx, e + MFX_POS_Y) + g_f32(ctx, e + MFX_SIZE_Y)));
            guest_call(ctx, PSO3_Copy4Bytes_b, g_u32(ctx, sp + STK_MFX_STRIP_COLORS) + 8, colour);
            g_w8(ctx, g_u32(ctx, sp + STK_MFX_STRIP_COLORS) + 0xB, g_u8(ctx, e + MFX_FADE));
            write_f32(ctx, g_u32(ctx, sp + STK_MFX_STRIP) + 0x18, (float)((double)g_f32(ctx, e + MFX_POS_X) + g_f32(ctx, e + MFX_SIZE_X)));
            g_w32(ctx, g_u32(ctx, sp + STK_MFX_STRIP) + 0x1C, g_u32(ctx, e + MFX_POS_Y));
            guest_call(ctx, PSO3_Copy4Bytes_b, g_u32(ctx, sp + STK_MFX_STRIP_COLORS) + 0xC, colour);
            /* the draw call gets a fade value that grows with the entry index */
            /* fade = f3 * (float)i + f0 through the 0x43300000 magic double */
            g_w32(ctx, sp + STK_MFX_MAGIC_LO, (u32)i ^ 0x80000000u);
            g_w32(ctx, sp + STK_MFX_MAGIC_HI, 0x43300000u);
            ctx->fpr[2] = read_f64(ctx, G_BIAS_80413990);            /* lis -0x7fbf; lfd 0x3990 */
            set_fpr(ctx, 3, g_f32(ctx, MFX_FADE_SLOPE));
            set_fpr(ctx, 0, g_f32(ctx, MFX_FADE_BASE));
            ctx->fpr[1] = read_f64(ctx, sp + STK_MFX_MAGIC_HI);
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2])); /* fsubs */
            fmadds_to_fpr(ctx, 1, 3, 1, 0);                          /* fmadds f1, f3, f1, f0 */
            g_w8(ctx, g_u32(ctx, sp + STK_MFX_STRIP_COLORS) + 0xF, g_u8(ctx, e + MFX_FADE));
            guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D_800FC024, sp + STK_MFX_STRIP, 4, 7, g_u32(ctx, sp + STK_MFX_STRIP_COLORS));
        }
    }
    port_frame_leave(ctx, 0x70);
}

/** 801CA6C8 PSO3_TAdChrMoveEffectGC_Render (27 instructions). Unless the draw-line controller instance equals 1, sets the
 *  colour blending mode (0,8) and (1,10), draws the strips, then restores blending (0,8) and (1,6). */
void port_TAdChrMoveEffectGC_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* nothing is drawn when the draw-line controller instance is 1 */
    if (guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance) != 1) {
        /* set the colour blending modes for the strips */
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 0xA);
        /* draw the trail */
        guest_call(ctx, PSO3_TAdChrMoveEffectGC_DrawStrips, self);                   /* DrawStrips */
        /* restore the default blending */
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 6);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801CA7A8 PSO3_TAdChrMoveEffectGC_Update (175 instructions). Per-frame update of the character move effect: a trail
 *  of 16 strip elements (0x38 bytes each from +0x24; +0x1C = number of started strips, +0x20 = active flag). Started
 *  strips advance their position (+0x44/+0x48) and colour (+0x4C..+0x4F) a step per frame from the start values
 *  (+0x24.., +0x34..) towards the end values (+0x2C.., +0x38..) for 30 frames, then hold the end values and fade the
 *  alpha-like byte (+0x50). Argument: r3 = effect object. */
void port_TAdChrMoveEffectGC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[29] = self;
    /* only a running effect updates */
    if (g_u32(ctx, self + MFX_ACTIVE) != 0) {
        u32 r3 = self;
        /* step 1: one more strip has started; every strip gets its flag when its turn comes, and the trail restarts after MFX_RESTART_AT */
        const s32 started = (s32)g_u32(ctx, self + MFX_STARTED) + 1;
        g_w32(ctx, self + MFX_STARTED, (u32)started);
        if (started < MFX_TRAIL_COUNT + 1) {                                     /* mark the strip that starts now as active */
            const u32 strip = self + (u32)started * MFX_ENTRY_SIZE;
            g_w32(ctx, strip + MFX_FLAGS, g_u32(ctx, strip + MFX_FLAGS) | 1u);
            r3 = strip;
        } else if (started > MFX_RESTART_AT) {
            r3 = guest_call(ctx, PSO3_TAdChrMoveEffectGC_ResetStrips, self);              /* ResetStrips(self) */
        }
        /* step 2: advance every started strip */
        for (s32 i = 0; i < MFX_TRAIL_COUNT; i++) {
            const u32 e = self + (u32)i * MFX_ENTRY_SIZE;
            /* r28 / r30 / r31 mirror the original loop registers (offset, index, entry) */
            ctx->gpr[30] = (u32)i;
            ctx->gpr[28] = (u32)i * MFX_ENTRY_SIZE;
            ctx->gpr[31] = e;
            if ((g_u32(ctx, e + MFX_FLAGS) & 1u) == 0) continue;       /* strip not started */
            const s32 age = g_s32(ctx, e + MFX_AGE);
            if (age < MFX_MOVE_FRAMES) {
                /* ---- still moving: per-frame step = (end - start) / c10, eased by age ---- */
                const u32 BIAS = G_BIAS_80413990;                     /* lis -0x7fbf; lfd 0x3990 */
                const float x2c = g_f32(ctx, e + MFX_END_X), x24 = g_f32(ctx, e + MFX_START_X);
                set_fpr(ctx, 1, g_f32(ctx, e + MFX_END_Y));
                const float x28 = g_f32(ctx, e + MFX_START_Y);
                const float dxs = x2c - x24;
                const float c10 = g_f32(ctx, MFX_STEP_DIV);
                const float dys = g_f32(ctx, e + MFX_END_Y) - x28;
                const float c0c = g_f32(ctx, MFX_FRAMES_F);
                const float dx = dxs / c10;
                const u32 magic_lo = (u32)age ^ 0x80000000u;
                g_w32(ctx, sp + 0xC, magic_lo);
                g_w32(ctx, sp + 8, 0x43300000u);
                const double age_a = read_f64(ctx, sp + 8);
                g_w32(ctx, sp + 0x14, magic_lo);
                const float dy = dys / c10;
                g_w32(ctx, sp + 0x10, 0x43300000u);
                const double age_b = read_f64(ctx, sp + 0x10);
                const double bias = read_f64(ctx, BIAS);
                const float ndx = -dx / c0c;
                const float ndy = -dy / c0c;
                const float step_x = h111_g5_fmadds(ctx, ndx, (float)(age_a - bias), dx);
                const float step_y = h111_g5_fmadds(ctx, ndy, (float)(age_b - bias), dy);
                set_fpr(ctx, 1, step_y);
                if (age == 0) {                                   /* first frame: start at the start values */
                    guest_call(ctx, PSO3_Vec2_Copy_8002AE98, e + MFX_POS_X, e + MFX_START_X);   /* Vec2_Copy */
                    guest_call(ctx, PSO3_Copy4Bytes_b, e + MFX_COLOR, e + MFX_START_COLOR);   /* Copy4Bytes_b */
                } else {
                    const float c08 = g_f32(ctx, MFX_HALF);
                    set_fpr(ctx, 3, c08);
                    g_w32(ctx, sp + 0x20, 0x43300000u);
                    write_f32(ctx, e + MFX_POS_X, (float)(g_f32(ctx, e + MFX_POS_X) + step_x));
                    g_w32(ctx, sp + 0x10, 0x43300000u);
                    write_f32(ctx, e + MFX_POS_Y, (float)(g_f32(ctx, e + MFX_POS_Y) + step_y));
                    g_w32(ctx, sp + 8, 0x43300000u);
                    g_w32(ctx, sp + 0x18, 0x43300000u);
                    /* colour deltas (end - start) per channel, as magic-double ints in the frame */
                    g_w32(ctx, sp + 0x24, (g_u8(ctx, e + MFX_END_COLOR + 3) - g_u8(ctx, e + MFX_START_COLOR + 3)) ^ 0x80000000u);
                    g_w32(ctx, sp + 0x14, (g_u8(ctx, e + MFX_END_COLOR) - g_u8(ctx, e + MFX_START_COLOR)) ^ 0x80000000u);
                    g_w32(ctx, sp + 0xC, (g_u8(ctx, e + MFX_END_COLOR + 1) - g_u8(ctx, e + MFX_START_COLOR + 1)) ^ 0x80000000u);
                    const float ch_a = (float)(read_f64(ctx, sp + 0x20) - bias) / c0c;   /* +0x4F */
                    g_w32(ctx, sp + 0x1C, (g_u8(ctx, e + MFX_END_COLOR + 2) - g_u8(ctx, e + MFX_START_COLOR + 2)) ^ 0x80000000u);
                    const float ch_b = (float)(read_f64(ctx, sp + 0x10) - bias) / c0c;   /* +0x4C */
                    const float ch_c = (float)(read_f64(ctx, sp + 8) - bias) / c0c;      /* +0x4D */
                    const float ch_d = (float)(read_f64(ctx, sp + 0x18) - bias) / c0c;   /* +0x4E */
                    u32 add;
                    add = h111_g5_fctiwz(ctx, 1, (float)(c08 + ch_a), sp + 0x28);
                    g_w8(ctx, e + MFX_COLOR + 3, g_u8(ctx, e + MFX_COLOR + 3) + add);
                    add = h111_g5_fctiwz(ctx, 2, (float)(c08 + ch_b), sp + 0x30);
                    set_fpr(ctx, 1, (float)(c08 + ch_c));
                    g_w8(ctx, e + MFX_COLOR, g_u8(ctx, e + MFX_COLOR) + add);
                    add = h111_g5_fctiwz(ctx, 1, (float)(c08 + ch_c), sp + 0x38);
                    add = h111_g5_fctiwz(ctx, 0, (float)(c08 + ch_d), sp + 0x40);
                    g_w8(ctx, e + MFX_COLOR + 1, g_u8(ctx, e + MFX_COLOR + 1) + g_u32(ctx, sp + 0x3C));
                    g_w8(ctx, e + MFX_COLOR + 2, g_u8(ctx, e + MFX_COLOR + 2) + add);
                }
                /* both: fade byte +0x50 = byte(+0x4F) / 5 */
                g_w8(ctx, e + MFX_FADE, (u32)port_div((s32)g_u8(ctx, e + MFX_COLOR + 3), 5));
                r3 = g_u32(ctx, e + MFX_AGE);
                g_w32(ctx, e + MFX_AGE, r3 + 1);
            } else {
                /* ---- finished: hold the end values and let the fade byte count down towards b3B/10 ---- */
                guest_call(ctx, PSO3_Vec2_Copy_8002AE98, e + MFX_POS_X, e + MFX_END_X);       /* Vec2_Copy */
                guest_call(ctx, PSO3_Copy4Bytes_b, e + MFX_COLOR, e + MFX_END_COLOR);       /* Copy4Bytes_b */
                const u32 target = (u32)port_div((s32)g_u8(ctx, e + MFX_END_COLOR + 3), 10);
                const u32 fade = g_u8(ctx, e + MFX_FADE);
                const u32 ca = target >= fade ? 1u : 0u;                /* subfc carry */
                r3 = ~(target >> 31) + (fade >> 31) + ca;               /* subfe: mask */
                g_w8(ctx, e + MFX_FADE, (fade - target) & r3);              /* saturating fade - target */
            }
            ctx->gpr[3] = r3;
        }
        ctx->gpr[3] = r3;
    }
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x60);
}

/** 801D2408 PSO3_TAdPlyPltAnimCtrlGC_Render (9 instructions). Does nothing but fetch the draw-line controller
 *  instance (PSO3_TAdDrawLineCtrl_GetInstance, small-data pointer) and return it in r3. */
void port_TAdPlyPltAnimCtrlGC_Render(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    /* nothing to draw: only the instance lookup remains, its result stays in r3 */
    guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance);
    port_frame_leave(ctx, 0x10);
}

/* TAdPlyPltAnimCtrlGC fields. */
enum {
    PLTANIM_STATE = 0x1C,         /* 0 idle, 1..5 stages, 6 final stage, 7 done */
    PLTANIM_FRAME = 0x20,         /* frames since the animation started */
    PLTANIM_POSITION = 0x24,      /* position handed to each stage's instance */
    PLTANIM_END_FRAME = 0x1A      /* state 6 ends when the frame counter exceeds this */
};
#define PLTANIM_THRESHOLDS G_PLTANIM_THRESHOLDS   /* u32[5]: the frame at which stage n+1 starts */

/** 801D2460 PSO3_TAdPlyPltAnimCtrlGC_Update (104 instructions). Per-frame update of the player-palette animation
 *  controller r3: state (offset 0x1C) 0 does nothing; otherwise the frame counter (0x20) is incremented and the state
 *  advances 1 -> 2 -> ... -> 6 once the counter reaches the threshold word table at 0x80413F90 (index state-1)
 *  (lis -0x7fbf; addi 0x3f90), each time running GetInstance(state-1) and, when it exists, SetPosition(instance,
 *  controller+0x24). State 6 goes to 7 when the counter exceeds 0x1A. r3 mirrors the original's leftover on every
 *  path (self, the old counter, the table base, or the last callee result). */
void port_TAdPlyPltAnimCtrlGC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    u32 state = g_u32(ctx, self + PLTANIM_STATE);
    if (state != 0) {
        /* step 1: a running animation counts one more frame */
        const u32 counter = g_u32(ctx, self + PLTANIM_FRAME);
        ctx->gpr[3] = counter;
        g_w32(ctx, self + PLTANIM_FRAME, counter + 1);
        state = g_u32(ctx, self + PLTANIM_STATE);
        /* step 2: stages 1..5 advance when the frame reaches their threshold, spawning that stage's instance */
        if (state >= 1 && state <= 5) {
            const u32 table = PLTANIM_THRESHOLDS;                      /* lis -0x7fbf; addi 0x3f90 */
            ctx->gpr[3] = state == 1 ? 0x80410000u : table;     /* lis -0x7fbf (state 1) / the addi'd base */
            if (g_u32(ctx, self + PLTANIM_FRAME) >= g_u32(ctx, table + 4 * (state - 1))) {
                u32 instance = guest_call(ctx, PSO3_TAdPlyPltAnimCtrlGC_GetInstance, state - 1);     /* GetInstance */
                if (instance) guest_call(ctx, PSO3_TAdPlyPltAnimCtrlGC_SetPosition, instance, self + PLTANIM_POSITION);     /* SetPosition */
                g_w32(ctx, self + PLTANIM_STATE, state + 1);
            }
        } else if (state == 6) {
            /* step 3: the last stage ends after PLTANIM_END_FRAME frames */
            if (g_u32(ctx, self + PLTANIM_FRAME) > PLTANIM_END_FRAME) g_w32(ctx, self + PLTANIM_STATE, 7);
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Network record swapped by ByteSwap16At2And16Alt15. */
enum { BSWAP_REC_HALF_8 = 8, BSWAP_REC_SUBRECORD = 0xC };

/** 8022EE48 PSO3_ByteSwap16At2And16Alt15 (15 instructions). Byte-swaps a network record in place: the u16 at +2
 *  (via ByteSwap16AtPlus2(self)), the u16 at +8, then the sub-record at +0xC (ByteSwap32And16InPlace).
 *  Argument: r3 = record. */
void port_ByteSwap16At2And16Alt15(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16AtPlus2, self);                          /* ByteSwap16AtPlus2 */
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAP_REC_HALF_8);                      /* ByteSwap16InPlace */
    guest_call(ctx, PSO3_ByteSwap32And16InPlace, self + BSWAP_REC_SUBRECORD);                    /* ByteSwap32And16InPlace */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022EF60 PSO3_ByteSwap16InPlace_Thunk (47 instructions). Byte-swaps the 19 consecutive halfwords at r3 (offsets 0,
 *  2, ... 0x24) in place, one PSO3_ByteSwap16InPlace call each. Result: the last callee's r3. */
void port_ByteSwap16InPlace_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* swap the 19 halfwords at offsets 0, 2 ... 0x24 one by one */
    for (u32 offset = 0; offset <= 0x24; offset += 2) guest_call(ctx, PSO3_ByteSwap16InPlace, self + offset);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Record swapped by ByteSwap32And16InPlace: one word, then runs of halfwords. */
enum {
    BSWAP_WORD = 8,
    BSWAP_RUN_A = 0xC,        /* 6 halfwords */
    BSWAP_SINGLE = 0x18,      /* 1 halfword */
    BSWAP_RUN_B = 0x1A,       /* 8 halfwords */
    BSWAP_RUN_C = 0x2A,       /* 16 halfwords */
    BSWAP_TAIL_A = 0x4A, BSWAP_TAIL_B = 0x4C   /* 1 halfword each */
};

/** 8022F21C PSO3_ByteSwap32And16InPlace (45 instructions). Byte-swaps a record in place: one u32 at +8, then u16 runs:
 *  6 at +0xC, 1 at +0x18, 8 at +0x1A, 16 at +0x2A, and single u16s at +0x4A and +0x4C. Argument: r3 = record. */
void port_ByteSwap32And16InPlace(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + BSWAP_WORD);                      /* ByteSwap32InPlace */
    /* r30 / r31 hold the loop index and its byte offset, as in the original */
    for (u32 i = 0; i < 6; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = i * 2;
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + (i * 2 + BSWAP_RUN_A));      /* ByteSwap16InPlace */
    }
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAP_SINGLE);
    for (u32 i = 0; i < 8; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = i * 2;
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + (i * 2 + BSWAP_RUN_B));
    }
    for (u32 i = 0; i < 0x10; i++) {
        ctx->gpr[30] = i; ctx->gpr[31] = i * 2;
        guest_call(ctx, PSO3_ByteSwap16InPlace, self + (i * 2 + BSWAP_RUN_C));
    }
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAP_TAIL_A);
    guest_call(ctx, PSO3_ByteSwap16InPlace, self + BSWAP_TAIL_B);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Player object fields used by the battle replication code. */
enum {
    SESSION_CONTROLLED_CARD = 0x1C,          /* -> the player's live card (0 = none) */
    SESSION_BOARD_CARDS = 0x20,              /* 8 pointers to live cards */
    PLAYER_SEAT = 0x40,               /* s16: the player's seat / slot number */
    PLAYER_FIELD_6E = 0x6E,           /* s16: -1 = none */
    SESSION_WORD_4C = 0x4C, SESSION_WORD_4E = 0x4E,   /* s16 words (as in battle/tec_zonde_eff.c) */
    SESSION_WORD_54 = 0x54, SESSION_WORD_56 = 0x56,
    PLAYER_HAND = 0x62,               /* s16[6] the hand, -1 = empty slot */
    PLAYER_DECKSET = 0x72,            /* s16[8] handles the player may take into the hand */
    H136_G1_ST_CA = 0xCA,             /* s16 */
    H136_G1_ST_CCARD = 0xCC,          /* s16 effective card (-1 = resolve) */
    SESSION_TURN_TIMER = 0xC8,        /* s8: turns the controlled card stays */
    SESSION_COUNTER_244 = 0x244,      /* u32, reset to 0 at turn start */
    SESSION_STATE_FLAGS = 0x248,      /* u32 flag word of the player */
    SESSION_SKIP_TURNS = 0x24C,       /* s8: turns still to skip */
    PLAYER_LAST_STATE = 0x250,        /* the 0x54-byte state record last sent */
    PLAYER_LAST_CARD_TABLE = 0x2A4,   /* the 16 card-table entries last sent (16 bytes each) */
    SESSION_SERVER = 0x1ED4,           /* -> the battle object that replicates events */
    PLAYER_SEAT_TABLE = 0x1ED8,       /* -> table of 3-byte records per seat */
    LIVECARD_FLAGS = 0x50,            /* live card (as CARD_FLAGS in layout.h): flag word */
    LIVECARD_DESTROYED = 2,           /* flag: the card was destroyed */
    /* PublishCardTable stack: event record (entries of 16 bytes) */
    STK_CARDTBL_RECORD = 8,
    STK_CARDTBL_SEAT = 0x10,          /* s16 */
    STK_CARDTBL_ENTRY0 = 0x14,        /* first entry */
    STK_CARDTBL_FIELD_6E = 0x104      /* s16 */
};

/* CardTableRecord fields (named in readability round 3). */
enum {
    CARDTBL_ENTRIES = 0xC,   /* first of the 16 card-table entries (16 bytes each) in the event record */
};

/** 8023BBD8 PSO3_Player_PublishCardTable (112 instructions). Builds the card-table event record on the stack (header
 *  at sp+8, entries of 16 bytes from sp+0x14: entry 0 = the player's live card, 1..6 = hand entries, 7..14 = eight more
 *  live cards from self+0x20.., entry 15 = sentinels; short at sp+0x10 = self+0x40, short at sp+0x104 = self+0x6E).
 *  Compares the 16 entries with the player's stored copy (self+0x2A4); when they differ, or arg4 is non-zero, copies the
 *  record into the stored copy and (unless replication is batched) byte-swaps it and sends the event packet.
 *  Args: r3 = player, r4 = force flag. */
void port_Player_PublishCardTable(CPUState* ctx) {
    const u32 self = ctx->gpr[3], force = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x140);
    /* step 1: construct the event record in the frame and fill its header with the seat */
    guest_call(ctx, PSO3_ConstructArrayWithGlobal, sp + STK_CARDTBL_RECORD);
    const u32 seat = g_u16(ctx, self + PLAYER_SEAT);               /* lha: stored as a 16-bit value */
    g_w16(ctx, sp + STK_CARDTBL_SEAT, seat);
    guest_call(ctx, SDK_memset, sp + STK_CARDTBL_ENTRY0, 0, 0x100);
    /* step 2: entry 0 = the player's main card (0xFFFF when it has none) */
    const u32 main_card = g_u32(ctx, self + SESSION_CONTROLLED_CARD);
    if (main_card) guest_call(ctx, PSO3_LiveCard_FillCardEntry_80238CF0, main_card, sp + STK_CARDTBL_ENTRY0);
    else g_w16(ctx, sp + STK_CARDTBL_ENTRY0, 0xFFFF);
    /* step 3: entries 1..6 = the hand */
    for (u32 i = 0; i < 6; i++)                               /* hand entries 1..6 */
        guest_call(ctx, PSO3_Player_FillHandEntry, self, i + 1, sp + STK_CARDTBL_RECORD + ((i + 1) << 4) + CARDTBL_ENTRIES);
    /* step 4: entries 7..14 = the eight live cards, entry 15 = sentinels */
    for (u32 i = 0; i < 8; i++) {                             /* entries 7..14 */
        const u32 live = g_u32(ctx, self + 4 * i + SESSION_BOARD_CARDS);
        if (live) guest_call(ctx, PSO3_LiveCard_FillCardEntry_80238CF0, live, sp + STK_CARDTBL_RECORD + ((i + 7) << 4) + CARDTBL_ENTRIES);
        else g_w16(ctx, sp + STK_CARDTBL_RECORD + 16 * i + 0x7C, 0xFFFF);
    }
    guest_call(ctx, PSO3_Record_InitSentinels_8022EEF8, sp + STK_CARDTBL_RECORD + (0xF << 4) + CARDTBL_ENTRIES);
    g_w16(ctx, sp + STK_CARDTBL_FIELD_6E, g_u16(ctx, self + PLAYER_FIELD_6E));
    /* step 5: compare the 16 entries with the copy sent last time */
    u32 same = 1;                                             /* r25 */
    for (u32 i = 0; i < 0x10; i++) {
        if ((s32)guest_call(ctx, SDK_memcmp, self + PLAYER_LAST_CARD_TABLE + 16 * i, sp + STK_CARDTBL_RECORD + 0xC + 16 * i, 0x10) != 0) {
            same = 0;
            break;
        }
    }
    /* step 6: changed or forced: store the new copy and, unless replication is batched, swap and send it */
    if (!same || force != 0) {
        for (u32 i = 0; i < 0x10; i++)
            guest_call(ctx, PSO3_Record14_Copy, self + PLAYER_LAST_CARD_TABLE + 16 * i, sp + STK_CARDTBL_RECORD + 0xC + 16 * i);
        if (guest_call(ctx, PSO3_Battle_IsReplicationBatched_8023DBBC, g_u32(ctx, self + SESSION_SERVER)) == 0) {               /* IsReplicationBatched */
            guest_call(ctx, PSO3_ByteSwap16At2And16Alt9, sp + STK_CARDTBL_RECORD);
            guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, g_u32(ctx, self + SESSION_SERVER), sp + STK_CARDTBL_RECORD);
        }
    }
    port_frame_leave(ctx, 0x140);
}

/* PublishState stack: the event packet (header at +8) and the 0x54-byte state record built behind it. */
enum { STK_STATE_PACKET = 8, STK_STATE_RECORD = 0x14, STATE_RECORD_SIZE = 0x54 };

/* LobbyRecord fields (named in readability round 3). */
enum {
    LOBBY_SLOT_FLAG_DECKPKT = 0x3F6,   /* u8 byte 2 of the 3-byte per-seat slot flags (deck packet flag) */
};

/** 8023BD98 PSO3_Player_PublishState (101 instructions). Builds a battle-event state record (0x54 bytes at frame+0x14)
 *  from the player object, and when it differs from the last published copy at player+0x250 (or when forced by r4)
 *  stores it there, byte-swaps the event packet (frame+8) and sends it (Battle_SendEventPacket); then publishes the
 *  card table (Player_PublishCardTable). Arguments: r3 = player, r4 = force flag. */
void port_Player_PublishState(CPUState* ctx) {
    const u32 self = ctx->gpr[3], force = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x80);
    const u32 MOVE = SDK_memmove;
    ctx->gpr[29] = self;
    ctx->gpr[30] = force;
    /* step 1: build the state record from the player object (seat, flags, names, stats ...) */
    guest_call(ctx, PSO3_BattleEvent_InitPlayerState, sp + STK_STATE_PACKET);                        /* BattleEvent_InitPlayerState */
    g_w16(ctx, sp + 0x10, (u32)g_s16(ctx, self + PLAYER_SEAT));
    ctx->gpr[31] = sp + STK_STATE_RECORD;
    guest_call(ctx, MOVE, sp + STK_STATE_RECORD, self + 0x58, 2);
    g_w8(ctx, sp + 0x16, (u32)g_s16(ctx, self + SESSION_WORD_4C));
    g_w8(ctx, sp + 0x17, (u32)g_s16(ctx, self + SESSION_WORD_4E));
    g_w8(ctx, sp + 0x64, (u32)g_s16(ctx, self + SESSION_WORD_54));
    g_w8(ctx, sp + 0x65, (u32)g_s16(ctx, self + SESSION_WORD_56));
    g_w8(ctx, sp + 0x18, (u32)g_s16(ctx, self + 0x50));
    g_w32(ctx, sp + 0x1C, g_u32(ctx, self + SESSION_STATE_FLAGS));
    g_w8(ctx, sp + 0x1A, g_u8(ctx, self + 0x5C));
    g_w8(ctx, sp + 0x19, g_u32(ctx, self + SESSION_COUNTER_244));
    if (g_s16(ctx, self + PLAYER_FIELD_6E) != -1)
        g_w16(ctx, sp + 0x5E, (u32)g_s16(ctx, self + H136_G1_ST_CA));
    else
        g_w16(ctx, sp + 0x5E, 0);
    guest_call(ctx, MOVE, sp + 0x20, self + PLAYER_HAND, 0xC);
    guest_call(ctx, MOVE, sp + 0x2C, self + PLAYER_FIELD_6E, 2);
    guest_call(ctx, MOVE, sp + 0x2E, self + PLAYER_DECKSET, 0x10);
    const u32 w60 = (u32)g_s16(ctx, self + 0x60);
    guest_call(ctx, MOVE, sp + 0x40, self + PLAYER_HAND, 0xC);
    g_w16(ctx, sp + 0x3E, w60);
    guest_call(ctx, MOVE, sp + 0x5C, self + PLAYER_FIELD_6E, 2);
    guest_call(ctx, MOVE, sp + 0x4C, self + PLAYER_DECKSET, 0x10);
    const u32 table = g_u32(ctx, self + PLAYER_SEAT_TABLE) + (u32)g_s16(ctx, self + PLAYER_SEAT) * 3u;
    g_w8(ctx, sp + 0x1B, g_u8(ctx, table + LOBBY_SLOT_FLAG_DECKPKT));
    g_w16(ctx, sp + 0x60, (u32)g_s16(ctx, self + H136_G1_ST_CCARD));
    g_w8(ctx, sp + 0x62, g_u8(ctx, self + SESSION_TURN_TIMER));
    g_w8(ctx, sp + 0x63, g_u8(ctx, self + SESSION_SKIP_TURNS));
    /* step 2: compare with the record sent last time */
    const u32 differs = guest_call(ctx, SDK_memcmp, self + PLAYER_LAST_STATE, sp + STK_STATE_RECORD, STATE_RECORD_SIZE);
    /* step 3: changed or forced: remember it, swap and send the packet */
    if (differs != 0 || force != 0) {
        guest_call(ctx, PSO3_BattleEventRec_Copy, self + PLAYER_LAST_STATE, sp + STK_STATE_RECORD);   /* BattleEventRec_Copy */
        guest_call(ctx, PSO3_ByteSwap16At2And16Alt15, sp + STK_STATE_PACKET);                    /* ByteSwap16At2And16Alt15 */
        guest_call(ctx, PSO3_Battle_SendEventPacket_8023E6B0, g_u32(ctx, self + SESSION_SERVER), sp + STK_STATE_PACKET);   /* Battle_SendEventPacket (network) */
    }
    /* step 4: the card table is published as well */
    guest_call(ctx, PSO3_Player_PublishCardTable, self, force);                   /* Player_PublishCardTable */
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x80);
}

/** 8023CAF8 PSO3_Session_CountLivingCards (16 instructions). Counts the non-null card pointers among the 8 slots at
 *  offset 0x20 of r3 whose object (word 0x50) does not have the 0x2 flag. Result in r3. */
void port_Session_CountLivingCards(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 count = 0;
    /* a card counts while its flags do not say destroyed */
    for (u32 slot = 0; slot < 8; slot++) {
        const u32 card = g_u32(ctx, self + SESSION_BOARD_CARDS + 4 * slot);
        if (card != 0 && (g_u32(ctx, card + LIVECARD_FLAGS) & LIVECARD_DESTROYED) == 0) count++;
    }
    ctx->gpr[3] = count;
}

/* Battle packet header / body offsets. */
enum {
    PACKET_SIZE_BYTE = 1,         /* u8: packet size in 32-bit words (0x43 = 0x10C bytes: header + 16 entries) */
    PACKET_COMMAND = 4,           /* u8: packet command byte */
    BATPKT_ENTRIES = 0x0C         /* the 16-byte entries start here */
};

/** 8023D3A4 PSO3_ConstructArrayWithGlobal (23 instructions). Constructor: runs GetGlobalByte6CCC(self), constructs a
 * 16-element array of 16-byte items at +0xC (ctor 0x8022F2D0), sets byte +4 = 4 and byte +1 = 0x43. Returns self. */
void port_ConstructArrayWithGlobal(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* base constructor, then 16 entries of 16 bytes are constructed in place */
    guest_call(ctx, PSO3_GetGlobalByte6CCC_8023D9C8, self);
    guest_call(ctx, SDK___construct_array, self + BATPKT_ENTRIES, PSO3_Object_ClearByteF_8022F2D0 /* lis -0x7fdd; addi -0xd30 */, 0, 0x10, 0x10);
    g_w8(ctx, self + PACKET_COMMAND, 4);
    g_w8(ctx, self + PACKET_SIZE_BYTE, 0x43);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* The battle record: the error code of a failed validation goes to +0x90 and the result is 0. */

/* AI player object (table G_AI_PLAYER_TABLE, indexed by player). */
enum { AIPLAYER_VEC3 = 0x44 };    /* -> the vector the callee copies */

/** 8025369C PSO3_Vec3_CopyViaThunkV (15 instructions). Looks up the object at index arg3 in the table at
 *  0x804E9B08; if present, calls PSO3_Vec3_Copy_ThunkV with the object's pointer at +0x44 and the two
 *  destination arguments (arg4, arg5). Returns the callee's result, or 0 when the slot is empty. */
void port_Vec3_CopyViaThunkV(CPUState* ctx) {
    const u32 index = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    (void)port_frame_enter(ctx, 0x10);
    /* look the object up by player index; an empty slot returns 0 */
    const u32 obj = g_u32(ctx, G_AI_PLAYER_TABLE /* lis -0x7fb1; addi -0x64f8 */ + (index << 2));
    ctx->gpr[3] = obj;
    if (obj) {
        ctx->gpr[3] = g_u32(ctx, obj + AIPLAYER_VEC3);
        guest_call(ctx, PSO3_Vec3_Copy_ThunkV, ctx->gpr[3], arg4, arg5);
    }
    port_frame_leave(ctx, 0x10);
}

/* Game state table G_GAME_STATE (the map grid) and the region object. */
enum {
    GSTATE_WIDTH = 8, GSTATE_HEIGHT = 9,   /* s8 grid bounds */
    GSTATE_CELLS = 0x1C68,                 /* the cell byte map (row stride 9 in the bounds, read via Object_GetByteAt) */
    GRID_REGION = 0x98,                    /* the embedded region object of r3 */
    GRID_KIND_COUNT = 5,                   /* valid kinds are 0..4 */
    GRIDCELL_TYPE_MASK = 0xF0, GRIDCELL_VALUE_MASK = 0x0F,
    GRIDCELL_TYPE_MARKER = 0x30            /* high nibble 3: a marker cell whose low nibble is the kind */
};

/** 8025995C PSO3_GridRegion_TestBitAt (79 instructions). Scans the 9x9 (bounds from bytes 8 and 9 of the table at
 *  0x804EBF68 (lis -0x7fb1; addi -0x4098)) cell map at 0x804EDBD0 (that table + 0x1C68) row by row for cells whose
 *  byte has type 0x3 in the high nibble and the value r4 in the low nibble. For each hit it runs PSO3_GridRegion_TestBit
 *  on the region (r3 + 0x98): a nonzero result clears *r7 (which was set to 1 on entry). The first hit's x/y halfwords
 *  go to r5 (if not null), the second hit's to r6 (if not null); after the second hit it returns 1. With fewer hits it
 *  clears *r7 and returns 0. r4 outside 0..4 returns 0 at once (without touching *r7). */
void port_GridRegion_TestBitAt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gpr[11];                                                /* r21..r31 */
    for (int i = 0; i < 11; i++) saved_gpr[i] = ctx->gpr[21 + i];
    port_frame_enter(ctx, 0x40);
    const s32 kind = (s32)ctx->gpr[4];
    const u32 out_first = ctx->gpr[5], out_second = ctx->gpr[6], out_flag = ctx->gpr[7];
    ctx->gpr[27] = (u32)kind; ctx->gpr[28] = out_first; ctx->gpr[29] = out_second; ctx->gpr[30] = out_flag;
    /* a kind outside 0..4 returns 0 at once */
    if (kind < 0 || kind >= GRID_KIND_COUNT) {
        ctx->gpr[3] = 0;
    } else {
        const u32 table = G_GAME_STATE;                          /* lis -0x7fb1; addi -0x4098 */
        const u32 region = self + GRID_REGION;
        const u32 cells = table + GSTATE_CELLS;
        const s32 width = g_s8(ctx, table + GSTATE_WIDTH), height = g_s8(ctx, table + GSTATE_HEIGHT);
        s32 hits = 0;
        u32 result = 0;
        ctx->gpr[22] = region; ctx->gpr[23] = cells; ctx->gpr[24] = (u32)height; ctx->gpr[25] = (u32)width;
        g_w32(ctx, out_flag, 1);
        result = 0;
        /* scan the grid row by row for marker cells of this kind; the first two hits are reported */
        for (s32 y = 0; y < height && result == 0; y++) {
            for (s32 x = 0; x < width; x++) {
                ctx->gpr[21] = (u32)x; ctx->gpr[26] = (u32)y; ctx->gpr[31] = (u32)hits;
                const s32 cell = (s8)guest_call(ctx, PSO3_Object_GetByteAt, cells, (u32)x, (u32)y);
                const s32 type = (s8)(cell & GRIDCELL_TYPE_MASK);
                const s32 value = cell & GRIDCELL_VALUE_MASK;
                if (type != GRIDCELL_TYPE_MARKER || value != kind) continue;
                if (guest_call(ctx, PSO3_GridRegion_TestBit, region, (u32)x, (u32)y)) g_w32(ctx, out_flag, 0);
                if (hits == 0 && out_first != 0) {
                    g_w16(ctx, out_first, (u32)x); g_w16(ctx, out_first + 2, (u32)y);
                } else if (out_second != 0) {
                    g_w16(ctx, out_second, (u32)x); g_w16(ctx, out_second + 2, (u32)y);
                }
                hits++;
                if (hits >= 2) { result = 1; break; }
            }
            if (result) break;
        }
        /* fewer than two hits: the flag is cleared and the result is 0 */
        if (result == 0) g_w32(ctx, out_flag, 0);
        ctx->gpr[3] = result;
    }
    for (int i = 0; i < 11; i++) ctx->gpr[21 + i] = saved_gpr[i];
    port_frame_leave(ctx, 0x40);
}

/* ---- PSO3_Board_ApplyLineOfSight helpers ---- */

/* One call of PSO3_Board_IsSquareOccupiedByTeam(board, x, y, team) with the caller's live callee-saved registers
 * r20..r31 (live[0..11]) mirrored first, as the original keeps its loop state there. */

/** 80273710 PSO3_Battle_ValidateAttack (243 instructions). Validates an attack request (r3 = battle record, r4 = the
 * request: +0 player, +4 card handle, +0x50 list of target handles terminated by -1). Returns 1 when valid; otherwise 0
 * and stores a negative error code (-0x5E .. -0x72) in the battle record at +0x90. Reads only; no host effects. */
void port_Battle_ValidateAttack(CPUState* ctx) {
    const u32 bat = ctx->gpr[3], atk = ctx->gpr[4];
    u32 saved_gpr[32];
    for (u32 i = 16; i < 32; i++) saved_gpr[i] = ctx->gpr[i];
    const u32 sp = port_frame_enter(ctx, 0x50);
    (void)sp;
    /* the validation body keeps r16..r31 in locals; the entry values are given back below */
    const u32 result = h111g3_validate(ctx, bat, atk);
    ctx->gpr[3] = result;
    for (u32 i = 16; i < 32; i++) ctx->gpr[i] = saved_gpr[i];
    port_frame_leave(ctx, 0x50);
}

/* The viewer record of the line-of-sight scans (signed bytes). */
enum { VIEWER_DIRECTION = 2 };    /* 0 left, 1 up, 2 right, 3 down (columns at +0, rows at +1) */

/** 8027701C PSO3_Board_ApplyLineOfSight (260 instructions). Arguments: r3 = board, r4 = 9x9 visibility grid (bytes,
 *  row stride 9), r5 = viewer record (signed bytes: 0 column, 1 row, 2 direction), r6 = team. By the direction byte
 *  (0..3) one of four scans clears the grid cells that lie behind a square occupied by a unit of the team (see the
 *  helpers above); any other direction does nothing. Result r3 = the original's leftover (the board, the board's
 *  size record pointer, a signed viewer byte or the last occupancy result). */
void port_Board_ApplyLineOfSight(CPUState* ctx) {
    const u32 board = ctx->gpr[3], grid = ctx->gpr[4], viewer = ctx->gpr[5], team = ctx->gpr[6];
    u32 saved_gpr[12];
    for (int i = 0; i < 12; i++) saved_gpr[i] = ctx->gpr[20 + i];
    port_frame_enter(ctx, 0x40);
    ctx->gpr[23] = board; ctx->gpr[24] = grid; ctx->gpr[25] = viewer; ctx->gpr[26] = team;
    u32 r3 = board;
    /* one scan per direction; any other direction leaves the grid alone */
    switch (g_s8(ctx, viewer + VIEWER_DIRECTION)) {
        case 0: r3 = h111_g2_dir0(ctx, board, grid, viewer, team, saved_gpr); break;
        case 1: r3 = h111_g2_dir1(ctx, board, grid, viewer, team, saved_gpr); break;
        case 2: r3 = h111_g2_dir2(ctx, board, grid, viewer, team, saved_gpr); break;
        case 3: r3 = h111_g2_dir3(ctx, board, grid, viewer, team, saved_gpr); break;
        default: break;
    }
    ctx->gpr[3] = r3;
    for (int i = 0; i < 12; i++) ctx->gpr[20 + i] = saved_gpr[i];
    port_frame_leave(ctx, 0x40);
}


/** 8027742C PSO3_Board_IsSquareOccupiedByTeam (75 instructions). Is the board square (x = arg4, y = arg5)
 *  occupied by a live piece of team arg6? The square must be valid and have flag 0x10 in its cell byte (+4);
 *  then each of the four team slots (pointers at +0x2C, team ids at +0x78) with team == arg6 is searched:
 *  the piece itself (+8 = x, +9 = y) and its eight sub-entries (0x10 bytes each, from +0x70 to +0xE0).
 *  Returns 1 when found, else 0. */
void port_Board_IsSquareOccupiedByTeam(CPUState* ctx) {
    const u32 self = ctx->gpr[3], x = ctx->gpr[4], y = ctx->gpr[5], team = ctx->gpr[6];
    u32 saved_gpr[32];
    for (unsigned r = 22; r <= 31; r++) saved_gpr[r] = ctx->gpr[r];
    (void)port_frame_enter(ctx, 0x30);
    ctx->gpr[26] = self; ctx->gpr[27] = x; ctx->gpr[28] = y; ctx->gpr[29] = team;
    u32 result = 0;
    /* the square must exist and be flagged as holding a unit */
    if (guest_call(ctx, PSO3_Board_IsValidSquare, g_u32(ctx, self + BOARD_GEOMETRY), x, y)) {
        const u32 cell = g_u32(ctx, self + BOARD_GEOMETRY) + (y << 4) + x;
        if (g_u8(ctx, cell + BOARD_SQUARE_FLAGS) & BOARD_SQUARE_HAS_UNIT) {
            ctx->gpr[31] = 0; ctx->gpr[25] = 0;
            /* search the four team units of the asked team: the unit itself, then its eight sub-entries */
            for (u32 slot = 0; slot < 4 && !result; slot++) {
                ctx->gpr[31] = slot; ctx->gpr[25] = slot * 4;
                const u32 entry = g_u32(ctx, self + slot * 4 + BATCTX_SEAT_LEADER);
                ctx->gpr[30] = entry;
                if (entry == 0 || team != g_u32(ctx, self + slot * 4 + BATCTX_SEAT_TEAM)) continue;
                if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, self, entry) &&
                    g_s8(ctx, entry + UNIT_X) == (s32)x && g_s8(ctx, entry + UNIT_Y) == (s32)y) {
                    result = 1;
                    break;
                }
                ctx->gpr[22] = 7; ctx->gpr[24] = 0x70;
                for (u32 sub = 7; sub < 15; sub++) {
                    const u32 offset = UNIT_SUBS + (sub - 7) * UNIT_SUB_STRIDE;
                    const u32 sub_entry = entry + offset;
                    ctx->gpr[22] = sub; ctx->gpr[24] = offset; ctx->gpr[23] = sub_entry;
                    if (guest_call(ctx, PSO3_AbilityCtx_IsEntryLive, self, sub_entry) &&
                        (s32)x == g_s8(ctx, sub_entry + UNIT_X) && (s32)y == g_s8(ctx, sub_entry + UNIT_Y)) {
                        result = 1;
                        break;
                    }
                }
            }
        }
    }
    ctx->gpr[3] = result;
    for (unsigned r = 22; r <= 31; r++) ctx->gpr[r] = saved_gpr[r];
    port_frame_leave(ctx, 0x30);
}

/* Path record: u32 count at +0, entries of 4 bytes from +0xC (entry n at +0xC + n * 4, counted from 1). */
enum { PATHREC_ENTRIES = 0x0C };

/** 80279368 PSO3_PathRecord_Push (15 instructions). Appends a 4-byte entry (r4 = source) to a list: count at +0 is
 * incremented first, the entry is copied to self + 0xC + count * 4 (new count). Returns the destination address. */
void port_PathRecord_Push(CPUState* ctx) {
    const u32 self = ctx->gpr[3], src = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    /* the count goes up first, the entry is copied to slot number "new count" */
    const u32 count = g_u32(ctx, self) + 1;
    g_w32(ctx, self, count);
    guest_call(ctx, PSO3_Copy4Bytes_8022F170, self + (count << 2) + PATHREC_ENTRIES, src);       /* Copy4Bytes */
    port_frame_leave(ctx, 0x10);
}

/* Rows of the 4-entry table returned by PSO3_Table110_Get. */
enum { T110_KIND = 0, T110_FLAG = 1, T110_OWNER = 0x32 };

/** 80289B78 PSO3_Table110_GetAndZero (41 instructions). Zeroes the 16-byte output (r4, if not null), then scans the 4 rows
 *  of the table (PSO3_Table110_Get(i)): a row with bytes +0 == 2, +1 == 1 and signed byte +0x32 == r3 sets out[i] = 1.
 *  Returns 1 when any row matched, else 0. */
void port_Table110_GetAndZero(CPUState* ctx) {
    const u32 owner = ctx->gpr[3], out = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* clear the 4-word result first */
    if (out) guest_call(ctx, SDK_memset, out, 0, 0x10);
    u32 found = 0;
    /* rows of kind 2, flag 1 owned by the asked value are marked */
    for (u32 i = 0; i < 4; i++) {
        const u32 row = guest_call(ctx, PSO3_Table110_Get, i);
        if (g_u8(ctx, row + T110_KIND) == 2 && g_u8(ctx, row + T110_FLAG) == 1 && g_s8(ctx, row + T110_OWNER) == (s32)owner) {
            found = 1;
            if (out) g_w32(ctx, out + 4 * i, 1);
        }
    }
    ctx->gpr[3] = found;
    port_frame_leave(ctx, 0x20);
}

/** 802984F4 PSO3_TCShopTradeSequence_St12_WaitTradeOnline (18 instructions). Trade state 12: when the scene is not online
 *  and the battle slot check fails to be clear (PSO3_Battle_CheckSlotTypesIfActive != 0), aborts the trade. */
void port_TCShopTradeSequence_St12_WaitTradeOnline(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* offline: abort the trade when the battle slot types are not all clear */
    if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline) == 0) {
        if (guest_call(ctx, PSO3_Battle_CheckSlotTypesIfActive) != 0)
            guest_call(ctx, PSO3_TCShopTradeSequence_AbortTrade, self);
    }
    port_frame_leave(ctx, 0x10);
}

/* TCardTrade screen. */
enum {
    TRADE_FLAGS = 0x1C,           /* u16 */
    TRADE_FLAG_SHOW_B = 2,        /* set: list B is shown, list A hidden */
    TRADE_LIST_A = 0x20,          /* -> the trade list window of one side */
    TRADE_LIST_B = 0x24,          /* -> the other side's */
    TRADE_BTN_SHOW_A = 0x40,      /* pad button: show list A (clears the flag) */
    TRADE_BTN_SHOW_B = 0x80,      /* pad button: show list B (sets the flag) */
    PADREC_STRIDE = 0x50,         /* per-player pad record of the battle tables */
    PADREC_PAD = 0x20             /* the pad state inside it */
};

/** 80299A08 PSO3_CardTrade_IsSameOwner (25 instructions). Online/offline scenes only: returns 1 when the two trade
 * lists at +0x20 and +0x24 have the same owner (chat sender id of their owner game data), else 0. */
void port_CardTrade_IsSameOwner(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* only online/offline scenes compare owners; else the result is 0 */
    if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline) == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* compare the chat sender ids of the owners of the two lists */
        const u32 a = guest_call(ctx, PSO3_CardTradeList_GetOwnerGameData, g_u32(ctx, self + TRADE_LIST_A));
        ctx->gpr[31] = guest_call(ctx, PSO3_Chat_ResolveSenderId, a);
        const u32 b = guest_call(ctx, PSO3_CardTradeList_GetOwnerGameData, g_u32(ctx, self + TRADE_LIST_B));
        const u32 idb = guest_call(ctx, PSO3_Chat_ResolveSenderId, b);
        ctx->gpr[3] = (idb - ctx->gpr[31]) == 0 ? 1 : 0;
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80299A6C PSO3_CardTrade_ShowUI (53 instructions). When both trade lists have the same owner: reads the owner's pad
 * (table at 0x804A2918, stride 0x50, +0x20): button 0x40 clears flag 2 of the halfword at +0x1C, button 0x80 sets it;
 * then shows list +0x20 / hides +0x24 (flag 2 clear) or the opposite. Reads the pad state through the game's helpers. */
void port_CardTrade_ShowUI(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    if (guest_call(ctx, PSO3_CardTrade_IsSameOwner, self) != 0) {
        /* the owner's pad: one button hides list B, the other shows it */
        const u32 owner = guest_call(ctx, PSO3_CardTradeList_GetOwnerGameData, g_u32(ctx, self + TRADE_LIST_A));
        const u32 idx = guest_call(ctx, PSO3_Chat_ResolveSenderId, owner);
        const u32 pad = G_BATTLE_CARD_TABLE /* lis -0x7fb6; addi 0x2918 */ + idx * PADREC_STRIDE + PADREC_PAD;
        ctx->gpr[31] = pad;
        if (guest_call(ctx, PSO3_Pad_IsPressedWithStick, pad, TRADE_BTN_SHOW_A)) g_w16(ctx, self + TRADE_FLAGS, g_u16(ctx, self + TRADE_FLAGS) & ~(u32)TRADE_FLAG_SHOW_B);
        if (guest_call(ctx, PSO3_Pad_IsPressedWithStick, pad, TRADE_BTN_SHOW_B)) g_w16(ctx, self + TRADE_FLAGS, g_u16(ctx, self + TRADE_FLAGS) | TRADE_FLAG_SHOW_B);
        /* show one list and hide the other */
        if (g_u16(ctx, self + TRADE_FLAGS) & TRADE_FLAG_SHOW_B) {
            guest_call(ctx, PSO3_BattlePrepMenu_SetSubWindowVisible_Thunk, g_u32(ctx, self + TRADE_LIST_A), 0);
            guest_call(ctx, PSO3_BattlePrepMenu_SetSubWindowVisible_Thunk, g_u32(ctx, self + TRADE_LIST_B), 1);
        } else {
            guest_call(ctx, PSO3_BattlePrepMenu_SetSubWindowVisible_Thunk, g_u32(ctx, self + TRADE_LIST_A), 1);
            guest_call(ctx, PSO3_BattlePrepMenu_SetSubWindowVisible_Thunk, g_u32(ctx, self + TRADE_LIST_B), 0);
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8029AD74 PSO3_TTradeCard_Update (19 instructions). Per-frame update of the card-trade screen r3: on scene 15 it
 *  first runs CheckPartnerB then CheckPartnerA, then always PSO3_CardTrade_StateMachine. Result: its return value. */
void port_TTradeCard_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* scene 15 first checks both trade partners */
    if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xF) {
        guest_call(ctx, PSO3_TTradeCard_CheckPartnerB, self);                     /* CheckPartnerB */
        guest_call(ctx, PSO3_TTradeCard_CheckPartnerA, self);                     /* CheckPartnerA */
    }
    /* then the state machine runs; its result is the return value */
    guest_call(ctx, PSO3_CardTrade_StateMachine, self);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCCRuleSelectMenu. */
enum {
    RULEMENU_STATE = 0x34,        /* s32 0..10 */
    RULEMENU_RULE_LIST = 0x60,    /* -> the rule list window */
    RULEMENU_INFO_WINDOW = 0x68,  /* -> the info message window */
    RULEMENU_INFO_MODE = 0x384,   /* s32: 1 = the info window is used */
    RULESEL_RULE = 0x2E4,         /* the rule whose option menu is built */
    RULEMENU_ALL_VALID = 0x388,   /* cleared when a rule fails the deck check */
    RULESEL_PAIRS_A = 0x38C, RULESEL_PAIRS_B = 0x390,   /* 4 rows of 8 bytes: two words per player slot */
    RULEMENU_FLAGS = 0x3AC,
    RULEMENU_FLAG_BUTTON8 = 8,    /* set while the local player presses button 8 */
    STK_RULE_NUMBERS = 8,         /* the "n n n" list of rule numbers that are set */
    STK_RULE_TEXT = 0x18          /* the formatted confirmation text */
};
#define RULEMENU_WINDOW_RECT_A G_RULEMENU_WINDOW_RECT_A   /* f32[4]: 363, 344, 363, 136 */
#define RULEMENU_WINDOW_RECT_B G_RULEMENU_WINDOW_RECT_B   /* f32[4]: 260, 100, 206, 56 */
#define RULEMENU_TEXT_IDS G_RULEMENU_TEXT_IDS        /* u32[]: rule text ids from 0x71 */
#define RULEMENU_NUMBERS_INIT G_RULEMENU_NUMBERS_INIT    /* 16 bytes copied to the number list buffer (empty string) */
#define RULEMENU_FMT_NUMBER G_RULEMENU_FMT_NUMBER      /* "%s %1d" */
#define RULEMENU_FMT_SUMMARY G_RULEMENU_FMT_SUMMARY     /* "%s%s\n(%s )" */

/** 8029CCD0 PSO3_TCCRuleSelectMenu_UpdateStates (186 instructions). Per-frame state machine of the rule-select menu
 *  (state at +0x34, 0..10; jump table 0x8047F9DC). In states 3 and 4, when +0x384 == 1 and the local player's pad (not in a
 *  remote-side card battle) presses button 8, sets flag 8 in +0x3AC. States: 0 init, 1 create the info window, 2 build the
 *  rule list, 3/4 list / option select, 5 revert, 6 confirmation text (rules summary), 7 confirm "0x7E", 8 nothing,
 *  9 close + commit, 10 close. */
void port_TCCRuleSelectMenu_UpdateStates(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    /* step 1: in the list / option states the local player's button 8 sets a flag (not for a remote-side card battle) */
    const s32 state0 = g_s32(ctx, self + RULEMENU_STATE);
    if (state0 < 5 && state0 >= 3 && g_s32(ctx, self + RULEMENU_INFO_MODE) == 1) {
        int skip = 0;
        if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0)
            if (guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide) != 0) skip = 1;
        if (!skip) {
            if (guest_call(ctx, PSO3_TObjPlayer_GetLocalPlayer) == 0) {
                port_frame_leave(ctx, 0xA0);
                return;
            }
            const u32 slot = guest_call(ctx, PSO3_Get3CC);
            if (guest_call(ctx, PSO3_Pad_IsPressed, G_BATTLE_SEAT_TABLE /* lis -0x7fb6; addi 0x2ac8 */ + slot * 0x50 + 0x20, 8) != 0)
                g_w32(ctx, self + RULEMENU_FLAGS, g_u32(ctx, self + RULEMENU_FLAGS) | RULEMENU_FLAG_BUTTON8);
        }
    }
    /* step 2: run the state: 0 init, 1 info window, 2 rule list, 3/4 select, 5 revert, 6 summary, 7 confirm, 8 idle, 9 commit + close, 10 close */
    const u32 state = g_u32(ctx, self + RULEMENU_STATE);
    if (state > 10) { port_frame_leave(ctx, 0xA0); return; }
    switch (state) {
    case 0:
        guest_call(ctx, PSO3_TCCRuleSelectMenu_StateInit, self);                   /* StateInit */
        break;
    case 1:
        if (g_s32(ctx, self + RULEMENU_INFO_MODE) == 1) {
            const u32 win = guest_call(ctx, PSO3_TWindowMessagePage_Create_Thunk2, RULEMENU_WINDOW_RECT_A /* lis -0x7fbe; addi -0x14fc */,
                                       RULEMENU_WINDOW_RECT_B /* lis -0x7fbe; addi -0x14dc */, 1);   /* TWindowMessagePage_Create_Thunk2 */
            g_w32(ctx, self + RULEMENU_INFO_WINDOW, win);
            if (g_u32(ctx, self + RULEMENU_INFO_WINDOW) == 0) {
                guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 0xA);      /* SetState */
                break;
            }
            const u32 idx = guest_call(ctx, PSO3_TCCRuleSelectMenu_ClampRuleIndex, self, 0);                       /* ClampRuleIndex */
            const u32 textId = g_u32(ctx, RULEMENU_TEXT_IDS /* lis -0x7fbe; addi -0x1548 */ + (idx << 2));
            const u32 text = guest_call(ctx, PSO3_RuleText_Get, textId);
            guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, self + RULEMENU_INFO_WINDOW), text, 0x80);
        }
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 2);
        break;
    case 2: {
        const u32 r4 = g_u32(ctx, self + RULESEL_RULE), r5 = g_u32(ctx, self + RULEMENU_RULE_LIST);
        const u32 list = guest_call(ctx, PSO3_TCCRuleSelectMenu_BuildRuleList, self, r4, r5, 1);                  /* BuildRuleList */
        g_w32(ctx, self + RULEMENU_RULE_LIST, list);
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 3);
        break;
    }
    case 3:
        guest_call(ctx, PSO3_TCCRuleSelectMenu_StateRuleList, self);                   /* StateRuleList */
        break;
    case 4:
        guest_call(ctx, PSO3_TCCRuleSelectMenu_StateOptionSelect, self);                   /* StateOptionSelect */
        break;
    case 5:
        guest_call(ctx, PSO3_TCCRuleSelectMenu_RevertToLoaded, self);                   /* RevertToLoaded */
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 2);
        break;
    /* state 6: build the summary text (rule numbers of the rows that are set) and ask for confirmation */
    case 6:
        if (g_u32(ctx, self + RULEMENU_ALL_VALID) != 0) {
            const u32 text = guest_call(ctx, PSO3_RuleText_Get, 0x7F);
            ctx->cr &= ~0x02000000u;                          /* crclr 6 */
            guest_call(ctx, SDK_sprintf, sp + STK_RULE_TEXT, GUEST_R2 - 0x3A78, text);
        } else {
            const u32 tbl = RULEMENU_NUMBERS_INIT;                      /* lis -0x7fbe; addi -0x14b0 */
            const u32 w0 = g_u32(ctx, tbl), w1 = g_u32(ctx, tbl + 4), w2 = g_u32(ctx, tbl + 8), w3 = g_u32(ctx, tbl + 0xC);
            g_w32(ctx, sp + STK_RULE_NUMBERS, w0);
            g_w32(ctx, sp + 0xC, w1);
            g_w32(ctx, sp + 0x10, w2);
            g_w32(ctx, sp + 0x14, w3);
            for (u32 i = 0; i < 4; i++) {
                const u32 row = self + 8 * i;
                if (g_u32(ctx, row + RULESEL_PAIRS_A) != 0 || g_u32(ctx, row + RULESEL_PAIRS_B) != 0) {
                    ctx->cr &= ~0x02000000u;
                    guest_call(ctx, SDK_sprintf, sp + STK_RULE_NUMBERS, RULEMENU_FMT_NUMBER /* lis -0x7fbe; addi -0x1474 */, sp + STK_RULE_NUMBERS, i + 1);
                }
            }
            const u32 t80 = guest_call(ctx, PSO3_RuleText_Get, 0x80);
            const u32 t7f = guest_call(ctx, PSO3_RuleText_Get, 0x7F);
            ctx->cr &= ~0x02000000u;
            guest_call(ctx, SDK_sprintf, sp + STK_RULE_TEXT, RULEMENU_FMT_SUMMARY /* lis -0x7fbe; addi -0x146c */, t7f, t80, sp + STK_RULE_NUMBERS);
        }
        guest_call(ctx, PSO3_TCCRuleSelectMenu_StateConfirm, self, sp + STK_RULE_TEXT, 9);     /* StateConfirm */
        break;
    case 7: {
        const u32 text = guest_call(ctx, PSO3_RuleText_Get, 0x7E);
        guest_call(ctx, PSO3_TCCRuleSelectMenu_StateConfirm, self, text, 0xA);
        break;
    }
    case 8:
        ctx->gpr[3] = G_SWITCHDATA_D_F9DC;                            /* lis -0x7fb8; addi -0x624: the jump table base is left in r3 */
        break;
    case 9:
        guest_call(ctx, PSO3_TCCMenuSeqBase_RequestClose, self);                   /* TCCMenuSeqBase_RequestClose */
        guest_call(ctx, PSO3_TCCRuleSelectMenu_CommitRules, self);                   /* CommitRules */
        guest_call(ctx, PSO3_TCCRuleSelectMenu_CloseWindows, self);                   /* CloseWindows */
        break;
    case 10:
        guest_call(ctx, PSO3_TCCMenuSeqBase_RequestClose, self);
        guest_call(ctx, PSO3_TCCRuleSelectMenu_CloseWindows, self);
        break;
    }
    port_frame_leave(ctx, 0xA0);
}

/* Frame slot of the 4 flags returned by Table110_GetAndZero. */
enum { STK_SLOT_FLAGS = 8 };
#define PLAYER_SLOT_IDS G_PLAYER_SLOT_IDS   /* u32[4]: 1, 2, 4, 5 - the slot ids cleared for each flag */

/** 8029D23C PSO3_PlayerSlot_ClearIfPortActive (41 instructions). For each controller port 0..3 whose pad is
 *  NOT active, asks the table-110 helper which of the four slots belong to it (a 16-byte flag buffer on the
 *  stack) and clears every flagged slot (slot ids at 0x8041EC0C) through PlayerSlot_Clear_Thunk(slot, 0, 1).
 *  Returns 1 if any port had matching slots, else 0. */
void port_PlayerSlot_ClearIfPortActive(CPUState* ctx) {
    u32 saved_gpr[32];
    for (unsigned r = 27; r <= 31; r++) saved_gpr[r] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = 0;
    /* ports whose pad is not active: clear every slot Table110 says belongs to the port */
    for (u32 port = 0; port < 4; port++) {
        ctx->gpr[28] = port;
        if (guest_call(ctx, PSO3_Pad_IsPortActive, port) != 0) continue;
        if (!guest_call(ctx, PSO3_Table110_GetAndZero, port, sp + STK_SLOT_FLAGS)) continue;
        ctx->gpr[29] = sp + STK_SLOT_FLAGS;
        ctx->gpr[30] = PLAYER_SLOT_IDS /* lis -0x7fbe; addi -0x13f4 */;
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[27] = i; ctx->gpr[31] = i * 4;
            if ((s32)g_u32(ctx, sp + STK_SLOT_FLAGS + i * 4) != 0)
                guest_call(ctx, PSO3_PlayerSlot_Clear_Thunk, g_u32(ctx, PLAYER_SLOT_IDS + i * 4), 0, 1);
        }
        ctx->gpr[29] = 1;
    }
    ctx->gpr[3] = ctx->gpr[29];
    for (unsigned r = 27; r <= 31; r++) ctx->gpr[r] = saved_gpr[r];
    port_frame_leave(ctx, 0x30);
}

/* TCCBattlePrepMenu and the generic object layout it relies on. */
enum {
    TOBJ_VTABLE = 0x18,               /* vtable word of a TObject */
    TOBJ_VT_REFRESH = 0x28,           /* vtable slot 10 */
    BPREP_NOTICE_WINDOW = 0x60,       /* -> the "opponent left" notice window (0 = none) */
    BPREP_MAIN_MENU = 0x64,           /* -> the main menu (rebuilt in menu state 2) */
    BPREP_REFRESH_OBJ = 0x6C,         /* -> object whose virtual refresh runs after a change */
    NOTICE_MAX_FRAMES = 0x96,         /* the notice closes after this many frames */
    RULETEXT_OPPONENT_LEFT = 0x32
};
#define BPREP_NOTICE_INITED SMALL_DATA(-0x41E8)   /* byte: the frame counter was reset once */
#define BPREP_NOTICE_FRAMES SMALL_DATA(-0x41EC)   /* word: frames the notice has been up */
#define BPREP_NOTICE_RECT_A G_BPREP_NOTICE_RECT_A           /* window rectangle tables of the notice */
#define BPREP_NOTICE_RECT_B G_BPREP_NOTICE_RECT_B

/** 8029D2E0 PSO3_TCCBattlePrepMenu_ShowOpponentLeftNotice (89 instructions). Per-frame update of the battle prep menu
 * (r3 = menu): when the player slot logic reports a left port, (re)creates the notice window at +0x60 with the rule text
 * 0x32, rebuilds the main menu and refreshes the start button; the window closes after 0x96 frames or when a player is
 * out of range. Opens/closes game windows (draw side effects). */
void port_TCCBattlePrepMenu_ShowOpponentLeftNotice(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* step 1: first call: reset the notice frame counter */
    if ((s8)g_u8(ctx, BPREP_NOTICE_INITED) == 0) {
        g_w32(ctx, BPREP_NOTICE_FRAMES, 0);                    /* frame counter of the notice */
        g_w8(ctx, BPREP_NOTICE_INITED, 1);
    }
    ctx->gpr[3] = self;
    /* step 2: a port went away: replace the notice window and refresh the menu */
    if (guest_call(ctx, PSO3_PlayerSlot_ClearIfPortActive, self) != 0) {
        u32 win = g_u32(ctx, self + BPREP_NOTICE_WINDOW);
        ctx->gpr[3] = win;
        if (win) { guest_call(ctx, PSO3_Window_Close, win); g_w32(ctx, self + BPREP_NOTICE_WINDOW, 0); }
        const u32 created = guest_call(ctx, PSO3_TWindowMessage_NewScaledSize, BPREP_NOTICE_RECT_A /* lis -0x7fb8; addi -0x5f0 */,
                                       BPREP_NOTICE_RECT_B /* lis -0x7fbe; addi -0x1440 */);
        g_w32(ctx, self + BPREP_NOTICE_WINDOW, created);
        win = g_u32(ctx, self + BPREP_NOTICE_WINDOW);
        ctx->gpr[3] = win;
        if (win) {
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3A6C));
            guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, win);                          /* SetPriorityAndReinsert */
            const u32 text = guest_call(ctx, PSO3_RuleText_Get, RULETEXT_OPPONENT_LEFT);        /* RuleText_Get */
            guest_call(ctx, PSO3_TWindow_AddLine, g_u32(ctx, self + BPREP_NOTICE_WINDOW), text, 0x80);   /* AddLine */
            g_w32(ctx, BPREP_NOTICE_FRAMES, 0);
        }
        if (g_u32(ctx, self + BPREP_MAIN_MENU) != 0) {
            if (guest_call(ctx, PSO3_Field34_Equals, self, 2)) guest_call(ctx, PSO3_TCCBattlePrepMenu_BuildMainMenu, self);   /* BuildMainMenu */
        }
        const u32 obj = g_u32(ctx, self + BPREP_REFRESH_OBJ);
        ctx->gpr[3] = obj;
        if (obj) {
            const u32 method = g_u32(ctx, g_u32(ctx, obj + TOBJ_VTABLE) + TOBJ_VT_REFRESH);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, obj);
        }
        if (guest_call(ctx, PSO3_Field34_Equals, self, 3)) {
            const u32 g = guest_call(ctx, PSO3_Global_Get4268);
            if (g) guest_call(ctx, PSO3_BattlePrep_CheckStartableThunk, g);
        }
    }
    /* step 3: count the frames; close the notice when it is old or a player is out of range */
    if (g_u32(ctx, self + BPREP_NOTICE_WINDOW) != 0) {
        const u32 count = g_u32(ctx, BPREP_NOTICE_FRAMES);
        ctx->gpr[3] = count;
        g_w32(ctx, BPREP_NOTICE_FRAMES, count + 1);
        int close = (s32)count > NOTICE_MAX_FRAMES;
        if (!close) close = guest_call(ctx, PSO3_Player_CheckOutOfRange) != 0;       /* Player_CheckOutOfRange */
        if (close) {
            const u32 w = g_u32(ctx, self + BPREP_NOTICE_WINDOW);
            ctx->gpr[3] = w;
            if (w) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + BPREP_NOTICE_WINDOW, 0); }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802AAFF4 PSO3_GetGlobalByte6CC8_ThunkB (16 instructions). Constructor-like: GetGlobalByte6CC8(self), then byte +4 =
 * 0x32 and byte +1 = 5. Returns self. */
void port_GetGlobalByte6CC8_ThunkB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* base constructor, then the packet header bytes of this (5-word) packet */
    guest_call(ctx, PSO3_GetGlobalByte6CC8, self);
    g_w8(ctx, self + PACKET_COMMAND, 0x32);
    g_w8(ctx, self + PACKET_SIZE_BYTE, 5);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802ACA88 PSO3_TCCAdMultiPlyChrSelect_Render (9 instructions). Only calls PSO3_TAdDrawLineCtrl_GetInstance (its result
 *  is compared with 1 but nothing follows); returns that instance. */
void port_TCCAdMultiPlyChrSelect_Render(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* the original only looks the instance up (its result stays in r3) */
    guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance);
    port_frame_leave(ctx, 0x10);
}

/* TCCAdMultiPlyChrSelect screen. */
enum {
    CHRSEL_STATE_ENTERED = 0x1C,  /* cleared when the state changed */
    CHRSEL_STATE = 0x20,
    CHRSEL_PREV_STATE = 0x24,
    CHRSEL_LOCKED = 0x40,         /* s32: the selection is locked in */
    CHRSEL_MODE = 0x48,           /* 0 / 2 build labels, 1 = pad port 0 only */
    CHRSEL_SLOT = 0x4C,           /* the clamped selected slot */
    CHRSEL_DRAW_TASK = 0x5C,      /* -> draw-line task */
    CHRSEL_LAYOUT_A = 0xA0, CHRSEL_LAYOUT_B = 0xA4,   /* the two label layouts */
    CHRSEL_PTMF_COPY = 0x1D4,     /* the member-function table is copied to table + this */
    CHRSEL_PTMF_SIZE = 12,        /* bytes per __ptmf record */
    CHRSEL_TEXT_GROUP = 0x17,     /* text group of the labels */
    /* SetSlotLabel */
    CHRSEL_SCREEN_STATE = 0x34, CHRSEL_LAYOUT = 0x6C,
    CHRSEL_LABELS = 0x2B4,        /* 16-byte records per slot */
    CHRSEL_LABEL_POS = 0x294,
    LAYER_ELEM = 0x1C             /* the layout element embedded in a scene layer */
};
#define CHRSEL_PTMF_SOURCE G_CHRSEL_PTMF_SOURCE        /* the member-function table of the screen's states */
#define CHRSEL_PTMF_COPIED SMALL_DATA(-0x4174)   /* byte: the table was copied */
#define CHRSEL_EMPTY_TEXT SMALL_DATA(-0x6A50)    /* the empty label string */
#define CHRSEL_LABEL_TEXT_IDS G_CHRSEL_LABEL_TEXT_IDS        /* u32[2][2]: label texts for states 1 and 2 */

/* TCCAdMultiPlyChrSelect fields (named in readability round 3). */
enum {
    CHRSEL_PAD_ACTIVE = 0x3C,   /* s32 1 while a pad port is active, 0 shows the no-pad text */
};

/** 802B014C PSO3_TCCAdMultiPlyChrSelect_Update (515 instructions). Per-frame update of the multi-player
 *  character-select screen (self = arg3). Sets the menu camera and light, syncs the two layout elements
 *  (+0xA0 / +0xA4) with the draw-line task at +0x5C, chooses the two label strings (r14, r15) from the screen
 *  mode (+0x48), the state (+0x20), the "locked" flag (+0x40) and the pad/slot state, and writes them into
 *  both layouts. The first time through (byte r13-0x4174 is 0) it copies the 0x1D4-byte member-function table
 *  at 0x80480160 to 0x80480334 and sets the byte. Finally it remembers the state (+0x24), stores the clamped
 *  slot (+0x4C), calls the state's member function (12-byte record at 0x80480334 + state * 12 through
 *  __ptmf_scall) and clears +0x1C when the state changed. Returns the previous state (+0x24). */
void port_TCCAdMultiPlyChrSelect_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_gpr[32];
    for (unsigned r = 14; r <= 31; r++) saved_gpr[r] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x100);
    const u32 table = CHRSEL_PTMF_SOURCE;                                   /* lis -0x7fb8; addi 0x160 */
    ctx->gpr[30] = self;
    ctx->gpr[31] = table;
    ctx->gpr[14] = ctx->gpr[15] = g_u32(ctx, CHRSEL_EMPTY_TEXT);        /* default (empty) strings */
    /* step 1: menu camera and light */
    guest_call(ctx, PSO3_MenuScene_SetCameraAndLight, self);
    g_w32(ctx, self + CHRSEL_PAD_ACTIVE, 1);
    /* step 2: the draw-line task flag follows the two layouts */
    if (g_u32(ctx, self + CHRSEL_DRAW_TASK) != 0) {
        u32 layout = g_u32(ctx, self + CHRSEL_LAYOUT_A);
        if (layout) {
            if ((s32)guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_IsSelectionReady, layout) != 0)      /* IsSelectionReady */
                guest_call(ctx, PSO3_Flags4_ClearBit1, g_u32(ctx, self + CHRSEL_DRAW_TASK));   /* Flags4_ClearBit1 */
            else
                guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4, g_u32(ctx, self + CHRSEL_DRAW_TASK));   /* TAdDrawLineTask_SetFlag4 */
            layout = g_u32(ctx, self + CHRSEL_LAYOUT_B);
        } else layout = g_u32(ctx, self + CHRSEL_LAYOUT_B);
        if (layout) {
            if ((s32)guest_call(ctx, PSO3_Field34_Equals_ThunkA, layout) != 0)      /* Field34_Equals_ThunkA */
                guest_call(ctx, PSO3_Flags4_ClearBit1, g_u32(ctx, self + CHRSEL_DRAW_TASK));
            else
                guest_call(ctx, PSO3_TAdDrawLineTask_SetFlag4, g_u32(ctx, self + CHRSEL_DRAW_TASK));
        }
    }
    /* step 3: the labels depend on mode, state, lock and pad (r14 = first, r15 = second) */
    /* choose the two label strings */
    do {
        if (g_s32(ctx, self + CHRSEL_MODE) != 1 && (s32)guest_call(ctx, PSO3_Pad_IsPortActive, 0) == 0) {   /* pad port 0 not active */
            g_w32(ctx, self + CHRSEL_PAD_ACTIVE, 0);
            ctx->gpr[14] = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 0x0B);
            break;
        }
        const s32 mode = g_s32(ctx, self + CHRSEL_MODE);
        if (mode == 1) { ctx->gpr[14] = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 1); break; }
        if (mode < 0 || mode >= 3) break;                            /* only modes 0 and 2 build labels */
        const s32 state = g_s32(ctx, self + CHRSEL_STATE);
        if (state >= 0x0C && state < 0x19) {
            if ((s32)guest_call(ctx, PSO3_Pad_CountAssigned) > 0) {
                if (g_s32(ctx, self + CHRSEL_LOCKED) == 0) {
                    const u32 file = guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_GetSelectedFile);   /* GetSelectedFile (both mode branches call it) */
                    const u32 valid = guest_call(ctx, PSO3_Table4_GetValidValue, file);
                    ctx->gpr[14] = guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_FormatSlotLabel, self, valid);   /* FormatSlotLabel */
                    break;
                }
            } else if (g_s32(ctx, self + CHRSEL_LOCKED) == 0) break;
            ctx->gpr[14] = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 0x0D);
            ctx->gpr[15] = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 0x0E);
            break;
        }
        if (state >= 3) {
            const u32 slot = guest_call(ctx, PSO3_ChrSel_ClampSelectedSlot);
            if (guest_call(ctx, PSO3_Pad_IsPortActive, slot) != 0) {
                if (g_s32(ctx, self + CHRSEL_LOCKED) == 0) {
                    const u32 file = guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_GetSelectedFile);
                    ctx->gpr[14] = guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_FormatSlotLabel, self, file);
                    break;
                }
                ctx->gpr[14] = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 0x0D);
                ctx->gpr[15] = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 0x0E);
                break;
            }
        }
        if (g_s32(ctx, self + CHRSEL_LOCKED) != 0) {
            ctx->gpr[14] = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 0x0D);
            ctx->gpr[15] = guest_call(ctx, PSO3_Text_GetString_8008DBDC, CHRSEL_TEXT_GROUP, 0x0E);
        }
    } while (0);
    /* write the labels into both layouts */
    if (g_u32(ctx, self + CHRSEL_LAYOUT_A)) {
        guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_SetSlotLabel, g_u32(ctx, self + CHRSEL_LAYOUT_A), 0, ctx->gpr[14]);   /* SetSlotLabel */
        guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_SetSlotLabel, g_u32(ctx, self + CHRSEL_LAYOUT_A), 1, ctx->gpr[15]);
    }
    if (g_u32(ctx, self + CHRSEL_LAYOUT_B)) {
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_Thunk, g_u32(ctx, self + CHRSEL_LAYOUT_B), 0, ctx->gpr[14]);   /* LayoutElem_SetTextBoxed_Thunk */
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_Thunk, g_u32(ctx, self + CHRSEL_LAYOUT_B), 1, ctx->gpr[15]);
    }
    /* first call: copy the 0x1D4-byte member-function table to table + CHRSEL_PTMF_COPY */
    /* step 4: first call: copy the 0x1D4-byte member-function table (the original bounces words through its frame) */
    if ((s8)g_u8(ctx, CHRSEL_PTMF_COPIED) == 0) {
        const u32 dst = table + CHRSEL_PTMF_COPY;
        for (u32 off = 0; off <= 0x1D0; off += 4) {
            const u32 word = g_u32(ctx, table + off);
            g_w32(ctx, dst + off, word);
            /* the original bounces most words through its own stack frame; those slots stay behind */
            if (off == 0x64) g_w32(ctx, sp + 0xA4, word);
            else if (off >= 0x68 && off <= 0xB0) g_w32(ctx, sp + (off - 0x60), word);
            else if (off == 0x118) g_w32(ctx, sp + 0xA8, word);
            else if (off >= 0x11C && off <= 0x164) g_w32(ctx, sp + 0x54 + (off - 0x11C), word);
            else if (off == 0x1CC) g_w32(ctx, sp + 0xAC, word);
            else if (off == 0x1D0) g_w32(ctx, sp + 0xA0, word);
        }
        /* registers the original leaves holding copied words */
        ctx->gpr[16] = dst;
        for (unsigned r = 17; r <= 29; r++) ctx->gpr[r] = g_u32(ctx, table + 0x168 + (r - 17) * 4);
        ctx->gpr[14] = g_u32(ctx, table + 0x1C8);
        ctx->gpr[15] = g_u32(ctx, table + 0x1D0);
        g_w8(ctx, CHRSEL_PTMF_COPIED, 1);
    }
    /* step 5: remember the state, store the slot, run the state's member function, clear the entered flag on a change */
    g_w32(ctx, self + CHRSEL_PREV_STATE, g_u32(ctx, self + CHRSEL_STATE));
    g_w32(ctx, self + CHRSEL_SLOT, guest_call(ctx, PSO3_ChrSel_ClampSelectedSlot));           /* ClampSelectedSlot */
    ctx->gpr[12] = table + CHRSEL_PTMF_COPY + (u32)(g_s32(ctx, self + CHRSEL_STATE) * CHRSEL_PTMF_SIZE);
    guest_call(ctx, SDK___ptmf_scall, self);                              /* __ptmf_scall(record, self) */
    ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PREV_STATE);
    if ((s32)ctx->gpr[3] != g_s32(ctx, self + CHRSEL_STATE)) g_w32(ctx, self + CHRSEL_STATE_ENTERED, 0);
    for (unsigned r = 14; r <= 31; r++) ctx->gpr[r] = saved_gpr[r];
    port_frame_leave(ctx, 0x100);
}

/** 802B1408 PSO3_TCCAdMultiPlyChrSelect_SetSlotLabel (35 instructions). r3 = screen, r4 = slot, r5 = value: stores r5
 *  at screen + slot*16 + 0x2B4. When the screen state (0x34) is 1 or 2 and the layout object (0x6C) exists, the slot's
 *  label text (word table at 0x8041F6D0 (lis -0x7fbe; addi -0x930), 2 rows of 8 bytes: row 0 for state 1, row 1 for
 *  state 2, indexed by slot) is put into the layout object+0x1C with PSO3_LayoutElem_SetTextBoxed(layout+0x1C, text,
 *  screen + (slot+2)*16 + 0x294). The original's beq after the subfe tests the earlier cmplwi (always "not null") so
 *  the +0x1C is unconditional. */
void port_TCCAdMultiPlyChrSelect_SetSlotLabel(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4], value = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    /* the slot's label value is stored first */
    const u32 field = self + (slot << 4);
    g_w32(ctx, field + CHRSEL_LABELS, value);
    ctx->gpr[3] = field;
    const u32 state = g_u32(ctx, self + CHRSEL_SCREEN_STATE);
    /* states 1 and 2 also show the slot's label text in the layout */
    if (state == 1 || state == 2) {
        const u32 layout = g_u32(ctx, self + CHRSEL_LAYOUT);
        ctx->gpr[3] = layout;
        if (layout != 0) {
            const u32 table = CHRSEL_LABEL_TEXT_IDS;                      /* lis -0x7fbe; addi -0x930 */
            const u32 row = state != 1 ? 1 : 0;                 /* subfic/addic/subfe: (1 - state) != 0 */
            const u32 text = g_u32(ctx, table + (row << 3) + (slot << 2));
            guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, layout + LAYER_ELEM, text, self + ((slot + 2) << 4) + CHRSEL_LABEL_POS);
        }
    }
    port_frame_leave(ctx, 0x10);
}

/* TPagedInfoScreen / TFileBrowserList: one object; the layers are scene layers made by TAeLayer_Create. */
enum {
    PIS_INTRO_LAYER = 0x1C,
    PIS_LAYER_109 = 0x20, PIS_LAYER_107 = 0x24, PIS_LAYER_10D = 0x28,
    PIS_LAYER_DC = 0x2C,              /* carries the list layout and the draw callbacks */
    PIS_LAYER_144 = 0x48,
    PIS_LAYER_D2 = 0x4C, PIS_LAYER_D6 = 0x50, PIS_LAYER_8 = 0x54,
    PIS_ENTRY_OBJ = 0x5C,             /* the browsed entry (pairs, flags) */
    PIS_PAGE_STATE = 0x60,            /* 1 intro, 2 detail */
    PIS_LAYER_FACTORY = 0x64,
    PIS_DRAW_ARG = 0x70,
    PIS_STATE_INTRO = 1, PIS_STATE_DETAIL = 2,
    FBL_SHOWN_ENTRY = 0x98,           /* the entry whose texts are shown */
    FBL_LAST_SELECTION = 0x9C,
    FBL_FADING_IN = 0xA0,             /* 1 while the new entry fades in */
    FBL_FADE = 0xA4,                  /* fade value 0..FBL_FADE_MAX */
    FBL_SCROLL = 0xA8,                /* scroll offset in entries */
    FBL_VISIBLE_ROWS = 0xB0,
    FBL_ENTRY_COUNT = 0xB4,
    FBL_TOGGLE = 0xE8,                /* flips each time the blink reaches its low end */
    FBL_FADE_STEP = 0x7F, FBL_FADE_MAX = 0xFF,
    FBL_ELEM_UP = 0x21, FBL_ELEM_DOWN = 0x1F,   /* layout elements of the scroll arrows */
    FBL_TEXT_UP = 0x3A, FBL_TEXT_DOWN = 0x3B,   /* their texts */
    STK_PAIR_A = 8, STK_PAIR_B = 0x0C           /* the two floats Object_GetPair38 returns */
};
#define FBL_SCROLL_DEADZONE CONST_POOL(-0x37DC)   /* f32 0.1: smallest pair value that scrolls */
#define FBL_SCROLL_SPEED CONST_POOL(-0x37D8)      /* f32 15.0: entries per unit */
#define FBL_SCROLL_MIN CONST_POOL(-0x3818)        /* f32 0.0 */

/** 802B7F6C PSO3_TFileBrowserList_UpdateEntryTexts (168 instructions). Per-frame update of the file browser list:
 *  tracks the selected entry (+0x9C vs the object's +0x2C value), runs the fade value (+0xA4, 0..0xFF, step 0x7F) and
 *  the scroll offset (+0xA8, limited by +0xB0/+0xB4), shows the "more above/below" arrows (text 0x3A/0x3B) in the
 *  layout, scrolls by the entry's y-offset, then sets the entry animation clip and refreshes the entry visuals.
 *  Argument: r3 = list object. */
void port_TFileBrowserList_UpdateEntryTexts(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    /* step 1: a new selection restarts the fade (fade out, switch the shown entry, fade in) */
    u32 changed = 0;
    ctx->gpr[30] = g_u32(ctx, self + FBL_LAST_SELECTION);
    const u32 current = guest_call(ctx, PSO3_Object_Get2c, g_u32(ctx, self + PIS_ENTRY_OBJ));   /* Object_Get2c */
    if ((s32)ctx->gpr[30] != (s32)current) changed = 1;
    ctx->gpr[29] = changed;
    if (changed) {                                               /* the selection changed: restart the fade */
        g_w32(ctx, self + FBL_FADING_IN, 0);
        g_w32(ctx, self + FBL_LAST_SELECTION, current);
    }
    if (g_u32(ctx, self + FBL_FADING_IN) != 0) {                          /* fading in */
        g_w32(ctx, self + FBL_FADE, g_u32(ctx, self + FBL_FADE) + FBL_FADE_STEP);
        if (g_s32(ctx, self + FBL_FADE) > FBL_FADE_MAX) g_w32(ctx, self + FBL_FADE, FBL_FADE_MAX);
    } else {                                                     /* fading out */
        g_w32(ctx, self + FBL_FADE, g_u32(ctx, self + FBL_FADE) - FBL_FADE_STEP);
        if (g_s32(ctx, self + FBL_FADE) < 0) {
            g_w32(ctx, self + FBL_FADE, 0);
            g_w32(ctx, self + FBL_SHOWN_ENTRY, current);
            g_w32(ctx, self + FBL_FADING_IN, 1);
            g_w32(ctx, self + FBL_SCROLL, 0);
            g_w32(ctx, self + FBL_VISIBLE_ROWS, 0);
        }
    }
    /* step 2: clear the scroll arrows, then show those that apply (entries above / below the window) */
    guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + PIS_LAYER_DC) + LAYER_ELEM, FBL_ELEM_UP);   /* LayoutElem_Clear */
    guest_call(ctx, PSO3_LayoutElem_Clear_8024EEE4, g_u32(ctx, self + PIS_LAYER_DC) + LAYER_ELEM, FBL_ELEM_DOWN);
    if (g_u32(ctx, self + FBL_TOGGLE) == 0 && g_s32(ctx, self + FBL_VISIBLE_ROWS) > 0) {
        const u32 visible_rows = g_u32(ctx, self + FBL_VISIBLE_ROWS);
        const u32 offset = g_u32(ctx, self + FBL_SCROLL);
        const u32 entry_count = g_u32(ctx, self + FBL_ENTRY_COUNT);
        const u32 up = ((0u - offset) & ~offset) >> 31;          /* offset > 0: entries hidden above */
        const u32 room = entry_count - offset;
        const u32 x = room ^ visible_rows;
        const u32 down = (u32)(((s32)x >> 1) - (s32)(x & room)) >> 31;   /* signed (limit - offset) < total idiom */
        ctx->gpr[29] = up;
        ctx->gpr[30] = down;
        if (up != 0)
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + PIS_LAYER_DC) + LAYER_ELEM, FBL_ELEM_UP, FBL_TEXT_UP);   /* SetTextByIndex */
        if (down != 0)
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + PIS_LAYER_DC) + LAYER_ELEM, FBL_ELEM_DOWN, FBL_TEXT_DOWN);
        /* step 3: scroll by the entry pair when an arrow is shown and the pair is past the dead zone */
        guest_call(ctx, PSO3_Object_GetPair38, g_u32(ctx, self + PIS_ENTRY_OBJ), sp + STK_PAIR_B, sp + STK_PAIR_A);  /* Object_GetPair38 */
        if (up != 0 || down != 0) {
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_PAIR_A));
            guest_call(ctx, PSO3_fabsfViaThunk);                        /* fabsf(f1) -> f1 */
            const float threshold = g_f32(ctx, FBL_SCROLL_DEADZONE);
            if (ctx->fpr[1] > (double)threshold) {
                const u32 BIAS = G_BIAS_80420BC0;                    /* lis -0x7fbe; lfd 0xbc0 */
                const u32 cur = g_u32(ctx, self + FBL_SCROLL);
                g_w32(ctx, sp + 0x10, 0x43300000u);
                g_w32(ctx, sp + 0x14, cur ^ 0x80000000u);
                const double bias = read_f64(ctx, BIAS);
                const float mult = g_f32(ctx, FBL_SCROLL_SPEED);
                const float delta = g_f32(ctx, sp + STK_PAIR_A);
                const float scroll_f = (float)(read_f64(ctx, sp + 0x10) - bias);
                set_fpr(ctx, 1, scroll_f);
                g_w32(ctx, sp + 0x20, 0x43300000u);
                const float low = g_f32(ctx, FBL_SCROLL_MIN);
                set_fpr(ctx, 1, h111_g5_fmadds(ctx, mult, delta, scroll_f));
                const u32 next = h111_g5_fctiwz(ctx, 1, ctx->fpr[1], sp + 0x18);   /* fctiwz */
                g_w32(ctx, self + FBL_SCROLL, next);
                const u32 r4 = g_u32(ctx, self + FBL_SCROLL);
                g_w32(ctx, sp + 0x24, r4 ^ 0x80000000u);
                h111_g5_lfd(ctx, 1, sp + 0x20);
                set_fpr(ctx, 1, (float)(ctx->fpr[1] - bias));
                if ((float)ctx->fpr[1] < low) {                  /* fcmpo f1, f0 + bge */
                    g_w32(ctx, self + FBL_SCROLL, 0);
                } else {
                    const u32 room2 = g_u32(ctx, self + FBL_ENTRY_COUNT) - g_u32(ctx, self + FBL_VISIBLE_ROWS);
                    if ((s32)r4 > (s32)room2) g_w32(ctx, self + FBL_SCROLL, room2);
                }
            }
        }
    }
    /* step 4: entry animation clip, entry visuals, optional clip refresh */
    if (guest_call(ctx, PSO3_TFileBrowserList_IsEntryFile, g_u32(ctx, self + PIS_ENTRY_OBJ), 0xFFFFFFFFu) != 0) {   /* TFileBrowserList_IsEntryFile */
        const u32 flags = guest_call(ctx, PSO3_Ae_Get4_8024F2EC, g_u32(ctx, self + PIS_LAYER_D6) + LAYER_ELEM);   /* Ae_Get4 */
        if ((flags & 0x20u) != 0)
            guest_call(ctx, PSO3_AeAnimPlayer_SetClip_Thunk, g_u32(ctx, self + PIS_LAYER_D6) + LAYER_ELEM, 0xD6, 0x10);   /* AeAnimPlayer_SetClip_Thunk */
    } else {
        guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, self + PIS_LAYER_D6) + LAYER_ELEM);   /* CardObjFlags_Set20 */
    }
    guest_call(ctx, PSO3_TFileBrowserList_UpdateEntryVisual, self);                          /* TFileBrowserList_UpdateEntryVisual */
    if (guest_call(ctx, PSO3_Object_GetEc, self) == 0) {               /* Object_GetEc */
        if (guest_call(ctx, PSO3_Object_Get40, g_u32(ctx, self + PIS_ENTRY_OBJ)) != 0) {      /* Object_Get40 */
            if (guest_call(ctx, PSO3_TFileBrowserList_IsEntryFile, g_u32(ctx, self + PIS_ENTRY_OBJ), 0xFFFFFFFFu) != 0)
                guest_call(ctx, PSO3_AeAnimPlayer_SetClipViaThunk, self);              /* AeAnimPlayer_SetClipViaThunk */
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 802B91E8 PSO3_TPagedInfoScreen_Page_Detail (117 instructions). Page handler of the info screen r3, r4 = phase.
 *  Phase 0 (set up): state (0x60) = 2, DeleteLayers, creates the layers 0x109 (0x20), 0x107 (0x24), 0x10D (0x28),
 *  0xDC (0x2C, flags 1), 0x144 (0x48, flags 0x40), hooks five draw callbacks on layer 0x2C (ids 0x4B, 0x3D, 0x3F,
 *  0x3B, 0x37 with the callbacks 0x802B7E54, 0x802B7B2C, 0x802B7AE8, 0x802B72C0, 0x802B71E8 and the screen+0x70
 *  argument), creates 0xD2 (0x4C, flags 0x10) and 0xD6 (0x50, flags 0; then CardObjFlags_Set20) and 8 (0x54; then
 *  CardObjFlags_Set80), then SetupDetailPage, InitFields98, SetCursor(-1), SetCardSprite and InitFieldsC0.
 *  Any other phase refreshes the page (UpdateLayout, UpdateEntryTexts, UpdateAeAndText, UpdateSelectionPreview).
 *  Returns 0. Creates / deletes scene layers (host-side GX objects). */
void port_TPagedInfoScreen_Page_Detail(CPUState* ctx) {
    const u32 self = ctx->gpr[3], phase = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (phase == 0) {
        /* layer id, creation flags and the object field that keeps the layer */
        static const struct { u32 id, flags, field; } layers[5] = {
            { 0x109, 1, PIS_LAYER_109 }, { 0x107, 1, PIS_LAYER_107 }, { 0x10D, 1, PIS_LAYER_10D }, { 0xDC, 1, PIS_LAYER_DC }, { 0x144, 0x40, PIS_LAYER_144 } };
        /* draw callbacks hooked onto the layout of layer 0xDC (element id, callback) */
        static const struct { u32 id, callback; } hooks[5] = {
            { 0x4B, PSO3_TutorialWindow_DrawFileTooltip /* lis -0x7fd5; addi 0x7e54 */ }, { 0x3D, PSO3_TutorialWindow_DrawDownloadTooltip /* lis -0x7fd5; addi 0x7b2c */ },
            { 0x3F, PSO3_TPagedInfoScreen_DrawTextAndGrid /* lis -0x7fd5; addi 0x7ae8 */ }, { 0x3B, PSO3_TutorialWindow_DrawTextFrameA /* lis -0x7fd5; addi 0x72c0 */ },
            { 0x37, PSO3_TutorialWindow_DrawTextFrameB /* lis -0x7fd5; addi 0x71e8 */ } };
        g_w32(ctx, self + PIS_PAGE_STATE, PIS_STATE_DETAIL);
        guest_call(ctx, PSO3_TPagedInfoScreen_DeleteLayers);                           /* DeleteLayers (r3 = self still) */
        /* create the five layers */
        for (int i = 0; i < 5; i++)
            g_w32(ctx, self + layers[i].field, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PIS_LAYER_FACTORY), layers[i].id, layers[i].flags));
        /* hook the five draw callbacks */
        for (int i = 0; i < 5; i++)
            guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, g_u32(ctx, self + PIS_LAYER_DC) + LAYER_ELEM, hooks[i].id, hooks[i].callback, self + PIS_DRAW_ARG);
        g_w32(ctx, self + PIS_LAYER_D2, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PIS_LAYER_FACTORY), 0xD2, 0x10));
        g_w32(ctx, self + PIS_LAYER_D6, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PIS_LAYER_FACTORY), 0xD6, 0));
        guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, self + PIS_LAYER_D6) + LAYER_ELEM);      /* CardObjFlags_Set20 */
        g_w32(ctx, self + PIS_LAYER_8, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PIS_LAYER_FACTORY), 8, 1));
        guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + PIS_LAYER_8) + LAYER_ELEM);      /* CardObjFlags_Set80 */
        /* initialise the page fields and the cursor / card sprite */
        guest_call(ctx, PSO3_TPagedInfoScreen_SetupDetailPage, self);                     /* SetupDetailPage */
        guest_call(ctx, PSO3_Object_InitFields98, self);                     /* InitFields98 */
        guest_call(ctx, PSO3_ScrollList_SetCursor, self, 0xFFFFFFFFu);        /* ScrollList_SetCursor(-1) */
        guest_call(ctx, PSO3_TAeLayer_SetCardSprite, self);                     /* SetCardSprite */
        guest_call(ctx, PSO3_Object_InitFieldsC0, self);                     /* InitFieldsC0 */
    } else {
        /* any other phase: refresh the page */
        guest_call(ctx, PSO3_TFileBrowserList_UpdateLayout, self);                     /* UpdateLayout (r3 = self still) */
        guest_call(ctx, PSO3_TFileBrowserList_UpdateEntryTexts, self);                     /* UpdateEntryTexts */
        guest_call(ctx, PSO3_LayoutElem_UpdateAeAndText, self);                     /* UpdateAeAndText */
        guest_call(ctx, PSO3_TPagedInfoScreen_UpdateSelectionPreview, self);                     /* UpdateSelectionPreview */
    }
    ctx->gpr[3] = 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B93E0 PSO3_TPagedInfoScreen_Page_Intro (50 instructions). Intro page of a paged info screen
 *  (self = arg3, step = arg4). Step 0: marks the page started (+0x60 = 1), deletes the old layers and creates
 *  the intro layer (+0x1C) from the layer factory at +0x64 (id 0x142 if the object at +0x5C answers
 *  Get44, else 0x10F); returns 0. Otherwise: returns 1 when there is no layer or its flag 0x80 test says
 *  done; else, if the object at +0x5C answers Get48B, sets the layer's float 30 and returns 0. */
void port_TPagedInfoScreen_Page_Intro(CPUState* ctx) {
    const u32 self = ctx->gpr[3], step = ctx->gpr[4];
    const u32 saved_r31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (step == 0) {
        /* step 0: mark the intro started and create its layer (0x142 for an entry with Get44, else 0x10F) */
        g_w32(ctx, self + PIS_PAGE_STATE, PIS_STATE_INTRO);
        guest_call(ctx, PSO3_TPagedInfoScreen_DeleteLayers, self);                          /* DeleteLayers */
        if (guest_call(ctx, PSO3_Object_Get44, g_u32(ctx, self + PIS_ENTRY_OBJ)))   /* Object_Get44 */
            g_w32(ctx, self + PIS_INTRO_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PIS_LAYER_FACTORY), 0x142, 0x10));
        else
            g_w32(ctx, self + PIS_INTRO_LAYER, guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PIS_LAYER_FACTORY), 0x10F, 0x10));
        ctx->gpr[3] = 0;
    } else {
        /* later steps: finished (1) when there is no layer or its flag 0x80 test says so; otherwise optionally set its float to 3.0 */
        const u32 layer = g_u32(ctx, self + PIS_INTRO_LAYER);
        if (layer == 0 || (s32)guest_call(ctx, PSO3_CardObjFlags_Test80, layer + LAYER_ELEM) != 0) {   /* CardObjFlags_Test80 */
            ctx->gpr[3] = 1;
        } else {
            if (guest_call(ctx, PSO3_Object_Get48B, g_u32(ctx, self + PIS_ENTRY_OBJ))) {           /* Object_Get48B */
                set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x37B4));
                guest_call(ctx, PSO3_Ae_SetF30_8024F298, g_u32(ctx, self + PIS_INTRO_LAYER) + LAYER_ELEM);        /* Ae_SetF30 */
            }
            ctx->gpr[3] = 0;
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B98BC PSO3_fabsfViaThunk (8 instructions). Tail thunk: calls PSO3_fabsf with the live argument (f1) and returns its
 *  float result in f1. */
void port_fabsfViaThunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* the float argument stays in f1 and the result comes back in f1 */
    guest_call(ctx, PSO3_fabsf_80013FE8, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/* File browser entry blink and scroll animation. */
enum {
    FBL_CARD_OBJ = 0x48,          /* -> the card layer (PIS_LAYER_144) */
    FBL_SCROLL_X = 0xE0, FBL_SCROLL_Y = 0xE4,   /* f32 scroll offsets */
    FBL_BLINK_ACTIVE = 0xEC, FBL_BLINK_DIR = 0xF0,
    FBL_BLINK = 0xF4,             /* f32 blink value */
    FBL_FRAMES = 0xF8             /* frames of animation */
};
#define FBL_BLINK_STEP (GUEST_R2 - 0x3778)     /* f32 0.25 */
#define FBL_BLINK_MAX (GUEST_R2 - 0x37A0)      /* f32 1.0 */
#define FBL_ZERO (GUEST_R2 - 0x379C)           /* f32 0.0 */
#define FBL_PAIR_DEADZONE (GUEST_R2 - 0x3774)  /* f32 0.1 */
#define FBL_PAIR_SCALE (GUEST_R2 - 0x3770)     /* f32 18.0 */
#define FBL_SCROLL_X_MIN (GUEST_R2 - 0x376C)   /* f32 10.0 */
#define FBL_SCROLL_X_MAX (GUEST_R2 - 0x3768)   /* f32 80.0 */
#define FBL_SCROLL_Y_WRAP (GUEST_R2 - 0x3764)  /* f32 360.0 */
#define FBL_PARTICLE_TEMPLATE G_FBL_PARTICLE_TEMPLATE      /* f32[4]: 0, 1, 1, 1 - the particle control block, first float replaced by the blink */

/** 802BA10C PSO3_TFileBrowserList_UpdateEntryVisual (129 instructions). Per-frame animation of one file browser entry
 * (r3 = list entry object): runs the blink fade (+0xF4 ramps up/down between r2 constants, +0xEC active, +0xF0
 * direction, +0xE8 toggles), flags the card object (+0x48 + 0x1C) and, while +0xE8 is set, scrolls the offsets +0xE0 /
 * +0xE4 by the entry pair at +0x5C (+0x38 / +0x3C) with wrap/clamp, updates the particle colour and counts +0xF8. */
void port_TFileBrowserList_UpdateEntryVisual(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    /* step 1: a non-file entry that is toggled on refreshes its clip */
    guest_call(ctx, PSO3_TFileBrowserList_IsEntryFile, g_u32(ctx, self + PIS_ENTRY_OBJ), 0xFFFFFFFFu);      /* IsEntryFile */
    if (ctx->gpr[3] == 0 && g_u32(ctx, self + FBL_TOGGLE) != 0) guest_call(ctx, PSO3_AeAnimPlayer_SetClipViaThunk, self);
    /* step 2: blink: the value ramps up (direction set) or down; at the low end the direction flips and the toggle changes */
    if (g_u32(ctx, self + FBL_BLINK_ACTIVE) != 0) {
        if (g_u32(ctx, self + FBL_BLINK_DIR) != 0) {
            set_fpr(ctx, 2, g_f32(ctx, self + FBL_BLINK));
            set_fpr(ctx, 1, g_f32(ctx, FBL_BLINK_STEP));
            set_fpr(ctx, 0, g_f32(ctx, FBL_BLINK_MAX));
            set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
            write_f32(ctx, self + FBL_BLINK, ctx->fpr[1]);
            set_fpr(ctx, 1, g_f32(ctx, self + FBL_BLINK));
            if (ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) g_w32(ctx, self + FBL_BLINK_ACTIVE, 0);
        } else {
            set_fpr(ctx, 2, g_f32(ctx, self + FBL_BLINK));
            set_fpr(ctx, 1, g_f32(ctx, FBL_BLINK_STEP));
            set_fpr(ctx, 0, g_f32(ctx, FBL_ZERO));
            set_fpr(ctx, 1, (float)(ctx->fpr[2] - ctx->fpr[1]));
            write_f32(ctx, self + FBL_BLINK, ctx->fpr[1]);
            set_fpr(ctx, 1, g_f32(ctx, self + FBL_BLINK));
            if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {
                write_f32(ctx, self + FBL_BLINK, ctx->fpr[0]);
                g_w32(ctx, self + FBL_BLINK_DIR, 1);
                g_w32(ctx, self + FBL_TOGGLE, g_u32(ctx, self + FBL_TOGGLE) == 0 ? 1 : 0);
            }
        }
    }
    guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, self + FBL_CARD_OBJ) + LAYER_ELEM);           /* CardObjFlags_Set20 */
    /* step 3: while toggled, scroll X / Y by the entry pair (clamped / wrapped) and update the particle colour block */
    if (g_u32(ctx, self + FBL_TOGGLE) != 0) {
        guest_call(ctx, PSO3_Object_GetPair38, g_u32(ctx, self + PIS_ENTRY_OBJ), sp + STK_PAIR_B, sp + STK_PAIR_A);   /* GetPair38 */
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_PAIR_A));
        guest_call(ctx, PSO3_fabsfViaThunk);                                        /* fabsf */
        set_fpr(ctx, 0, g_f32(ctx, FBL_PAIR_DEADZONE));
        if (ctx->fpr[1] > ctx->fpr[0]) {
            set_fpr(ctx, 3, g_f32(ctx, FBL_PAIR_SCALE));
            set_fpr(ctx, 2, g_f32(ctx, sp + STK_PAIR_A));
            set_fpr(ctx, 1, g_f32(ctx, self + FBL_SCROLL_X));
            set_fpr(ctx, 0, g_f32(ctx, FBL_SCROLL_X_MIN));
            fmadds_to_fpr(ctx, 1, 3, 2, 1);
            write_f32(ctx, self + FBL_SCROLL_X, ctx->fpr[1]);
            set_fpr(ctx, 1, g_f32(ctx, self + FBL_SCROLL_X));
            if (ctx->fpr[1] < ctx->fpr[0]) {
                write_f32(ctx, self + FBL_SCROLL_X, ctx->fpr[0]);
            } else {
                set_fpr(ctx, 0, g_f32(ctx, FBL_SCROLL_X_MAX));
                if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, self + FBL_SCROLL_X, ctx->fpr[0]);
            }
        }
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_PAIR_B));
        guest_call(ctx, PSO3_fabsfViaThunk);                                        /* fabsf */
        set_fpr(ctx, 0, g_f32(ctx, FBL_PAIR_DEADZONE));
        if (ctx->fpr[1] > ctx->fpr[0]) {
            set_fpr(ctx, 3, g_f32(ctx, FBL_PAIR_SCALE));
            set_fpr(ctx, 2, g_f32(ctx, sp + STK_PAIR_B));
            set_fpr(ctx, 0, g_f32(ctx, self + FBL_SCROLL_Y));
            set_fpr(ctx, 1, g_f32(ctx, FBL_SCROLL_Y_WRAP));
            fmadds_to_fpr(ctx, 0, 3, 2, 0);
            write_f32(ctx, self + FBL_SCROLL_Y, ctx->fpr[0]);
            set_fpr(ctx, 2, g_f32(ctx, self + FBL_SCROLL_Y));
            if (ctx->fpr[2] > ctx->fpr[1] || ctx->fpr[2] == ctx->fpr[1]) {
                set_fpr(ctx, 0, (float)(ctx->fpr[2] - ctx->fpr[1]));
                write_f32(ctx, self + FBL_SCROLL_Y, ctx->fpr[0]);
            } else {
                set_fpr(ctx, 0, g_f32(ctx, FBL_ZERO));
                if (ctx->fpr[2] < ctx->fpr[0]) {
                    set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[1]));
                    write_f32(ctx, self + FBL_SCROLL_Y, ctx->fpr[0]);
                }
            }
        }
        const u32 tmpl = FBL_PARTICLE_TEMPLATE;                                        /* lis -0x7fbe; addi 0xd28 */
        set_fpr(ctx, 0, g_f32(ctx, self + FBL_BLINK));
        const u32 w0 = g_u32(ctx, tmpl), w1 = g_u32(ctx, tmpl + 4);
        g_w32(ctx, sp + 0x10, w0);
        const u32 w2 = g_u32(ctx, tmpl + 8), w3 = g_u32(ctx, tmpl + 0x0C);
        g_w32(ctx, sp + 0x14, w1);
        g_w32(ctx, sp + 0x18, w2);
        g_w32(ctx, sp + 0x1C, w3);
        write_f32(ctx, sp + 0x10, ctx->fpr[0]);
        guest_call(ctx, PSO3_AeFlags4_ClearE0, g_u32(ctx, self + FBL_CARD_OBJ) + LAYER_ELEM);        /* AeFlags4_ClearE0 */
        guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + FBL_CARD_OBJ) + LAYER_ELEM, sp + 0x10);   /* UpdateParticleCtrl34 */
        const u32 frames = g_u32(ctx, self + FBL_FRAMES);
        ctx->gpr[3] = frames;
        g_w32(ctx, self + FBL_FRAMES, frames + 1);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TFxQueue entry. */
enum {
    FXQ_FIGURE = 0x1C,            /* -> the figure whose animation gates the effect */
    FXQ_DELAY = 0x20,             /* frames until the next step */
    FXQ_STEPS = 0x24,             /* steps left (also the fade-out factor under FXQ_FADE_STEPS) */
    FXQ_EFFECT = 0x28,            /* -> the effect object (virtual method 3 = one step) */
    FXQ_VT_STEP = 0x0C,           /* vtable slot 3 */
    FXQ_FADE_STEPS = 5,
    STK_FXQ_PARAMS = 8,           /* 4 floats for the particle control */
    STK_FXQ_MAGIC_HI = 0x18, STK_FXQ_MAGIC_LO = 0x1C   /* int -> float magic double */
};
#define FXQ_ONE (GUEST_R2 - 0x3554)       /* f32 1.0: default parameter value */
#define FXQ_FADE_DIV (GUEST_R2 - 0x34F8)  /* f32 5.0: FXQ_FADE_STEPS as a float */

/** 802CFD3C PSO3_TFxQueue_Update (71 instructions). Per-frame update of a queued effect object: deletes itself when it has
 *  no effect object (+0x28) or when its figure (+0x1C) is not animating and the delay (+0x20) is non-zero; otherwise counts
 *  the delay down (+0x20) or, at zero, calls virtual method 3 of the effect object, decrements the step count (+0x24) and
 *  sends a 4-float parameter block (first = step/const when step < 5, else the constant) to
 *  PSO3_AeObj_UpdateParticleCtrl34; the object is deleted when the step count reaches 0. */
void port_TFxQueue_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* step 1: no effect object: delete the entry */
    if (g_u32(ctx, self + FXQ_EFFECT) == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        port_frame_leave(ctx, 0x30);
        return;
    }
    /* step 2: the figure stopped animating: delete when a delay is pending, else shorten the steps to the fade length */
    if (guest_call(ctx, PSO3_TCFigure_IsAnimPlaying_8021CB48, g_u32(ctx, self + FXQ_FIGURE)) == 0) {
        if (g_s32(ctx, self + FXQ_DELAY) != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
            port_frame_leave(ctx, 0x30);
            return;
        }
        if (g_s32(ctx, self + FXQ_STEPS) > FXQ_FADE_STEPS) g_w32(ctx, self + FXQ_STEPS, FXQ_FADE_STEPS);
    }
    /* step 3: count the delay down; at zero run one step of the effect and send the particle parameters (1.0 each, or steps / 5.0 in the first) */
    const s32 delay = g_s32(ctx, self + FXQ_DELAY);
    ctx->gpr[3] = (u32)delay;
    if (delay != 0) {
        g_w32(ctx, self + FXQ_DELAY, (u32)(delay - 1));
    } else {
        const u32 obj = g_u32(ctx, self + FXQ_EFFECT);
        const u32 method = g_u32(ctx, g_u32(ctx, obj) + FXQ_VT_STEP);               /* vtable slot 3 */
        ctx->gpr[12] = method;
        ctx->ctr = method;
        guest_call(ctx, method, obj);
        const u32 steps = g_u32(ctx, self + FXQ_STEPS);
        set_fpr(ctx, 0, g_f32(ctx, FXQ_ONE));
        g_w32(ctx, self + FXQ_STEPS, steps - 1);
        write_f32(ctx, sp + STK_FXQ_PARAMS, ctx->fpr[0]);
        write_f32(ctx, sp + STK_FXQ_PARAMS + 4, ctx->fpr[0]);
        write_f32(ctx, sp + STK_FXQ_PARAMS + 8, ctx->fpr[0]);
        write_f32(ctx, sp + STK_FXQ_PARAMS + 0xC, ctx->fpr[0]);
        const s32 left = g_s32(ctx, self + FXQ_STEPS);
        if (left < FXQ_FADE_STEPS) {
            g_w32(ctx, sp + STK_FXQ_MAGIC_LO, (u32)left ^ 0x80000000u);
            g_w32(ctx, sp + STK_FXQ_MAGIC_HI, 0x43300000u);
            ctx->fpr[2] = read_f64(ctx, G_BIAS_80422708);            /* lis -0x7fbe; lfd 0x2708 */
            set_fpr(ctx, 0, g_f32(ctx, FXQ_FADE_DIV));
            ctx->fpr[1] = read_f64(ctx, sp + STK_FXQ_MAGIC_HI);
            set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[2]));               /* fsubs */
            set_fpr(ctx, 0, (float)(ctx->fpr[1] / ctx->fpr[0]));               /* fdivs */
            write_f32(ctx, sp + STK_FXQ_PARAMS, ctx->fpr[0]);
        }
        guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + FXQ_EFFECT), sp + STK_FXQ_PARAMS);
    }
    /* step 4: no steps left: delete the entry */
    if (g_s32(ctx, self + FXQ_STEPS) <= 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    port_frame_leave(ctx, 0x30);
}
