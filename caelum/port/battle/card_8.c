/* battle8.c - battle batch 8: small card-battle helpers (card record / live state / ability queries, the
 * set-cost and move-point computations, the field occupancy grid and height update) and a few thin UI layer
 * functions (render thunks, the dice-charge gauge, the pre-dice scans, the hero scientist NPC).
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees go
 * through guest_call (ported or not). Functions that save callee-saved registers (stmw / stw r31) need no code
 * for that: the port wrapper writes those frame words and a port simply never touches r22..r31 / f31.
 *
 * Common vocabulary: `this` is a battle / card-ruler client object whose vtable (at +0x18) slot 0x18 resolves a
 * card handle to a player-slot short and slot 0x1C turns that into the card's record; 0x80230910 maps a card
 * handle to its player index. The four per-player card lists live at this+0x2c (16 entries of 0x10 bytes) and
 * the live-state blocks at this+0x4c (9 entries of 0x100 bytes). A card handle is a short; -1 means none. */

#include "port.h"
#include "leafops.h"

void port_TDiceFrameAnim_Render(CPUState* ctx);
void port_TCardAssistClient_GetEffectiveCardId(CPUState* ctx);
void port_TFieldOccupancy_UpdateHeight(CPUState* ctx);
void port_TFieldOccupancy_BuildOccupancyGrid(CPUState* ctx);
void port_TCardRulerClient_GetCardRecord(CPUState* ctx);
void port_TCardRulerClient_GetEffectiveCardId(CPUState* ctx);
void port_Card_CheckId29f(CPUState* ctx);
void port_Pathfind_StepCost(CPUState* ctx);
void port_Card_ComputeSetCost(CPUState* ctx);
void port_CardHandle_GetPlayerIndex_Thunk(CPUState* ctx);
void port_Card_GetMovePoints(CPUState* ctx);
void port_AbilityCtx_GetRecordById(CPUState* ctx);
void port_AbilityCtx_IsEntryLive(CPUState* ctx);
void port_AbilityCtx_GetEffectiveHP(CPUState* ctx);
void port_StatusSlot_EvalConditionByHandles(CPUState* ctx);
void port_Card_QueryAbility(CPUState* ctx);
void port_Card_HasPassThroughEffect(CPUState* ctx);
void port_Card_GetLiveState(CPUState* ctx);
void port_BattleCtx_FindCardEntry(CPUState* ctx);
void port_Table_GetFieldOrOne3(CPUState* ctx);
void port_TCAeLayPreDice_ScanPlayerTypes(CPUState* ctx);
void port_TCAeLayPreDice_Render(CPUState* ctx);
void port_TCAeLayTurn_Render(CPUState* ctx);
void port_TCAeLayDiceCharge_UpdateGauge_bat8(CPUState* ctx);
void port_TCAeLayDiceCharge_Render(CPUState* ctx);
void port_TCAeLayPreDiceUnique_Update(CPUState* ctx);
void port_TCAeLayPreDiceUnique_Render(CPUState* ctx);
void port_TObjNpcHeroScientist_Render(CPUState* ctx);
void port_TObjNpcHeroScientist_Update(CPUState* ctx);
void port_TCardAeFrmRenderer_Render(CPUState* ctx);

#define RET3(v) (ctx->gpr[3] = (u32)(v))

/* ---- callees ---- */
static const u32 K_CardHandleIdx    = PSO3_CardHandle_GetPlayerIndex_80230910;   /* card handle -> player index */
static const u32 K_GetRecordById    = PSO3_AbilityCtx_GetRecordById;   /* (this, handle) -> card record or 0 */
static const u32 K_IsEntryLive      = PSO3_AbilityCtx_IsEntryLive;   /* (this, list entry) -> 0 / 1 */
static const u32 K_QueryAbility     = PSO3_Card_QueryAbility_802789D8;   /* (this, handle, type, out, sum, byRank) -> 0 / 1 */
static const u32 K_FindCardEntry    = PSO3_BattleCtx_FindCardEntry;   /* (this, handle) -> list entry or 0 */
static const u32 K_GetLiveState     = PSO3_Card_GetLiveState;   /* (this, handle) -> live-state block or 0 */
static const u32 K_StatusSlot_Copy  = PSO3_StatusSlot_Copy_802480D0;
static const u32 K_EvalCondition    = PSO3_Ability_EvalTargetMode;
static const u32 K_CountEffects     = PSO3_AssistList_Rebuild_802695A4;   /* (effect table, player index) -> count */
static const u32 K_GetEffectKind    = PSO3_AssistList_GetEffectCodeAt_8026925C;   /* (effect table, n) -> kind */
static const u32 K_IsSpecialMover   = PSO3_Object_ProcessGetId_80278CCC;
static const u32 K_Layer_Draw       = PSO3_TCAeFrm_Render_8021DEB0;   /* the common layer render body */
static const u32 K_GetPlayerObj     = PSO3_Battle_GetPlayerObj_801EC080;   /* (slot) -> player object */
static const u32 K_GetLayerOwner    = PSO3_TCFrameItem_Get_20_80201DA0;
static const u32 K_PlayerCheck      = PSO3_Object_GetAt65e0_80214F38;
static const u32 K_Nj_Sin           = PSO3_Nj_Sin_80384780;
static const u32 K_Nj_Cos           = PSO3_Nj_Cos_8038479C;

/* fctiwz: round toward zero with saturation; NaN gives the most negative value */
static u32 fctiwz(double v) {
    if (v != v) return 0x80000000u;
    if (v >= 2147483648.0) return 0x7FFFFFFFu;
    if (v <= -2147483649.0) return 0x80000000u;
    return (u32)(s32)v;
}
static void setf(CPUState* ctx, u32 r, float v) { ctx->fpr[r] = (f64)v; ctx->ps1[r] = (f64)v; }

/* the method at `off` of the vtable that sits at obj+0x18 */
#define VFN18(obj, off) g_u32(ctx, g_u32(ctx, (obj) + 0x18u) + (u32)(off))

/* ---- names for the guest object offsets / values used below ---- */

/* the battle / card-ruler client object ("this" of the card helpers) */
enum {
    CC_PLAYER_TABLE   = 0x1C,   /* u32[4] + player*4: per-player entry (word +8 bit 0x80 = flag checked by the set test) */
    CC_ENTRY_LISTS    = 0x2C,   /* u32[4] + player*4: the card list, 16 entries of 0x10 bytes */
    CC_LIVE_LISTS     = 0x4C,   /* u32[4] + player*4: the live-state blocks, 9 entries of 0x100 bytes */
    CC_FIELD_6C       = 0x6C,   /* -> an object with a signed byte at +0x12B (an override of the card HP) */
    CC_EFFECT_TABLE   = 0x74,   /* -> the effect table handed to the effect count / kind helpers */
    CC_ALIVE_WORDS    = 0x78,   /* u32[4] + player*4: -1 when the player has no live cards */
    CC_VT_HANDLE_SLOT = 0x18,   /* vtable slot: card handle -> player-slot short (-1 = none) */
    CC_VT_SLOT_RECORD = 0x1C    /* vtable slot: slot short -> card record */
};

/* a card-list entry (stride ENTRY_STRIDE) */
enum {
    ENTRY_ID     = 0x0,    /* s16: card handle, -1 = empty */
    ENTRY_STATE  = 0x4,    /* u32: low two bits set = not live */
    ENTRY_VALUE  = 0x8,    /* s16 (in a status slot: the effect value) */
    ENTRY_HP     = 0xE,    /* s8: the entry's own HP when positive */
    ENTRY_STRIDE = 0x10
};

/* a card record from the card database */
enum {
    REC_ID        = 0x00,  /* s16 */
    REC_TYPE      = 0x44,  /* s8: 0/1 = creature kinds, 2 = item */
    REC_SET_COST  = 0x45,  /* s8 */
    REC_HP        = 0x4B,  /* s8 */
    REC_MOVE      = 0x57   /* s8: base move points */
};

/* a live-state block (stride LIVE_STRIDE) holding nine status slots of SLOT_STRIDE bytes */
enum {
    LIVE_HANDLE  = 0x04,   /* s16: the card handle the block belongs to */
    LIVE_SLOTS   = 0x70,   /* the nine status slots */
    LIVE_STRIDE  = 0x100,
    SLOT_TYPE    = 0x00,   /* s8: ability / status type */
    SLOT_VALUE   = 0x08,   /* s16 */
    SLOT_RANK    = 0x0E,   /* s8 */
    SLOT_STRIDE  = 0x10
};

/* ability types (status slot SLOT_TYPE), named by value because the meaning is not known */
#define ABILITY_24 0x24u
#define ABILITY_29 0x29u
#define ABILITY_40 0x40u
#define ABILITY_69 0x69u
#define ABILITY_6A 0x6Au

/* effect kinds returned by the effect-kind helper */
enum {
    EFFECT_HALF_AGAIN = 5,    /* set cost: add half again */
    EFFECT_COST_DOWN  = 13,   /* set cost: minus 1 */
    EFFECT_COST_UP    = 14,   /* set cost: plus 1 */
    EFFECT_PASS_THROUGH = 0x15,
    EFFECT_MOVE_NINE  = 0x1B, /* move points become 9 */
    EFFECT_MOVE_ONE   = 0x35  /* move points are 1 */
};

/* the field object of TFieldOccupancy */
enum {
    FIELDOCC_HEIGHT   = 0x3C,  /* f32 */
    FIELDOCC_HORIZ    = 0x44,  /* f32 */
    FIELDOCC_TARGET   = 0x5C,  /* f32 */
    FIELDOCC_ANGLE_A  = 0x9C,  /* f32 angle (units of 65536 / 360) */
    FIELDOCC_SCALE    = 0xA0,  /* f32 */
    FIELDOCC_ANGLE_B  = 0xA4,  /* f32 angle */
    FIELDOCC_FLAGS    = 0xB4,  /* u32; bit 2 = moving */
    FIELDOCC_ROW      = 0xC4,  /* u32: row of the range table */
    FIELDOCC_COL      = 0xD4,  /* u32: column of the range table */
    FIELDOCC_GRID     = 0xDC,  /* u32[16][16] occupancy grid, row stride 0x40 */
    FIELDOCC_RANGE_LO = 0x1C,  /* f32 in a range table entry */
    FIELDOCC_RANGE_HI = 0x18,  /* f32 in a range table entry */
    FIELDOCC_STEP_VAR  = -0x42E0, /* r13 offset: function-local float step, initialised once */
    FIELDOCC_STEP_INIT = -0x42DC  /* r13 offset: byte flag, 1 once the step is initialised */
};
#define FIELDOCC_RANGE_TABLE G_FIELDOCC_RANGE_TABLE   /* rows of 0x2D0 bytes, entries of 0x48 bytes */
#define FIELDOCC_ROW_STRIDE  0x2D0u
#define FIELDOCC_COL_STRIDE  0x48u
#define F32_ANGLE_UNITS     (-0x3D34)  /* f32 182.0444 = 65536 / 360: Ninja angle units per degree */
#define F32_STEP_SCALE      (-0x3D38)  /* f32 128.0 */
#define F32_HEIGHT_GAIN     (-0x3D30)  /* f32 0.02: height gained per sine unit */
#define F32_HORIZ_STEP_INIT (-0x3D2C)  /* f32 0.05: initial value of the horizontal step */

/* the player block used by the occupancy grid */
enum {
    PBLOCK_BASE     = 0x220,   /* block = player object + slot * 0x175C + 0x220 */
    PBLOCK_X        = 0x49,    /* s8 */
    PBLOCK_Y        = 0x4A,    /* s8 */
    PBLOCK_ENTRIES_PTR = 0x28, /* -> non-null when the entries below are valid */
    PBLOCK_ENTRIES  = 0x244,   /* eight entries of 0x4C bytes */
    PENTRY_HANDLE   = 0x8,     /* s16, -1 = unused */
    PENTRY_X        = 0x19,    /* s8 */
    PENTRY_Y        = 0x1A,    /* s8 */
    PENTRY_STRIDE   = 0x4C,
    PLAYER_STRIDE   = 0x175C,  /* bytes per player record in the player object */
    PLAYER_ENTRY_FLAGS = 0x8,  /* u32 in a CC_PLAYER_TABLE entry */
    PLAYER_ENTRY_SET_FLAG = 0x80,
    CC6C_HP_OVERRIDE = 0x12B   /* s8 in the CC_FIELD_6C object */
};

/* TCAeLay* layer objects */
enum {
    LAYER_STATE     = 0x4C,    /* s32: the animation state */
    LAYER_COLOR     = 0x58,    /* u32 colour word */
    LAYER_FLAG_D8   = 0xD8,    /* u32: set while the effect runs */
    LAYER_OBJ90     = 0x90,    /* -> sub-object */
    LAYER_FLOAT_44  = 0x44,    /* f32 */
    LAYER_FLOAT_60  = 0x60     /* f32 */
};

/* more layer / NPC names */
enum {
    PLAYER_VTABLE      = 0x8,    /* player object: -> vtable */
    PLAYER_VT_KIND     = 0x14,   /* vtable slot: kind of player (1 and 2 are tested) */
    LAYER_STATE_WAIT   = 0x3D,   /* PreDiceUnique state: waiting for the dice */
    LAYER_STATE_6D     = 0x6D,   /* state that switches to 0x69 once the sub-object reports flag 0x100 */
    LAYER_STATE_69     = 0x69,
    LAYER_SUBOBJ_FLAG  = 0x100,
    LAYER_FX_SPRITE_NORMAL = 0x10,
    LAYER_FX_SPRITE_69 = 1,
    NPC_ANIM_OBJ       = 0x3B8,  /* -> animation object stepped by the render */
    NPC_ANIM_STEP      = 0x3BC,  /* f32: the animation float */
    FRM_FLAGS          = 0x54,   /* TCardAeFrmRenderer: top nibble nonzero = draw the sub-layers */
    FRM_OBJ90          = 0x90,
    FRM_SUB_E4         = 0xE4,
    FRM_SUB_E0         = 0xE0,
    FRM_SUB_E8         = 0xE8,
    FRM_SUB_EC         = 0xEC,
    FRM_SUB_F0         = 0xF0,
    F32_NPC_STEP       = -0x32A0, /* f32 3.0: animation advance per update */
    F32_NPC_WRAP       = -0x329C, /* f32 512.0: the animation float wraps at this value */
    F32_GAUGE_PERCENT  = -0x3740, /* f32 40.0: gauge scale */
    F32_UNIQUE_A       = -0x36A8, /* f32 65.0 */
    F32_UNIQUE_B       = -0x36A4  /* f32 305.0 */
};
#define LAYER_COLOR_WHITE_OPAQUE 0xFFFFFFFFu
#define LAYER_COLOR_WHITE_CLEAR  0x00FFFFFFu   /* white, alpha 0 */
#define SE_PREDICE_UNIQUE        0x51473u

/* =====================================================================================
 * 0x8026B6A0  PSO3_TDiceFrameAnim_Render  (8 instructions)
 * Draws the dice frame animation through the common layer render body 0x8021DEB0.
 * ===================================================================================== */
void port_TDiceFrameAnim_Render(CPUState* ctx)
{
    guest_call(ctx, K_Layer_Draw, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x8026B7C0  PSO3_TCardAssistClient_GetEffectiveCardId  (9 instructions)
 * r3 = this, r4 = card handle. Returns 0x8022C7E0(handle).
 * ===================================================================================== */
void port_TCardAssistClient_GetEffectiveCardId(CPUState* ctx)
{
    guest_call(ctx, PSO3_CardRef_ToDeckCardId, ctx->gpr[4]);
}

/* =====================================================================================
 * 0x8026B99C  PSO3_TFieldOccupancy_UpdateHeight  (127 instructions)
 * r3 = field object. Two angle-like floats (+0x9C, +0xA4) and a scale (+0xA0) give a sine-derived integer and a
 * cosine-derived integer (both through the Ninja sin / cos). The sine-derived integer moves the height at +0x3C
 * (a fused multiply-add); the cosine-derived integer steers the horizontal value at +0x44 towards +0x5C: when
 * the target lies outside the range [lo, hi] read from the 0x804EB240 table (entry by +0xC4 / +0xD4) the value
 * moves by a step (a function-local float kept at r13-0x42E0, initialised once to a constant). Finally bit 2
 * of the flags at +0xB4 is set unless both integers are zero (then it is cleared).
 * ===================================================================================== */
void port_TFieldOccupancy_UpdateHeight(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const f32 k_half = g_f32(ctx, CONST_POOL(F32_ANGLE_UNITS)), k_step = g_f32(ctx, CONST_POOL(F32_STEP_SCALE));

    /* sine of the summed angles (in Ninja units) */
    f32 f0 = (f32)(g_f32(ctx, self + FIELDOCC_ANGLE_A) + g_f32(ctx, self + FIELDOCC_ANGLE_B));
    f0 = (f32)(k_half * f0);
    guest_call(ctx, K_Nj_Sin, fctiwz((f64)f0));
    const f32 sinv = (f32)ctx->fpr[1];

    /* scaled by the scale field */
    const f32 f4 = (f32)(k_step * g_f32(ctx, self + FIELDOCC_SCALE));
    f32 f0b = (f32)(g_f32(ctx, self + FIELDOCC_ANGLE_A) + g_f32(ctx, self + FIELDOCC_ANGLE_B));
    const f32 f1s = (f32)(f4 * sinv);
    f0b = (f32)(g_f32(ctx, CONST_POOL(F32_ANGLE_UNITS)) * f0b);
    const u32 r31 = fctiwz((f64)f1s);
    guest_call(ctx, K_Nj_Cos, fctiwz((f64)f0b));
    const f32 cosv = (f32)ctx->fpr[1];

    /* height += gain * sine-derived integer (fused multiply-add) */
    const f32 f2 = (f32)(f64)(s32)r31;                      /* (r31 as a biased double) - magic, rounded to float */
    const f32 k_gain = g_f32(ctx, CONST_POOL(F32_HEIGHT_GAIN));
    const f32 h = g_f32(ctx, self + FIELDOCC_HEIGHT);
    f64 r;
    if (!ppc_fma(ctx, (f64)k_gain, (f64)f2, (f64)h, true, false, false, &r))
        r = (f64)(f32)((f64)k_gain * (f64)f2 + (f64)h);
    g_w32(ctx, self + FIELDOCC_HEIGHT, lf_f32bits((f32)r));

    f32 t = (f32)(k_step * g_f32(ctx, self + FIELDOCC_SCALE));
    t = (f32)(t * cosv);
    const s32 r5 = (s32)fctiwz((f64)t);

    /* the horizontal value moves only when the target lies outside the range of the table entry */
    const u32 row = g_u32(ctx, self + FIELDOCC_ROW), col = g_u32(ctx, self + FIELDOCC_COL);
    const u32 ent = FIELDOCC_RANGE_TABLE + row * FIELDOCC_ROW_STRIDE + col * FIELDOCC_COL_STRIDE;
    const f32 f5 = g_f32(ctx, ent + FIELDOCC_RANGE_LO), f4b = g_f32(ctx, ent + FIELDOCC_RANGE_HI);
    const f32 target = g_f32(ctx, self + FIELDOCC_TARGET);

    bool body;
    if (!(target < f5) || r5 >= 0) {
        if (((f5 < target) || (f5 == target)) && ((target < f4b) || (target == f4b))) body = true;
        else if (!(f4b < target)) body = false;
        else body = !(r5 <= 0);
    } else {
        body = true;                                        /* target below the range and r5 negative */
    }
    if (body) {
        if (g_s8(ctx, SMALL_DATA(FIELDOCC_STEP_INIT)) == 0) {
            g_w32(ctx, SMALL_DATA(FIELDOCC_STEP_VAR), g_u32(ctx, CONST_POOL(F32_HORIZ_STEP_INIT)));
            g_w8(ctx, SMALL_DATA(FIELDOCC_STEP_INIT), 1);
        }
        const f32 step = g_f32(ctx, SMALL_DATA(FIELDOCC_STEP_VAR));
        const f32 mv = (f32)(step * (f32)(f64)r5);
        f32 cur = g_f32(ctx, self + FIELDOCC_HORIZ);
        const f32 lo = (f32)(target - mv), nw = (f32)(cur - mv);
        if (!(lo < f5)) {
            if (!(f4b < lo)) cur = nw;
            else if (!(r5 <= 0)) cur = nw;
        } else if (r5 < 0) {
            cur = nw;
        }
        g_w32(ctx, self + FIELDOCC_HORIZ, lf_f32bits(cur));
    }
    /* bit 2 of the flags: set unless both integers are zero */
    if (r31 == 0 && r5 == 0) g_w32(ctx, self + FIELDOCC_FLAGS, g_u32(ctx, self + FIELDOCC_FLAGS) & ~2u);
    else g_w32(ctx, self + FIELDOCC_FLAGS, g_u32(ctx, self + FIELDOCC_FLAGS) | 2u);
}

/* =====================================================================================
 * 0x8026BC88  PSO3_TFieldOccupancy_BuildOccupancyGrid  (72 instructions)
 * r3 = field object. Zeroes the 16x16 word grid at +0xDC (row stride 0x40) and then, for each of the four
 * players (object from 0x801EC080 that 0x801EF3B0(obj, -1) accepts), marks the cell of the player's card
 * (x at +0x249, y at +0x24A of the block obj + slot * 0x175C + 0x220) with 1 and, if the block has a pointer at
 * +0x248, the cells of its eight entries (stride 0x4C from +0x244; those whose short at +0x8 is not -1) with 2.
 * ===================================================================================== */
void port_TFieldOccupancy_BuildOccupancyGrid(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    for (u32 i = 0; i < 0x100; i++) g_w32(ctx, self + FIELDOCC_GRID + i * 4, 0);
    for (s32 slot = 0; slot < 4; slot++) {
        const u32 obj = guest_call(ctx, K_GetPlayerObj, (u32)slot);
        if (obj == 0) continue;
        if (guest_call(ctx, PSO3_Object_GetByIndex5c_801EF3B0, obj, 0xFFFFFFFFu) == 0xFFFFFFFFu) continue;
        u32 blk = obj + (u32)slot * PLAYER_STRIDE + PBLOCK_BASE;
        const s32 y = g_s8(ctx, blk + PBLOCK_Y), x = g_s8(ctx, blk + PBLOCK_X);
        g_w32(ctx, self + (u32)(y * 64 + x * 4 + FIELDOCC_GRID), 1);
        if (g_u32(ctx, blk + PBLOCK_ENTRIES_PTR) == 0) continue;
        u32 e = blk + PBLOCK_ENTRIES;
        for (int k = 0; k < 8; k++, e += PENTRY_STRIDE) {
            if (g_s16(ctx, e + PENTRY_HANDLE) == -1) continue;
            const s32 ey = g_s8(ctx, e + PENTRY_Y), ex = g_s8(ctx, e + PENTRY_X);
            g_w32(ctx, self + (u32)(ey * 64 + ex * 4 + FIELDOCC_GRID), 2);
        }
    }
}

/* =====================================================================================
 * 0x80272A60  PSO3_TCardRulerClient_GetCardRecord  (9 instructions)
 * r4 = card handle; returns 0x8022C7C0(handle).
 * ===================================================================================== */
void port_TCardRulerClient_GetCardRecord(CPUState* ctx)
{
    guest_call(ctx, PSO3_CardTable_GetRecordById_Thunk_8022C7C0, ctx->gpr[4]);
}

/* =====================================================================================
 * 0x80272A84  PSO3_TCardRulerClient_GetEffectiveCardId  (9 instructions)
 * r4 = card handle; returns 0x8022C7E0(handle).
 * ===================================================================================== */
void port_TCardRulerClient_GetEffectiveCardId(CPUState* ctx)
{
    guest_call(ctx, PSO3_CardRef_ToDeckCardId, ctx->gpr[4]);
}

/* =====================================================================================
 * 0x80272EE8  PSO3_Card_CheckId29f  (17 instructions)
 * r3 = this. Calls this->vtable[0x18](this) and returns 2 if the short result is 0x29E, else 0.
 * ===================================================================================== */
void port_Card_CheckId29f(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 r = guest_call(ctx, VFN18(self, CC_VT_HANDLE_SLOT), self);
    RET3(((s32)(s16)r == 0x29E) ? 2u : 0u);
}

/* =====================================================================================
 * 0x8027350C  PSO3_Pathfind_StepCost  (37 instructions)
 * r4 = a card/unit record (or 0), r5 = the running cost, r6 = an addend. With no record the cost is r5 unchanged.
 * Otherwise the nine 0x10-byte entries from +0x70 are walked: kind 0x12 resets the cost to 0, kind 0x15 adds 1,
 * kind 0x28 multiplies by the short at entry+8. The addend is added and the result clamped to 0..99.
 * ===================================================================================== */
void port_Pathfind_StepCost(CPUState* ctx)
{
    const u32 rec = ctx->gpr[4];
    s32 cost = (s32)ctx->gpr[5];
    if (rec == 0) { RET3(cost); return; }
    for (u32 i = 0; i < 9; i++) {
        const u32 e = rec + LIVE_SLOTS + i * SLOT_STRIDE;
        const s32 kind = g_s8(ctx, e + SLOT_TYPE);
        if (kind == 0x12) cost = 0;
        else if (kind == 0x15) cost += 1;
        else if (kind == 0x28) cost = (s32)((u32)cost * (u32)g_s16(ctx, e + SLOT_VALUE));
    }
    cost = (s32)((u32)cost + ctx->gpr[6]);
    if (cost > 0x63) cost = 0x63;
    if (cost < 0) cost = 0;
    RET3(cost);
}

/* =====================================================================================
 * 0x802743C8  PSO3_Card_ComputeSetCost  (138 instructions)
 * r3 = this, r4 = a card short, r5 = a card handle. Fails (-0x7D) unless the handle has a record and the short
 * equals the handle's player index. The cost starts at the record's signed byte +0x45; it becomes 0 when the
 * player's own list entry carries ability 0x69, or when any live entry of the four lists (and their entries 7..14)
 * carries ability 0x29 whose value (short at +8 of the 16-byte result) equals the record's id. Then each effect
 * of the card (0x802695A4 / 0x8026925C over this+0x74) adjusts it: kind 5 adds half again, kind 13 subtracts 1
 * (not below 0), kind 14 adds 1. Frame 0x40 (the ability result at sp+8).
 * ===================================================================================== */
void port_Card_ComputeSetCost(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], card = ctx->gpr[4], handle = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 out = sp + 8;

    /* the card must have a record and the short must equal the handle's player index */
    const u32 rec = guest_call(ctx, K_GetRecordById, self, handle);
    if (rec == 0) { port_frame_leave(ctx, 0x40); RET3((u32)-0x7D); return; }
    const u32 pidx = guest_call(ctx, K_CardHandleIdx, handle);
    const s32 sh = (s16)card;
    if (sh == -1 || sh != (s16)pidx) { port_frame_leave(ctx, 0x40); RET3((u32)-0x7D); return; }

    s32 cost = g_s8(ctx, rec + REC_SET_COST);
    const u32 own = g_u32(ctx, self + (u32)(sh * 4) + CC_ENTRY_LISTS);
    if (own != 0 && guest_call(ctx, K_IsEntryLive, self, own) != 0) {
        if (guest_call(ctx, K_QueryAbility, self, (u32)g_s16(ctx, own), ABILITY_69, 0u, 0u, 0u) != 0) cost = 0;
    }
    /* ability 0x29 anywhere on the four lists naming this record's id makes the card free */
    const s32 recid = (s16)g_u32(ctx, rec);
    for (u32 pl = 0; pl < 4; pl++) {
        const u32 list = g_u32(ctx, self + CC_ENTRY_LISTS + pl * 4);
        if (list == 0) continue;
        if (guest_call(ctx, K_IsEntryLive, self, list) != 0) {
            if (guest_call(ctx, K_QueryAbility, self, (u32)g_s16(ctx, list), ABILITY_29, out, 0u, 0u) != 0 &&
                g_s16(ctx, sp + 0x10) == recid) cost = 0;
        }
        for (u32 k = 7; k < 15; k++) {
            const u32 e = list + k * ENTRY_STRIDE;
            if (guest_call(ctx, K_IsEntryLive, self, e) != 0) {
                if (guest_call(ctx, K_QueryAbility, self, (u32)g_s16(ctx, e), ABILITY_29, out, 0u, 0u) != 0 &&
                    g_s16(ctx, sp + 0x10) == recid) cost = 0;
            }
        }
    }
    /* the card's effects adjust the cost */
    const s32 n = (s32)guest_call(ctx, K_CountEffects, g_u32(ctx, self + CC_EFFECT_TABLE), card);
    for (s32 i = 0; i < n; i++) {
        const s32 kind = (s32)guest_call(ctx, K_GetEffectKind, g_u32(ctx, self + CC_EFFECT_TABLE), (u32)i);
        if (kind == EFFECT_HALF_AGAIN) cost = cost + (cost / 2);            /* srawi 1 + addze == truncating division by 2 */
        else if (kind == EFFECT_COST_DOWN) { cost = cost - 1; if (cost < 0) cost = 0; }
        else if (kind == EFFECT_COST_UP) cost += 1;
    }
    port_frame_leave(ctx, 0x40);
    RET3(cost);
}

/* =====================================================================================
 * 0x802745F0  PSO3_CardHandle_GetPlayerIndex_Thunk  (43 instructions)
 * r3 = this, r4 = a card short, r5 = a card handle. 0 unless the short is the handle's player index. Then 0 if
 * the player's entry (this+0x1C table) has flag 0x80 in word +8; otherwise 1 when the handle appears among the
 * shorts of entries 1..6 (stride 0x10) of the player's list (this+0x2C table), else 0.
 * ===================================================================================== */
void port_CardHandle_GetPlayerIndex_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], card = ctx->gpr[4], handle = ctx->gpr[5];
    const u32 pidx = guest_call(ctx, K_CardHandleIdx, handle);
    const s32 sh = (s16)card;
    if (sh == -1 || sh != (s16)pidx) { RET3(0); return; }
    const u32 ent = g_u32(ctx, self + (u32)(sh * 4) + CC_PLAYER_TABLE);
    if (g_u32(ctx, ent + PLAYER_ENTRY_FLAGS) & PLAYER_ENTRY_SET_FLAG) { RET3(0); return; }
    const u32 list = g_u32(ctx, self + (u32)(sh * 4) + CC_ENTRY_LISTS);
    for (u32 k = 1; k <= 6; k++) {
        if ((s16)handle == g_s16(ctx, list + k * ENTRY_STRIDE)) { RET3(1); return; }
    }
    RET3(0);
}

/* =====================================================================================
 * 0x8027469C  PSO3_Card_GetMovePoints  (88 instructions)
 * r3 = this, r4 = card handle. 0 when the vtable slot 0x18 says "none" (-1) or there is no record. Move points
 * start at the record's signed byte +0x57; ability 0x6A (by rank) adds its value, ability 0x40 replaces it; not
 * below 0. Walking the card's effects: kind 0x35 returns 1 at once, kind 0x1B makes the result 9. Otherwise the
 * points are capped at 9. Frame 0x30 (the ability result at sp+8).
 * ===================================================================================== */
void port_Card_GetMovePoints(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 out = sp + 8;

    const u32 slot = guest_call(ctx, VFN18(self, CC_VT_HANDLE_SLOT), self, handle);
    const u32 pidx = guest_call(ctx, K_CardHandleIdx, handle);
    if ((s16)slot == -1) { port_frame_leave(ctx, 0x30); RET3(0); return; }
    const u32 rec = guest_call(ctx, K_GetRecordById, self, handle);
    if (rec == 0) { port_frame_leave(ctx, 0x30); RET3(0); return; }
    s32 pts = g_s8(ctx, rec + REC_MOVE);
    if (guest_call(ctx, K_QueryAbility, self, handle, ABILITY_6A, out, 0u, 1u) != 0) pts = (s32)((u32)pts + (u32)g_s16(ctx, sp + 0x10));
    if (guest_call(ctx, K_QueryAbility, self, handle, ABILITY_40, out, 0u, 1u) != 0) pts = g_s16(ctx, sp + 0x10);
    if (pts < 0) pts = 0;
    const s32 n = (s32)guest_call(ctx, K_CountEffects, g_u32(ctx, self + CC_EFFECT_TABLE), pidx);
    bool nine = false;
    for (s32 i = 0; i < n; i++) {
        const s32 kind = (s32)guest_call(ctx, K_GetEffectKind, g_u32(ctx, self + CC_EFFECT_TABLE), (u32)i);
        if (kind == EFFECT_MOVE_ONE) { port_frame_leave(ctx, 0x30); RET3(1); return; }
        if (kind == EFFECT_MOVE_NINE) nine = true;
    }
    port_frame_leave(ctx, 0x30);
    if (nine) { RET3(9); return; }
    if (pts > 9) pts = 9;
    RET3(pts);
}

/* =====================================================================================
 * 0x802755E0  PSO3_AbilityCtx_GetRecordById  (25 instructions)
 * r3 = this, r4 = card handle. Asks this->vtable[0x18](this, handle) for the card's short; -1 gives 0, anything
 * else is passed to this->vtable[0x1C](this, result), whose result is the card record.
 * ===================================================================================== */
void port_AbilityCtx_GetRecordById(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const u32 r = guest_call(ctx, VFN18(self, CC_VT_HANDLE_SLOT), self, handle);
    if ((s16)r == -1) { RET3(0); return; }
    guest_call(ctx, VFN18(self, CC_VT_SLOT_RECORD), self, r);
}

/* =====================================================================================
 * 0x80277558  PSO3_AbilityCtx_IsEntryLive  (32 instructions)
 * r3 = this, r4 = a card-list entry. 0 when the low two bits of word +4 are set or the short at +0 is -1;
 * otherwise 1 when the entry's player index (0x80230910, 0..3) has a word other than -1 at this+0x78+index*4.
 * ===================================================================================== */
void port_AbilityCtx_IsEntryLive(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], e = ctx->gpr[4];
    if ((g_u32(ctx, e + ENTRY_STATE) & 3u) != 0) { RET3(0); return; }
    const s32 id = g_s16(ctx, e + ENTRY_ID);
    if (id == -1) { RET3(0); return; }
    const s32 pidx = (s16)guest_call(ctx, K_CardHandleIdx, (u32)id);
    if (pidx < 0 || pidx >= 4) { RET3(0); return; }
    RET3(g_u32(ctx, self + CC_ALIVE_WORDS + (u32)pidx * 4) == 0xFFFFFFFFu ? 0u : 1u);
}

/* =====================================================================================
 * 0x802780A8  PSO3_AbilityCtx_GetEffectiveHP  (47 instructions)
 * r3 = this, r4 = card handle. The list entry's signed byte +0xE when positive wins. Otherwise with no record 0;
 * for a record whose type byte (+0x44) is 0 or 1, if the signed byte at (this+0x6C)+0x12B is positive and
 * 0x80278CCC(this, handle) is 0, that byte is returned; else the record's signed byte +0x4B.
 * ===================================================================================== */
void port_AbilityCtx_GetEffectiveHP(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const u32 e = guest_call(ctx, K_FindCardEntry, self, handle);
    if (e != 0) {
        const s32 v = g_s8(ctx, e + ENTRY_HP);
        if (v > 0) { RET3(v); return; }
    }
    const u32 rec = guest_call(ctx, K_GetRecordById, self, handle);
    if (rec == 0) { RET3(0); return; }
    const s32 t = g_s8(ctx, rec + REC_TYPE);
    if (t == 0 || t == 1) {
        if (g_s8(ctx, g_u32(ctx, self + CC_FIELD_6C) + CC6C_HP_OVERRIDE) > 0) {
            if (guest_call(ctx, K_IsSpecialMover, self, handle) == 0) {
                RET3(g_s8(ctx, g_u32(ctx, self + CC_FIELD_6C) + CC6C_HP_OVERRIDE));
                return;
            }
        }
    }
    RET3(g_s8(ctx, rec + REC_HP));
}

/* =====================================================================================
 * 0x802788F0  PSO3_StatusSlot_EvalConditionByHandles  (58 instructions)
 * r3 = this, r4 / r5 / r6 = card handles, r7 = a value, r8 = a number. Maps the three handles to player indexes
 * (0x80230910 for r4, r5) and slot shorts (vtable slot 0x18 for r4, r5, r6), clamps r8 at 0 from below and calls
 * 0x80278464(this, idx4, slot4, idx5, slot5, slot6, r7, 0) with the clamped r8 as the 9th (stack) argument.
 * Frame 0x30.
 * ===================================================================================== */
void port_StatusSlot_EvalConditionByHandles(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5], c = ctx->gpr[6], v7 = ctx->gpr[7];
    s32 v8 = (s32)ctx->gpr[8];
    const u32 sp = port_frame_enter(ctx, 0x30);

    const u32 ia = guest_call(ctx, K_CardHandleIdx, a);
    const u32 ib = guest_call(ctx, K_CardHandleIdx, b);
    const u32 sa = guest_call(ctx, VFN18(self, CC_VT_HANDLE_SLOT), self, a);
    const u32 sb = guest_call(ctx, VFN18(self, CC_VT_HANDLE_SLOT), self, b);
    const u32 sc = guest_call(ctx, VFN18(self, CC_VT_HANDLE_SLOT), self, c);
    if (v8 < 0) v8 = 0;
    g_w32(ctx, sp + 8, (u32)v8);
    const u32 r = guest_call(ctx, K_EvalCondition, self, ia, sa, ib, sb, sc, v7, 0u);
    port_frame_leave(ctx, 0x30);
    RET3(r);
}

/* =====================================================================================
 * 0x802789D8  PSO3_Card_QueryAbility  (70 instructions)
 * r3 = this, r4 = card handle, r5 = ability type, r6 = optional out slot copy, r7 = optional running sum (word),
 * r8 = pick by value (nonzero) or by rank. Looks at the nine 0x10-byte status slots from (live state)+0x70: those
 * whose signed type byte equals r5. With r8 set the one with the greatest short at +8 is kept (the first on ties),
 * otherwise the one with the greatest signed byte at +0xE. Every match adds its short +8 to *r7 when r7 is given.
 * If a slot was kept it is copied to r6 (0x802480D0) when r6 is given and 1 is returned; else 0.
 * ===================================================================================== */
void port_Card_QueryAbility(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4], type = ctx->gpr[5];
    const u32 out = ctx->gpr[6], sum = ctx->gpr[7], by_value = ctx->gpr[8];
    const u32 st = guest_call(ctx, K_GetLiveState, self, handle);
    if (st == 0) { RET3(0); return; }
    s32 best_val = 0, best_rank = 9, best = -1;
    for (s32 i = 0; i < 9; i++) {
        const u32 p = st + (u32)i * SLOT_STRIDE;
        if (g_s8(ctx, p + LIVE_SLOTS + SLOT_TYPE) != (s32)type) continue;
        if (by_value != 0) {
            if (best < 0 || g_s16(ctx, p + LIVE_SLOTS + SLOT_VALUE) > best_val) { best_val = g_s16(ctx, p + LIVE_SLOTS + SLOT_VALUE); best = i; }
        } else {
            if (best < 0 || g_s8(ctx, p + LIVE_SLOTS + SLOT_RANK) > best_rank) { best_rank = g_s8(ctx, p + LIVE_SLOTS + SLOT_RANK); best = i; }
        }
        if (sum != 0) g_w32(ctx, sum, g_u32(ctx, sum) + (u32)g_s16(ctx, p + LIVE_SLOTS + SLOT_VALUE));
    }
    if (best < 0) { RET3(0); return; }
    if (out != 0) guest_call(ctx, K_StatusSlot_Copy, out, st + (u32)best * SLOT_STRIDE + LIVE_SLOTS);
    RET3(1);
}

/* =====================================================================================
 * 0x80278B78  PSO3_Card_HasPassThroughEffect  (76 instructions)
 * r3 = this, r4 = card handle. 0 without a live list entry. Returns 1 when the card's effect list (0x802695A4 /
 * 0x8026925C) has kind 0x15, or when ability 0x24 is found on the card, or - for a record of type 2 - on the
 * card at the player's own list head. Otherwise 0.
 * ===================================================================================== */
void port_Card_HasPassThroughEffect(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const u32 e = guest_call(ctx, K_FindCardEntry, self, handle);
    if (e == 0 || guest_call(ctx, K_IsEntryLive, self, e) == 0) { RET3(0); return; }
    const u32 pidx = guest_call(ctx, K_CardHandleIdx, handle);
    const s32 n = (s32)guest_call(ctx, K_CountEffects, g_u32(ctx, self + CC_EFFECT_TABLE), pidx);
    for (s32 i = 0; i < n; i++) {
        if (guest_call(ctx, K_GetEffectKind, g_u32(ctx, self + CC_EFFECT_TABLE), (u32)i) == EFFECT_PASS_THROUGH) { RET3(1); return; }
    }
    if (guest_call(ctx, K_QueryAbility, self, handle, ABILITY_24, 0u, 0u, 0u) != 0) { RET3(1); return; }
    const u32 rec = guest_call(ctx, K_GetRecordById, self, handle);
    if (rec != 0 && g_u8(ctx, rec + REC_TYPE) == 2 && (s16)pidx != -1) {
        const u32 head = g_u32(ctx, self + (u32)((s32)(s16)pidx * 4) + CC_ENTRY_LISTS);
        if (head != 0) guest_call(ctx, K_QueryAbility, self, (u32)g_s16(ctx, head), ABILITY_24, 0u, 0u, 0u);
    }
    RET3(0);
}

/* =====================================================================================
 * 0x8027912C  PSO3_Card_GetLiveState  (33 instructions)
 * r3 = this, r4 = card handle. Finds the handle's player index; with none (-1) returns 0. Otherwise searches the
 * nine 0x100-byte live-state blocks at (this + index*4 + 0x4C) for the one whose short at +4 equals the handle
 * and returns its address, or 0.
 * ===================================================================================== */
void port_Card_GetLiveState(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const s32 pidx = (s16)guest_call(ctx, K_CardHandleIdx, handle);
    if (pidx == -1) { RET3(0); return; }
    const u32 base = g_u32(ctx, self + (u32)(pidx * 4) + CC_LIVE_LISTS);
    for (u32 i = 0; i < 9; i++) {
        if ((s16)handle == g_s16(ctx, base + i * LIVE_STRIDE + LIVE_HANDLE)) { RET3(base + i * LIVE_STRIDE); return; }
    }
    RET3(0);
}

/* =====================================================================================
 * 0x802791B0  PSO3_BattleCtx_FindCardEntry  (33 instructions)
 * r3 = this, r4 = card handle. Same as the live-state search but over the sixteen 0x10-byte list entries at
 * (this + index*4 + 0x2C), matching the short at +0; returns the entry address or 0.
 * ===================================================================================== */
void port_BattleCtx_FindCardEntry(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], handle = ctx->gpr[4];
    const s32 pidx = (s16)guest_call(ctx, K_CardHandleIdx, handle);
    if (pidx == -1) { RET3(0); return; }
    const u32 base = g_u32(ctx, self + (u32)(pidx * 4) + CC_ENTRY_LISTS);
    for (u32 i = 0; i < 16; i++) {
        if ((s16)handle == g_s16(ctx, base + i * ENTRY_STRIDE)) { RET3(base + i * ENTRY_STRIDE); return; }
    }
    RET3(0);
}

/* =====================================================================================
 * 0x8028FDF4  PSO3_Table_GetFieldOrOne3  (19 instructions)
 * r3 = an index. 1 when 0x8029075C(index) is positive, else the word at 0x804F2510 + index*4.
 * ===================================================================================== */
void port_Table_GetFieldOrOne3(CPUState* ctx)
{
    const u32 idx = ctx->gpr[3];
    if ((s32)guest_call(ctx, PSO3_Global_Get419c, idx) > 0) { RET3(1); return; }
    RET3(g_u32(ctx, G_CCENTRY_CELL_TABLE + idx * 4));
}

/* =====================================================================================
 * 0x802AB6C8  PSO3_TCAeLayPreDice_ScanPlayerTypes  (48 instructions)
 * r3 = layer, r4 / r5 / r6 = out words. Over player slots 0..3 it fetches the player object (0x801EC080) and asks
 * its vtable (at +8, slot 0x14) for a kind: kind 1 sets *r4 = 1 and, if 0x80214F38(layer owner, slot) is 0, sets
 * *r6 = 1; a second query returning 2 sets *r5 = 1. The three flags are stored at the end.
 * ===================================================================================== */
void port_TCAeLayPreDice_ScanPlayerTypes(CPUState* ctx)
{
    const u32 layer = ctx->gpr[3], o4 = ctx->gpr[4], o5 = ctx->gpr[5], o6 = ctx->gpr[6];
    u32 f31 = 0, f30 = 0, f29 = 0;
    for (u32 slot = 0; slot < 4; slot++) {
        const u32 obj = guest_call(ctx, K_GetPlayerObj, slot);
        if (guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + PLAYER_VTABLE) + PLAYER_VT_KIND), obj) == 1) {
            f31 = 1;
            const u32 owner = guest_call(ctx, K_GetLayerOwner, layer);
            if (guest_call(ctx, K_PlayerCheck, owner, slot) == 0) f29 = 1;
        }
        if (guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + PLAYER_VTABLE) + PLAYER_VT_KIND), obj) == 2) f30 = 1;
    }
    g_w32(ctx, o4, f31);
    g_w32(ctx, o5, f30);
    g_w32(ctx, o6, f29);
}

/* =====================================================================================
 * 0x802AB788  PSO3_TCAeLayPreDice_Render  (8 instructions)  - draws through 0x8021DEB0.
 * ===================================================================================== */
void port_TCAeLayPreDice_Render(CPUState* ctx)
{
    guest_call(ctx, K_Layer_Draw, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x802B5D58  PSO3_TCAeLayTurn_Render  (8 instructions)  - draws through 0x8021DEB0.
 * ===================================================================================== */
void port_TCAeLayTurn_Render(CPUState* ctx)
{
    guest_call(ctx, K_Layer_Draw, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x802BCA4C  PSO3_TCAeLayDiceCharge_UpdateGauge  (129 instructions)
 * r3 = layer, r4 = side (player team 0/1), r5 = gauge value (negative = compute it), r6 = a number (negative =
 * the byte at 0x804D6F40+0x10+side). A negative gauge is the percentage of the side's counter (word at
 * 0x804D6F40 + side*4 + 8) inside a cycle of size_k*12 (size_0 = byte 0x114 of 0x804D7068, size_1 = byte 0x110
 * minus it), scaled by the constant at r2-0x3740 and truncated. The layer then gets 0x80224BD0(layer, 0x72, 0x1C,
 * r6, 0) and 0x80224A78(layer, 0x2C, 0xE, gauge / constant). Finally it collects up to two players whose
 * 0x8022B9A8 team equals the side (0x804D6C30 table) and sets 0x8024EFF0 values 0x26 / 0x2B on them (picking by
 * count). Frame 0x60: the cycle sizes at sp+8/+0xC and the player list at sp+0x10 live in the guest stack.
 * ===================================================================================== */
void port_TCAeLayDiceCharge_UpdateGauge_bat8(CPUState* ctx)
{
    const u32 layer = ctx->gpr[3], side = ctx->gpr[4];
    s32 gauge = (s32)ctx->gpr[5];
    s32 num = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x60);

    const f32 k = g_f32(ctx, CONST_POOL(F32_GAUGE_PERCENT));
    if (gauge < 0) {
        const s32 a = g_s8(ctx, G_LIVE_TCARD_DEMO_RECORD + 0x114), b = g_s8(ctx, G_LIVE_TCARD_DEMO_RECORD + 0x110);
        g_w32(ctx, sp + 8, (u32)a);
        g_w32(ctx, sp + 0xC, (u32)(b - a));
        const s32 cnt = (s32)g_u32(ctx, G_GAME_TURN_SE_MODE + side * 4 + 8);
        const s32 d = (s32)(g_u32(ctx, sp + 8 + side * 4) * 12u);
        const s32 q = port_div(cnt, d);
        const s32 rem = (s32)((u32)cnt - (u32)q * (u32)d);
        const f32 fd = (f32)(f64)d, fr = (f32)(f64)rem;
        f32 f1 = (f32)(fr / fd);
        f1 = (f32)(f1 * k);
        gauge = (s32)fctiwz((f64)f1);
    }
    if (num < 0) num = g_s8(ctx, G_GAME_TURN_SE_MODE + side + 0x10);
    guest_call(ctx, PSO3_CardDraw_RegisterSlotC, layer, 0x72u, 0x1Cu, (u32)num, 0u);
    {
        f32 f1 = (f32)(f64)gauge;
        f1 = (f32)(f1 / k);
        setf(ctx, 1, f1);
        guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk15_80224A78, layer, 0x2Cu, 0xEu);
    }
    s32 count = 0;
    for (u32 i = 0; i < 4; i++) {
        const u32 p = g_u32(ctx, G_PLAYER_TABLE + i * 4);
        if (p == 0) continue;
        if (side == guest_call(ctx, PSO3_TCardRuler_Get24, p)) {
            g_w32(ctx, sp + 0x10 + (u32)count * 4, i);
            count++;
        }
    }
    if (count > 2) count = 2;
    s32 idx = 2 - port_div(2, count) * count;
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layer, 0x26u, g_u32(ctx, sp + 0x10 + (u32)idx * 4) + 0x18);
    idx = 1 - port_div(1, count) * count;
    guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, layer, 0x2Bu, g_u32(ctx, sp + 0x10 + (u32)idx * 4) + 0x14);
    port_frame_leave(ctx, 0x60);
}

/* =====================================================================================
 * 0x802BD20C  PSO3_TCAeLayDiceCharge_Render  (8 instructions)  - draws through 0x8021DEB0.
 * ===================================================================================== */
void port_TCAeLayDiceCharge_Render(CPUState* ctx)
{
    guest_call(ctx, K_Layer_Draw, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x802BFEC8  PSO3_TCAeLayPreDiceUnique_Update  (143 instructions)
 * r3 = layer. Runs the base update 0x8021DAD0, then scans the four players (object exists and 0x801EB9E4(slot)
 * is nonzero) as ScanPlayerTypes does: any kind-1 player (a), a kind-1 whose 0x80214F38 check fails (b), any
 * kind-2 (c). The layer's colour word (+0x58) becomes -1 or 0x00FFFFFF and the flag word +0xD8 follows from
 * the current state (+0x4C): in state 0x3D with (a, !c, !b) the layer starts its effect (sound 0x51473 the first
 * time) and takes the float constant at r2-0x36A8 / -0x36A4 (by byte 0x804D6F40+3) in +0x44 / +0x60. The colour
 * is forced to 0x00FFFFFF when 0x8021CB48 is nonzero or 0x8021C7F0 is zero. A state 0x6D layer whose object at
 * +0x90 reports flag 0x100 (0x8024F2EC) switches to state 0x69. A new state >= 0 is stored and handed to
 * 0x8021DFF4 (1 for 0x69, else 0x10).
 * ===================================================================================== */
void port_TCAeLayPreDiceUnique_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCAeFrm_Update_8021DAD0, self);
    u32 a = 0, c = 0, b = 0;
    for (u32 slot = 0; slot < 4; slot++) {
        const u32 obj = guest_call(ctx, K_GetPlayerObj, slot);
        if (obj == 0) continue;
        if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, slot) == 0) continue;
        if (guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + PLAYER_VTABLE) + PLAYER_VT_KIND), obj) == 1) {
            const u32 owner = guest_call(ctx, K_GetLayerOwner, self);
            if (guest_call(ctx, K_PlayerCheck, owner, slot) == 0) b = 1;
            a = 1;
        }
        if (guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + PLAYER_VTABLE) + PLAYER_VT_KIND), obj) == 2) c = 1;
    }
    s32 next = -1;
    s32 cur = g_s32(ctx, self + LAYER_STATE);
    if (cur != LAYER_STATE_WAIT) {
        g_w32(ctx, self + LAYER_COLOR, (a != 0 && c == 0) ? LAYER_COLOR_WHITE_OPAQUE : LAYER_COLOR_WHITE_CLEAR);
        g_w32(ctx, self + LAYER_FLAG_D8, 0);
    } else if (a != 0 && c == 0 && b == 0) {
        if (g_u32(ctx, self + LAYER_FLAG_D8) == 0) guest_call(ctx, PSO3_SE_Play_80130608, SE_PREDICE_UNIQUE, 0u, 0u, 0u);
        g_w32(ctx, self + LAYER_FLAG_D8, 1);
        const u32 fbits = g_u32(ctx, CONST_POOL(g_s8(ctx, G_GAME_TURN_SE_MODE + 3) == 0 ? F32_UNIQUE_A : F32_UNIQUE_B));
        g_w32(ctx, self + LAYER_FLOAT_44, fbits);
        g_w32(ctx, self + LAYER_FLOAT_60, fbits);
        g_w32(ctx, self + LAYER_COLOR, LAYER_COLOR_WHITE_OPAQUE);
    } else {
        g_w32(ctx, self + LAYER_COLOR, LAYER_COLOR_WHITE_CLEAR);
        g_w32(ctx, self + LAYER_FLAG_D8, 0);
    }
    {
        const u32 o1 = guest_call(ctx, K_GetLayerOwner, self);
        if (guest_call(ctx, PSO3_TCFigure_IsAnimPlaying_8021CB48, o1) != 0) {
            g_w32(ctx, self + LAYER_COLOR, LAYER_COLOR_WHITE_CLEAR);
        } else {
            const u32 o2 = guest_call(ctx, K_GetLayerOwner, self);
            if (guest_call(ctx, PSO3_Battle_AllPlayersHaveNoSCPos_8021C7F0, o2) == 0) g_w32(ctx, self + LAYER_COLOR, LAYER_COLOR_WHITE_CLEAR);
        }
    }
    if (g_s32(ctx, self + LAYER_STATE) == LAYER_STATE_6D) {
        const u32 obj = g_u32(ctx, self + LAYER_OBJ90);
        if (obj != 0) {
            if (guest_call(ctx, PSO3_Ae_Get4_8024F2EC, obj) & LAYER_SUBOBJ_FLAG) next = LAYER_STATE_69;
        }
    }
    if (g_s32(ctx, self + LAYER_STATE) != next && next >= 0) {
        g_w32(ctx, self + LAYER_STATE, (u32)next);
        guest_call(ctx, PSO3_TCAeFrm_RebuildSprite_8021DFF4, self, next == LAYER_STATE_69 ? 1u : 0x10u);
    }
}

/* =====================================================================================
 * 0x802C0104  PSO3_TCAeLayPreDiceUnique_Render  (8 instructions)  - draws through 0x8021DEB0.
 * ===================================================================================== */
void port_TCAeLayPreDiceUnique_Render(CPUState* ctx)
{
    guest_call(ctx, K_Layer_Draw, ctx->gpr[3]);
}

/* the NPC's animation step: 0x801498B0(object->+4->+4, 0, step, 1) with the float at +0x3BC truncated */
static void hero_scientist_step(CPUState* ctx, u32 self, bool negate)
{
    const u32 p = g_u32(ctx, self + NPC_ANIM_OBJ);
    if (p == 0) return;
    f32 f = g_f32(ctx, self + NPC_ANIM_STEP);
    if (negate) f = -f;
    const u32 inner = g_u32(ctx, g_u32(ctx, p + 4) + 4);
    guest_call(ctx, PSO3_Ui2D_ShiftGroupVertices, inner, 0u, fctiwz((f64)f), 1u);
}

/* =====================================================================================
 * 0x802E0A9C  PSO3_TObjNpcHeroScientist_Render  (37 instructions)
 * r3 = NPC. If the animation object at +0x3B8 exists it is stepped forward by the float at +0x3BC (truncated),
 * then the base render 0x800A6960 runs, then the animation is stepped by the negated float: the NPC's model is
 * advanced to the current pose for the base draw and put back after it.
 * ===================================================================================== */
void port_TObjNpcHeroScientist_Render(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    hero_scientist_step(ctx, self, false);
    guest_call(ctx, PSO3_TObjNpcBase_Render, self);
    hero_scientist_step(ctx, self, true);
}

/* =====================================================================================
 * 0x802E0B30  PSO3_TObjNpcHeroScientist_Update  (22 instructions)
 * r3 = NPC. Runs the base update 0x800A6A3C, adds the step at r2-0x32A0 to the animation float +0x3BC and wraps
 * it down by the constant at r2-0x329C once it reaches it.
 * ===================================================================================== */
void port_TObjNpcHeroScientist_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TObjNpcBase_Update, self);
    const f32 f1 = (f32)(g_f32(ctx, self + NPC_ANIM_STEP) + g_f32(ctx, CONST_POOL(F32_NPC_STEP)));
    g_w32(ctx, self + NPC_ANIM_STEP, lf_f32bits(f1));
    const f32 lim = g_f32(ctx, CONST_POOL(F32_NPC_WRAP));
    const f32 cur = g_f32(ctx, self + NPC_ANIM_STEP);
    if (cur >= lim) g_w32(ctx, self + NPC_ANIM_STEP, lf_f32bits((f32)(cur - lim)));
}

/* =====================================================================================
 * 0x8030CCB8  PSO3_TCardAeFrmRenderer_Render  (39 instructions)
 * r3 = renderer. Runs the common layer render body 0x8021DEB0, then when the object at +0x90 exists and the top
 * nibble of the flags at +0x54 is nonzero it draws the sub-layers with 0x80226B48: the one at +0xE4 (else +0xEC),
 * the one at +0xE0 (else +0xE8) and the one at +0xF0, each when present.
 * ===================================================================================== */
void port_TCardAeFrmRenderer_Render(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_Layer_Draw, self);
    if (g_u32(ctx, self + FRM_OBJ90) == 0) return;
    if ((g_u32(ctx, self + FRM_FLAGS) & 0xF0000000u) == 0) return;
    u32 p = g_u32(ctx, self + FRM_SUB_E4);
    if (p != 0) guest_call(ctx, PSO3_BattleUi_QueueFx12_80226B48, p);
    else if ((p = g_u32(ctx, self + FRM_SUB_EC)) != 0) guest_call(ctx, PSO3_BattleUi_QueueFx12_80226B48, p);
    p = g_u32(ctx, self + FRM_SUB_E0);
    if (p != 0) guest_call(ctx, PSO3_BattleUi_QueueFx12_80226B48, p);
    else if ((p = g_u32(ctx, self + FRM_SUB_E8)) != 0) guest_call(ctx, PSO3_BattleUi_QueueFx12_80226B48, p);
    p = g_u32(ctx, self + FRM_SUB_F0);
    if (p != 0) guest_call(ctx, PSO3_BattleUi_QueueFx12_80226B48, p);
}
