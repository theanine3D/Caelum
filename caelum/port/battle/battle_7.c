/* battle7.c - battle batch 7: the card-rulers creation of the card game scene, the four-player table
 * accessors (0x804D6C30 pointer table, 0x804D71A0 validity entries of 0x14 bytes), the battle event record
 * copies, the scripted / battle camera, the card HUD helpers (HP gauge, dice animation, slot card ids and
 * cost sums, cursor frame) and a few thunks.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees go
 * through guest_call (ported or not). Functions that save callee-saved registers (stmw / stw r31) need no code
 * for that: the port wrapper writes those frame words and a port simply never touches r29..r31. Where the port
 * does use f29..f31 it saves them in the frame and restores both halves exactly like the original's epilogue.
 *
 * Host-side effects: the camera, the HUD and the dice functions draw or move scene objects. Not rewindable by a
 * fuzzer. */

#include "port.h"
#include "leafops.h"

void port_TCGame_CreateCardRulers(CPUState* ctx);
void port_Battle_FindObjectByField24(CPUState* ctx);
void port_AssistList_GetCountGlobal(CPUState* ctx);
void port_BattleSlot_GetSubAe4(CPUState* ctx);
void port_BattleSlot_GetSub1e4(CPUState* ctx);
void port_CardHandle_GetPlayerIndex_b(CPUState* ctx);
void port_Battle_IsPlayerEntryValid(CPUState* ctx);
void port_CardClient_GetField18C(CPUState* ctx);
void port_Battle_GetPlayerBlock38(CPUState* ctx);
void port_CardTable_GetRecordById_Thunk(CPUState* ctx);
void port_CardRef_ToDeckCardId(CPUState* ctx);
void port_BattleEventRec_Copy(CPUState* ctx);
void port_BattleEventRec_CopyB(CPUState* ctx);
void port_TCardDemo_CopyRecord(CPUState* ctx);
void port_CardTable_FindNodeById(CPUState* ctx);
void port_TScriptedCamera_Update(CPUState* ctx);
void port_TCAeLayEPanel_FillHpGauge(CPUState* ctx);
void port_TCAeLayDice_Update(CPUState* ctx);
void port_TCAeLayDice_Render(CPUState* ctx);
void port_BattleUi_QueueFx12_Thunk(CPUState* ctx);
void port_BattleHud_GetSlotCardIds(CPUState* ctx);
void port_TCAeLayBattle0_OnEvent_ResetOn0E(CPUState* ctx);
void port_BattleHud_GetMinCardCost(CPUState* ctx);
void port_Battle_GetCardRecordForSlotB(CPUState* ctx);
void port_Battle_GetCardRecordForSlotA(CPUState* ctx);
void port_Battle_GetParticipatingPlayerObj(CPUState* ctx);
void port_TBattleCamera_ResolveCameraCollision(CPUState* ctx);
void port_TCardCursorFrame_FindSlotWithFlag(CPUState* ctx);
void port_TCardCursorFrame_RenderCursorFrame(CPUState* ctx);
void port_AssistCodeForCard(CPUState* ctx);

/* the four-player tables */
#define PLAYER_TABLE   G_PLAYER_TABLE      /* 4 pointers to the player blocks */
#define PLAYER_VALID   G_PLAYER_VALID      /* 4 entries of 0x14 bytes, tested by 0x80235720 */
#define K_PlayerEntryValid PSO3_Object_CheckByte10NonNeg
#define K_GetData      PSO3_CardSlot_GetSubD8_80144FA0      /* the data pointer of a list node / card object */

/* ---- field offsets of the game objects used below ---- */
/* the card game scene object (TCGame) */
enum {
    CARDGAME_RULER_COUNT   = 0x1C,    /* s32: number of card rulers (4) */
    CARDGAME_RULERS        = 0x20,    /* u32[4]: the ruler objects */
    CARDGAME_PLAYER_INDEX  = 0x44,    /* u32: index into the player records */
    CARDGAME_RULERS_MADE   = 0x16C,   /* s32: set once the rulers have been created */
    CARDGAME_SCENE_ARG     = 0x170    /* u32: passed on to every ruler */
};
/* a player record (32 bytes) found through the small-data pointer */
enum { PLRREC_COUNT = 0xC, PLRREC_LIST_A = 0x18, PLRREC_LIST_B = 0x1C };
#define SD_PLAYER_RECORDS   (-0x4458)     /* r13-0x4458: base of the player records */
#define SD_ASSIST_LIST      (-0x441C)     /* r13-0x441C: the assist list object */
#define SD_ASSIST_PAIR_COUNT (-0x6C20)    /* r13-0x6C20: number of (id, code) pairs at ASSIST_PAIR_TABLE */
#define PLAYER_STRIDE_0x90  0x90u         /* size of one entry of the table at 0x804787D0 */
#define RULER_ALLOC_SIZE    0x61A8u
/* a player block (the entries of PLAYER_TABLE) */
enum {
    PBLK_INDEX        = 0x1C,     /* s16: the player's own table index */
    PBLK_KEY          = 0x24,     /* u32: players with the same key belong together */
    PBLK_SUB_38       = 0x38,
    PBLK_SUB_18C      = 0x18C,    /* the card client part */
    PBLK_SUB_1E4      = 0x1E4,
    PBLK_SUB_AE4      = 0xAE4,
    PBLK_VALUE_1B78   = 0x1B78,   /* u16: handed out by FindObjectByField24 */
    PBLK_FLAG_1B7A    = 0x1B7A    /* s8 */
};
#define PLAYER_BLOCK_FALLBACK G_PLAYER_BLOCK_FALLBACK /* returned by GetPlayerBlock38 for an invalid entry */
/* the client part (PBLK_SUB_18C): deck */
enum { DECKBLK_CARD_IDS = 0x14 };   /* s16[0x1F]: card id per deck slot */
#define DECK_SLOT_COUNT 0x1F
/* the card hash table */
#define CARD_HASH_TABLE G_CARD_HASH_TABLE        /* 32 bucket pointers, index = (id << 2) & 0x7C */
#define CARD_HASH_MASK  0x7Cu
enum { CARDBUCKET_FIRST = 0x14, CARDNODE_NEXT = 0xC, CARDNODE_ID = 0x1C };
/* the scripted camera */
enum {
    SCAM_STATE       = 0xA4,    /* s32: script step, SCAM_STATE_DONE when finished */
    SCAM_EYE         = 0xB4,    /* vec3 */
    SCAM_TARGET      = 0xC0,    /* vec3 */
    SCAM_EYE_NEXT    = 0xCC,    /* vec3 copied to SCAM_EYE */
    SCAM_TARGET_NEXT = 0xD8     /* vec3 copied to SCAM_TARGET */
};
#define SCAM_STATE_DONE 6
/* a layout layer (TCAeLay*) */
enum { LAYER_CHILD = 0x90 };      /* u32: the animated child element */
/* generic object: vtable slot 2 */
enum { VT_DTOR = 0x8 };      /* deleting destructor (obj, 1) */
/* the battle HUD frame (TCAeLayBattle0) */
enum { HUD_ALPHA = 0xDC, HUD_FIELD_E8 = 0xE8, HUD_FIELD_EC = 0xEC, HUD_FIELD_F0 = 0xF0, HUD_FIELD_F4 = 0xF4, HUD_FIELD_108 = 0x108, HUD_FIELD_10C = 0x10C,
       HUD_FIELD_110 = 0x110, HUD_FIELD_114 = 0x114, HUD_FIELD_118 = 0x118, HUD_FIELD_11C = 0x11C, HUD_SUBOBJECT = 0x120 };
/* the HP gauge: stack frame */
enum { STK_HP_CONV_A_HI = 0x8, STK_HP_CONV_A_LO = 0xC, STK_HP_CONV_B_HI = 0x10, STK_HP_CONV_B_LO = 0x14, STK_HP_SAVE_F31 = 0x20 };
#define F64_INT_BIAS_TABLE G_F64_INT_BIAS_TABLE     /* f64 2^52 + 2^31: the int to float conversion bias */
#define F64_BIAS_HIGH_WORD 0x43300000u     /* high word of 2^52 */
/* card data object (K_GetData of a card) */
enum {
    CARDDATA_PLAYER   = 0x0,    /* s8 */
    CARDDATA_KIND     = 0x4,    /* s16: 2 = linked card */
    CARDDATA_CARD_ID  = 0x8,    /* s16, -1 = none */
    CARDDATA_FLAGS    = 0xC,
    CARDDATA_COST     = 0x18,   /* s8 */
    CARDDATA_HP       = 0x1C,   /* s8 */
    CARDDATA_STATE24  = 0x24    /* bit 1 set: not counted */
};
#define CARD_KIND_LINKED 2
/* the dice layer */
enum {
    DICE_SLOT_INDEX  = 0x28,   /* s16: which player's die */
    DICE_FX_ID_WORD  = 0x4C,
    DICE_COLOR       = 0x58,   /* u32 ARGB */
    DICE_ROLL_START  = 0xD8,   /* 1 once the roll animation was started */
    DICE_ROLL_DONE   = 0xDC,   /* 1 once the roll animation reached its end flag */
    DICE_UPDATED     = 0xE0,   /* set to 1 at the end of every update */
    DICE_FX_OBJECT   = 0xE4
};
#define DICE_COLOR_DIM    0xFF909090u
#define DICE_FX_NORMAL    0x34D
#define DICE_FX_ALT       0x354
#define DICE_FX_ALT_WORD  0x27F
/* the battle effect holder */
enum { FXHOLDER_SCALE_A = 0xA8, FXHOLDER_SCALE_B = 0xAC, FXHOLDER_SAVE_F31 = 0x10 };
#define EVENT_RESET_ANIM 0xE
#define MIN_COST_NONE    0x2710
/* the battle camera */
enum {
    BCAM_YAW          = 0x3C,
    BCAM_COLLIDER     = 0x54,
    BCAM_PITCH        = 0x9C,
    BCAM_PITCH_CHECK  = 0xA0,
    BCAM_PITCH_OFFSET = 0xA4,
    STK_BCAM_WORLD_VEC = 0x8,    /* vec3 result of CalcVectorCur (y at +0xC) */
    STK_BCAM_WORLD_Y   = 0xC,
    STK_BCAM_LOCAL_VEC = 0x14,   /* vec3 copied from BCAM_LOCAL_OFFSET */
    STK_BCAM_LOCAL_Y   = 0x18,
    STK_BCAM_LOCAL_Z   = 0x1C,
    STK_BCAM_CONV_A    = 0x20,   /* fctiwz scratch doubles, the integer in the low word */
    STK_BCAM_CONV_A_LO = 0x24,
    STK_BCAM_CONV_B    = 0x28,
    STK_BCAM_CONV_B_LO = 0x2C,
    STK_BCAM_SAVE_F29  = 0x40,
    STK_BCAM_SAVE_F30  = 0x50,
    STK_BCAM_SAVE_F31  = 0x60
};
#define BCAM_LOCAL_OFFSET G_BCAM_LOCAL_OFFSET   /* vec3 (0, -1, -1) */
#define C_F32_0_1       (-0x3DD0)       /* f32 0.1 */
#define C_ANGLE_PER_DEG (-0x3DF8)       /* f32 182.0444 = 65536 / 360 */
#define C_F32_0         (-0x3DD8)       /* f32 0.0 */
#define C_F32_1_0       (-0x3DEC)       /* f32 1.0: lowers the check height */
#define C_NUDGE_STEP    (-0x3DCC)       /* f32 5.0 */
#define C_PITCH_MAX     (-0x3DC8)       /* f32 180.0 */
#define C_PITCH_MIN     (-0x3DC4)       /* f32 -180.0 */
#define C_BAND_LOW      (-0x3DC0)       /* f32 -45.0 */
#define C_BAND_HIGH     (-0x3DBC)       /* f32 45.0 */
#define C_FX_SCALE_MIN  (-0x3E2C)       /* f32 0.1 */
#define C_F32_M1_0      (-0x3E08)       /* f32 -1.0 */
#define C_F32_ZERO_B    (-0x3E44)       /* f32 0.0 */
#define C_CURSOR_NEAR   (-0x3D74)       /* f32 5.0: blink only when the corners are this close */
/* the cursor frame */
enum { CFRAME_KIND = 0x28, CURSOR_TICKS = 0x90, CFRAME_STYLE_ARG = 0x54,
       CURSOR_TGT0 = 0x94, CURSOR_SHOWN0 = 0xC4, CURSOR_SHOWN1 = 0xD0, CURSOR_SHOWN2 = 0xDC, CURSOR_SHOWN3 = 0xE8 };  /* corner vec3 targets (first) and shown corners */
#define CURSOR_FLAG_MASK_TABLE G_CURSOR_FLAG_MASK_TABLE /* u32 per cursor kind */
#define ASSIST_PAIR_TABLE      G_ASSIST_PAIR_TABLE /* (id, code) s16 pairs */

/* ---- single-precision register helpers, the recompiler's own semantics ---- */
static void f_lfs(CPUState* ctx, u32 d, u32 addr) { ctx->fpr[d] = (f64)g_f32(ctx, addr); ctx->ps1[d] = ctx->fpr[d]; }
static void f_c(CPUState* ctx, u32 d, s32 r2off) { f_lfs(ctx, d, GUEST_R2 + (u32)r2off); }
static void f_adds(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] + ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_subs(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] - ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_muls(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] * ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_divs(CPUState* ctx, u32 d, u32 a, u32 b) { ctx->fpr[d] = (f64)(f32)(ctx->fpr[a] / ctx->fpr[b]); ctx->ps1[d] = ctx->fpr[d]; }
static void f_stfs(CPUState* ctx, u32 r, u32 addr) {
    union { f32 f; u32 u; } x; x.f = (f32)ctx->fpr[r]; g_w32(ctx, addr, x.u);
}
static f64 read_f64(CPUState* ctx, u32 a) { return lf_f64(((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4)); }
/* fctiwz fN, fN then stfd fN, at: the converted integer lands in the low word */
static void f_fctiwz_stfd(CPUState* ctx, u32 r, u32 at) {
    lf_fctiw(ctx, r, r, 1);
    const u64 bits = lf_f64bits(ctx->fpr[r]);
    g_w32(ctx, at, (u32)(bits >> 32));
    g_w32(ctx, at + 4, (u32)bits);
}
/* the epilogue's psq_l / lfd of a callee-saved FPR: ps0 comes back exact (the lfd), ps1 through a single
 * (the psq_l; a denormal was stored as 0) */
static void f_restore(CPUState* ctx, u32 r, f64 ps0, f64 ps1) {
    union { f32 f; u32 u; } s; s.f = (f32)ps1;
    if ((s.u & 0x7F800000u) == 0 && (s.u & 0x007FFFFFu) != 0) s.u = 0;
    ctx->fpr[r] = ps0;
    ctx->ps1[r] = (f64)s.f;
}

/* word / halfword / byte copies between two records */
#define CP32(d, s, o) g_w32(ctx, (d) + (o), g_u32(ctx, (s) + (o)))
#define CP16(d, s, o) g_w16(ctx, (d) + (o), g_u16(ctx, (s) + (o)))
#define CP8(d, s, o)  g_w8(ctx, (d) + (o), g_u8(ctx, (s) + (o)))

/* =====================================================================================
 * 0x80229AF0  PSO3_TCGame_CreateCardRulers  (82 instructions)
 * r3 = the card game object. Does nothing if +0x16C is already set, if 0x80228FF0(this) says no or if the
 * word at +0x170 is zero. Otherwise it sets +0x16C = 1 and, when 0x8022CD90 says we are not in the online
 * lobby, resets the player table entry (0x8026D164 on 0x804787D0 + player * 0x90), sets +0x1C = 4 and creates
 * one ruler object per index below +0x1C: allocates 0x61A8 bytes and constructs the ruler with 0x801EF97C
 * (index, the two per-index words of the player record's lists at +0x18 / +0x1C when the record's count at
 * +0xC is at least 2, else 0 / 0, this, 0, +0x170); the pointer (0 on an allocation failure) goes to
 * this+0x20+4*index. Finally (online or not) it runs 0x80053C48(0x8047A180, 0x10).
 * ===================================================================================== */
void port_TCGame_CreateCardRulers(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    /* nothing to do when the rulers exist, the scene is not ready or has no scene argument */
    if (g_s32(ctx, self + CARDGAME_RULERS_MADE) != 0) return;
    if (guest_call(ctx, PSO3_Battle_IsPlayerEntryValidViaThunk, self) == 0) return;
    if (g_u32(ctx, self + CARDGAME_SCENE_ARG) == 0) return;

    /* mark done; in a local game reset the player entry, then create the four rulers */
    g_w32(ctx, self + CARDGAME_RULERS_MADE, 1);
    const u32 rec = g_u32(ctx, SMALL_DATA(SD_PLAYER_RECORDS)) + (g_u32(ctx, self + CARDGAME_PLAYER_INDEX) << 5);
    if (guest_call(ctx, PSO3_Scene_IsLobbyRoot, g_u32(ctx, SMALL_DATA(SD_PLAYER_RECORDS))) == 0) {
        guest_call(ctx, PSO3_Model_LoadIndexedAlt, G_CARD_RULER_PLAYER_MODEL_TABLE + g_u32(ctx, self + CARDGAME_PLAYER_INDEX) * PLAYER_STRIDE_0x90);
        g_w32(ctx, self + CARDGAME_RULER_COUNT, 4);
        for (s32 i = 0; i < g_s32(ctx, self + CARDGAME_RULER_COUNT); i++) {
            const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, RULER_ALLOC_SIZE);
            u32 res = obj;
            if (obj != 0) {
                u32 a = 0, b = 0;
                if (g_s32(ctx, rec + PLRREC_COUNT) >= 2) {
                    a = g_u32(ctx, g_u32(ctx, rec + PLRREC_LIST_A) + 4u * (u32)i);
                    b = g_u32(ctx, g_u32(ctx, rec + PLRREC_LIST_B) + 4u * (u32)i);
                }
                res = guest_call(ctx, PSO3_TCardRuler_CtorForPlayer, obj, (u32)(s32)(s16)i, a, b, self, 0u, g_u32(ctx, self + CARDGAME_SCENE_ARG));
            }
            g_w32(ctx, self + CARDGAME_RULERS + 4u * (u32)i, res);
        }
    }
    guest_call(ctx, PSO3_InitTable_RunForward, G_PTR_SYS_INIT_DECK_CARD_MODULES_INIT, 0x10u);
}

/* =====================================================================================
 * 0x8022B424  PSO3_Battle_FindObjectByField24  (39 instructions)
 * r3 = a player block, r4 / r5 = optional halfword outputs. Returns 0 if the byte at +0x1B7A is nonzero.
 * Otherwise looks through the four players of the table (0x804D6C30) for another one (not the index in the
 * halfword at +0x1C of this block) that exists, has the same word at +0x24 and a nonzero byte at +0x1B7A.
 * For the first such player it stores the table index through r5 and the halfword at +0x1B78 of the player
 * through r4 (each if not null) and returns 1; otherwise 0.
 * ===================================================================================== */
void port_Battle_FindObjectByField24(CPUState* ctx)
{
    const u32 blk = ctx->gpr[3], out4 = ctx->gpr[4], out5 = ctx->gpr[5];
    if (g_s8(ctx, blk + PBLK_FLAG_1B7A) != 0) { ctx->gpr[3] = 0; return; }
    for (u32 i = 0; i < 4; i++) {
        if ((s32)i == g_s16(ctx, blk + PBLK_INDEX)) continue;
        const u32 e = g_u32(ctx, PLAYER_TABLE + 4 * i);
        if (e == 0) continue;
        if (g_u32(ctx, blk + PBLK_KEY) != g_u32(ctx, e + PBLK_KEY)) continue;
        if (g_s8(ctx, e + PBLK_FLAG_1B7A) == 0) continue;
        if (out5 != 0) g_w16(ctx, out5, i);
        if (out4 != 0) g_w16(ctx, out4, g_u16(ctx, g_u32(ctx, PLAYER_TABLE + 4 * i) + PBLK_VALUE_1B78));
        ctx->gpr[3] = 1;
        return;
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x8022BAE8  PSO3_AssistList_GetCountGlobal  (10 instructions)
 * r3 = a value. Calls 0x802695A4(the object at r13-0x441C, value) and returns its result.
 * ===================================================================================== */
void port_AssistList_GetCountGlobal(CPUState* ctx)
{
    const u32 value = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, SMALL_DATA(SD_ASSIST_LIST)), value);
}

/* the shared body of the player-table accessors: player index r3 (signed halfword); 0 unless the player's
 * entry passes 0x80235720 and has a block; then block + offset. */
static u32 player_block_field(CPUState* ctx, u32 raw, u32 off)
{
    const s32 idx = (s32)(s16)raw;
    if (idx < 0 || idx >= 4) return 0;
    if (guest_call(ctx, K_PlayerEntryValid, PLAYER_VALID + (u32)idx * 0x14u) == 0) return 0;
    const u32 blk = g_u32(ctx, PLAYER_TABLE + (u32)idx * 4u);
    if (blk == 0) return 0;
    return blk + off;
}

/* =====================================================================================
 * 0x8022BEEC  PSO3_BattleSlot_GetSubAe4  (34 instructions)
 * r3 = a player index (signed halfword). Returns 0 for an index outside 0..3, an entry that does not pass
 * 0x80235720 or a missing player block; otherwise the address block + 0xAE4.
 * ===================================================================================== */
void port_BattleSlot_GetSubAe4(CPUState* ctx)
{
    ctx->gpr[3] = player_block_field(ctx, ctx->gpr[3], PBLK_SUB_AE4);
}

/* =====================================================================================
 * 0x8022BF74  PSO3_BattleSlot_GetSub1e4  (34 instructions)
 * Same as GetSubAe4 but the address is block + 0x1E4.
 * ===================================================================================== */
void port_BattleSlot_GetSub1e4(CPUState* ctx)
{
    ctx->gpr[3] = player_block_field(ctx, ctx->gpr[3], PBLK_SUB_1E4);
}

/* =====================================================================================
 * 0x8022C44C  PSO3_CardHandle_GetPlayerIndex_b  (8 instructions)
 * A thunk: returns 0x80230910(r3).
 * ===================================================================================== */
void port_CardHandle_GetPlayerIndex_b(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x8022C51C  PSO3_Battle_IsPlayerEntryValid  (13 instructions)
 * r3 = a player index (signed halfword). Returns 0x80235720(0x804D71A0 + index * 0x14).
 * ===================================================================================== */
void port_Battle_IsPlayerEntryValid(CPUState* ctx)
{
    const s32 idx = (s32)(s16)ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, K_PlayerEntryValid, PLAYER_VALID + (u32)(idx * 0x14));
}

/* =====================================================================================
 * 0x8022C670  PSO3_CardClient_GetField18C  (34 instructions)
 * Same as GetSubAe4 but the address is block + 0x18C.
 * ===================================================================================== */
void port_CardClient_GetField18C(CPUState* ctx)
{
    ctx->gpr[3] = player_block_field(ctx, ctx->gpr[3], PBLK_SUB_18C);
}

/* =====================================================================================
 * 0x8022C75C  PSO3_Battle_GetPlayerBlock38  (25 instructions)
 * r3 = a player index (signed halfword). If the entry passes 0x80235720 returns the address block + 0x38 of
 * the player block (no null check), otherwise the address 0x804E1C04.
 * ===================================================================================== */
void port_Battle_GetPlayerBlock38(CPUState* ctx)
{
    const s32 idx = (s32)(s16)ctx->gpr[3];
    if (guest_call(ctx, K_PlayerEntryValid, PLAYER_VALID + (u32)(idx * 0x14)) != 0)
        ctx->gpr[3] = g_u32(ctx, PLAYER_TABLE + (((u32)idx << 2) & 0xFFFFFFFCu)) + PBLK_SUB_38;
    else
        ctx->gpr[3] = PLAYER_BLOCK_FALLBACK;
}

/* =====================================================================================
 * 0x8022C7C0  PSO3_CardTable_GetRecordById_Thunk  (8 instructions)
 * A thunk: returns 0x8023D5C8(r3).
 * ===================================================================================== */
void port_CardTable_GetRecordById_Thunk(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_CardTable_GetRecordById_8023D5C8, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x8022C7E0  PSO3_CardRef_ToDeckCardId  (25 instructions)
 * r3 = a card reference (halfword: high byte = player, low byte = deck slot). Looks up the player's block
 * with 0x8022C670(player); with a block and a slot below 0x1F returns the signed halfword at block +
 * 0x14 + slot * 2, else -1.
 * ===================================================================================== */
void port_CardRef_ToDeckCardId(CPUState* ctx)
{
    const s32 ref = (s32)(s16)ctx->gpr[3];
    const u32 player = (u32)(s32)(s16)(ref >> 8);
    const u32 blk = guest_call(ctx, PSO3_CardClient_GetField18C, player);
    if (blk == 0) { ctx->gpr[3] = (u32)-1; return; }
    const u32 slot = (u32)ref & 0xFFu;
    if ((s32)slot >= DECK_SLOT_COUNT) { ctx->gpr[3] = (u32)-1; return; }
    ctx->gpr[3] = (u32)g_s16(ctx, blk + DECKBLK_CARD_IDS + slot * 2);
}

/* =====================================================================================
 * 0x8022D6C4  PSO3_BattleEventRec_Copy  (54 instructions)
 * r3 = destination, r4 = source: copies a 0x52-byte battle event record field by field (a halfword, six
 * bytes, words, a halfword, the unaligned words 0x1A..0x49, two halfwords and four bytes).
 * ===================================================================================== */
void port_BattleEventRec_Copy(CPUState* ctx)
{
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    CP16(d, s, 0x00);
    for (u32 o = 2; o <= 7; o++) CP8(d, s, o);
    CP32(d, s, 0x08);
    CP32(d, s, 0x0C);
    CP32(d, s, 0x10);
    CP32(d, s, 0x14);
    CP16(d, s, 0x18);
    CP32(d, s, 0x1A);
    CP32(d, s, 0x1E);
    CP32(d, s, 0x22);
    CP32(d, s, 0x26);
    for (u32 o = 0x2A; o <= 0x42; o += 8) { CP32(d, s, o); CP32(d, s, o + 4); }
    CP16(d, s, 0x4A);
    CP16(d, s, 0x4C);
    for (u32 o = 0x4E; o <= 0x51; o++) CP8(d, s, o);
}

/* =====================================================================================
 * 0x8022F0EC  PSO3_BattleEventRec_CopyB  (32 instructions)
 * r3 = destination, r4 = source: copies a 0x58-byte record (words 0..0x4F, the halfword at 0x50, bytes 0x52
 * and 0x53 and the halfwords at 0x54 and 0x56).
 * ===================================================================================== */
void port_BattleEventRec_CopyB(CPUState* ctx)
{
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    CP32(d, s, 0x00);
    CP32(d, s, 0x04);
    CP32(d, s, 0x08);
    CP32(d, s, 0x0C);
    CP32(d, s, 0x10);
    for (u32 o = 0x14; o <= 0x44; o += 8) { CP32(d, s, o); CP32(d, s, o + 4); }
    CP32(d, s, 0x4C);
    CP16(d, s, 0x50);
    CP8(d, s, 0x52);
    CP8(d, s, 0x53);
    CP16(d, s, 0x54);
    CP16(d, s, 0x56);
}

/* =====================================================================================
 * 0x802313D0  PSO3_TCardDemo_CopyRecord  (41 instructions)
 * r3 = destination, r4 = source: copies a 0x138-byte card demo record (words 0..0x10F, six bytes, a halfword
 * at 0x116, words at 0x118..0x120 and 0x124..0x137).
 * ===================================================================================== */
void port_TCardDemo_CopyRecord(CPUState* ctx)
{
    const u32 d = ctx->gpr[3], s = ctx->gpr[4];
    for (u32 o = 0; o < 0x110; o += 4) CP32(d, s, o);
    for (u32 o = 0x110; o <= 0x115; o++) CP8(d, s, o);
    CP16(d, s, 0x116);
    CP32(d, s, 0x118);
    CP32(d, s, 0x11C);
    CP32(d, s, 0x120);
    for (u32 o = 0x124; o <= 0x134; o += 4) CP32(d, s, o);
}

/* =====================================================================================
 * 0x8023D5FC  PSO3_CardTable_FindNodeById  (17 instructions)
 * r3 = a card id (signed halfword). The hash bucket is the pointer at 0x804E4070 + ((id << 2) & 0x7C); its
 * list starts at +0x14 and is linked through +0xC. Returns the first node whose word at +0x1C equals the id,
 * or 0.
 * ===================================================================================== */
void port_CardTable_FindNodeById(CPUState* ctx)
{
    const s32 id = (s32)(s16)ctx->gpr[3];
    const u32 bucket = g_u32(ctx, CARD_HASH_TABLE + (((u32)id << 2) & CARD_HASH_MASK));
    u32 node = 0;
    if (bucket != 0) {
        node = g_u32(ctx, bucket + CARDBUCKET_FIRST);
        while (node != 0) {
            if (g_s32(ctx, node + CARDNODE_ID) == id) break;
            node = g_u32(ctx, node + CARDNODE_NEXT);
        }
    }
    ctx->gpr[3] = node;
}

/* =====================================================================================
 * 0x80252B7C  PSO3_TScriptedCamera_Update  (67 instructions)
 * r3 = the camera. Steps the camera script by its state (word at +0xA4): state 0 runs 0x80252948, 1 runs
 * 0x80252648, 3 runs 0x802522E4, 4 runs 0x8025284C, 5 runs 0x802527AC (each with the camera; a nonzero result
 * moves the camera to state 6), state 2 goes straight to 6, other states do nothing. Then it copies the two
 * vectors (0x8000EF4C(+0xB4, +0xCC) and (+0xC0, +0xD8)) and runs 0x80252DEC(camera, +0xB4) and
 * 0x8001D738(camera, +0xC0).
 * ===================================================================================== */
void port_TScriptedCamera_Update(CPUState* ctx)
{
    const u32 cam = ctx->gpr[3];
    u32 fn = 0;
    switch (g_s32(ctx, cam + SCAM_STATE)) {
    case 0: fn = PSO3_TScriptedCamera_Mode0_LinearMove; break;
    case 1: fn = PSO3_TScriptedCamera_Mode1_ArcMove; break;
    case 2: g_w32(ctx, cam + SCAM_STATE, SCAM_STATE_DONE); break;
    case 3: fn = PSO3_TScriptedCamera_Mode3_FollowMotionPath; break;
    case 4: fn = PSO3_TScriptedCamera_Mode4_EaseEyeAndTarget; break;
    case 5: fn = PSO3_TScriptedCamera_Mode5_EaseEyeOnly; break;
    default: break;
    }
    /* a finished (or skipped) step moves the camera to the done state */
    if (fn != 0 && guest_call(ctx, fn, cam) != 0)
        g_w32(ctx, cam + SCAM_STATE, SCAM_STATE_DONE);
    /* publish the new eye and target and apply them */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, cam + SCAM_EYE, cam + SCAM_EYE_NEXT);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, cam + SCAM_TARGET, cam + SCAM_TARGET_NEXT);
    guest_call(ctx, PSO3_TScriptedCamera_SetEyePosition, cam, cam + SCAM_EYE);
    guest_call(ctx, PSO3_TPositionHolder_SetVec48, cam, cam + SCAM_TARGET);
}

/* =====================================================================================
 * 0x80263114  PSO3_TCAeLayEPanel_FillHpGauge  (75 instructions)
 * r3 = the panel. Finds the card of the panel (0x802132E4(panel) -> halfword +4 as the player, the owner
 * object 0x80201DA0(panel) and 0x8021C940(owner, 0, player)); with a card and a matching display object
 * (0x801E97F0(halfword +6 of 0x80144FA0(card), -1)) it sets a gauge value on the panel's child (+0x90):
 * 0x8024EFF0(child, 0x9B, 0x2E), 0x80224B34(child, 0x9A, 0x227, the card byte +0x1C, 0), then the ratio of the
 * card byte +0x1C to the integer from 0x801EA324 (both converted to float with the 0x43300000 magic number
 * trick) goes to 0x80224A78(child, 0x2C7, 0xE0, ratio) and 0x8024EFA4(child, 0x2C6, 0x2C9) finishes.
 * Frame 0x30; f31 is saved at sp+0x20 and restored.
 * ===================================================================================== */
void port_TCAeLayEPanel_FillHpGauge(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const f64 save_ps0 = ctx->fpr[31], save_ps1 = ctx->ps1[31];
    port_save_fpr(ctx, sp + STK_HP_SAVE_F31, 31);

    u32 t = guest_call(ctx, PSO3_TCAeFrm_GetRectPtr_802132E4, self);
    const u32 player = (u32)g_s16(ctx, t + 4);
    t = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    const u32 card = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, t, 0u, player);
    if (card != 0) {
        t = guest_call(ctx, K_GetData, card);
        t = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, (u32)g_s16(ctx, t + 6), (u32)-1);
        if (t != 0) {
            guest_call(ctx, PSO3_LayoutElem_SetTextByIndex_8024EFF0, g_u32(ctx, self + LAYER_CHILD), 0x9Bu, 0x2Eu);
            t = guest_call(ctx, K_GetData, card);
            guest_call(ctx, PSO3_LayoutElem_SetGlyphNumber, g_u32(ctx, self + LAYER_CHILD), 0x9Au, 0x227u, (u32)g_s8(ctx, t + CARDDATA_HP), 0u);
            t = guest_call(ctx, K_GetData, card);
            u32 hp = guest_call(ctx, PSO3_CardSlot_GetMoveCost, t);
            hp ^= 0x80000000u;
            g_w32(ctx, sp + STK_HP_CONV_A_LO, hp);
            ctx->fpr[1] = read_f64(ctx, F64_INT_BIAS_TABLE);
            g_w32(ctx, sp + STK_HP_CONV_A_HI, F64_BIAS_HIGH_WORD);
            ctx->fpr[0] = read_f64(ctx, sp + STK_HP_CONV_A_HI);
            f_subs(ctx, 31, 0, 1);
            t = guest_call(ctx, K_GetData, card);
            u32 cost = (u32)g_s8(ctx, t + CARDDATA_HP);
            g_w32(ctx, sp + STK_HP_CONV_B_HI, F64_BIAS_HIGH_WORD);
            cost ^= 0x80000000u;
            const u32 child = g_u32(ctx, self + LAYER_CHILD);
            g_w32(ctx, sp + STK_HP_CONV_B_LO, cost);
            ctx->fpr[1] = read_f64(ctx, F64_INT_BIAS_TABLE);
            ctx->fpr[0] = read_f64(ctx, sp + STK_HP_CONV_B_HI);
            f_subs(ctx, 0, 0, 1);
            f_divs(ctx, 1, 0, 31);
            guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_Thunk15_80224A78, child, 0x2C7u, 0xE0u);
            guest_call(ctx, PSO3_LayoutElem_SetKind2_8024EFA4, g_u32(ctx, self + LAYER_CHILD), 0x2C6u, 0x2C9u);
        }
    }

    f_restore(ctx, 31, save_ps0, save_ps1);
    port_frame_leave(ctx, 0x30);
}

/* =====================================================================================
 * 0x802637CC  PSO3_TCAeLayDice_Update  (131 instructions)
 * r3 = the dice layer. Runs 0x8021DAD0(layer); sets the colour word at +0x58 to 0xFF909090 when the owner
 * (0x80201DA0) passes 0x802195F4(owner, 1) and 0x80212978(owner, halfword +0x28) is 3, else -1. When
 * 0x80263B00(owner, +0x28) is nonzero it makes sure the effect object at +0xE4 exists (0x802255C4(0xC, 1),
 * a 0x88 byte object built by 0x8024F838 with id 0x34D, or 0x354 when the word +0x4C is 0x27F); when it is
 * zero the effect object is deleted (virtual destructor, flag 1) and cleared. Then, by 0x80214F48(owner,
 * +0x28), it starts / runs the roll animation on the child at +0x90 (words +0xD8 / +0xDC are its phase flags)
 * or stops it; finally +0xE0 = 1.
 * ===================================================================================== */
void port_TCAeLayDice_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCAeFrm_Update_8021DAD0, self);
    u32 owner = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    if (guest_call(ctx, PSO3_BattleHud_IsSetPhaseReady, owner, 1u) != 0) {
        owner = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
        if (guest_call(ctx, PSO3_Object_GetAt66b0_80212978, owner, (u32)g_s16(ctx, self + DICE_SLOT_INDEX)) == 3)
            g_w32(ctx, self + DICE_COLOR, DICE_COLOR_DIM);
        else
            g_w32(ctx, self + DICE_COLOR, (u32)-1);
    } else {
        g_w32(ctx, self + DICE_COLOR, (u32)-1);
    }

    owner = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    if (guest_call(ctx, PSO3_TCAeLayDice_GetDiceSlot, owner, (u32)g_s16(ctx, self + DICE_SLOT_INDEX)) != 0) {
        u32 fx = DICE_FX_NORMAL;
        if (g_s32(ctx, self + DICE_FX_ID_WORD) == DICE_FX_ALT_WORD) fx = DICE_FX_ALT;
        if (g_u32(ctx, self + DICE_FX_OBJECT) == 0) {
            const u32 a = guest_call(ctx, PSO3_BattleRes_GetLazy_802255C4, 0xCu, 1u);
            if (a != 0) {
                u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x88u);
                if (obj != 0)
                    obj = guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2_8024F838, obj, a, fx, 0u, 1u);
                g_w32(ctx, self + DICE_FX_OBJECT, obj);
            }
        }
    } else {
        const u32 obj = g_u32(ctx, self + DICE_FX_OBJECT);
        if (obj != 0) {
            guest_call(ctx, g_u32(ctx, g_u32(ctx, obj) + VT_DTOR), obj, 1u);
            g_w32(ctx, self + DICE_FX_OBJECT, 0);
        }
    }

    owner = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
    if (guest_call(ctx, PSO3_Object_GetAt64c0_80214F48, owner, (u32)g_s16(ctx, self + DICE_SLOT_INDEX)) != 0) {
        if (g_s32(ctx, self + DICE_ROLL_START) == 0) {
            g_w32(ctx, self + DICE_ROLL_START, 1);
            g_w32(ctx, self + DICE_ROLL_DONE, 0);
            guest_call(ctx, PSO3_TCAeFrm_RebuildSprite_8021DFF4, self, 0x10u);
            if (g_s32(ctx, self + DICE_UPDATED) == 0) {
                const u32 child = g_u32(ctx, self + LAYER_CHILD);
                if (child != 0) {
                    guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, child, 1u);
                    guest_call(ctx, PSO3_Object_Set4Bit6_8024F198, g_u32(ctx, self + LAYER_CHILD));
                }
            }
        } else if (g_s32(ctx, self + DICE_ROLL_DONE) == 0) {
            const u32 child = g_u32(ctx, self + LAYER_CHILD);
            if (child != 0) {
                const u32 r = guest_call(ctx, PSO3_Ae_Get4_8024F2EC, child);
                if ((r & 0x100u) != 0) g_w32(ctx, self + DICE_ROLL_DONE, 1);
            }
        } else {
            const u32 child = g_u32(ctx, self + LAYER_CHILD);
            if (child != 0) {
                guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, child, 1u);
                guest_call(ctx, PSO3_Object_Set4Bit6_8024F198, g_u32(ctx, self + LAYER_CHILD));
            }
        }
    } else if (g_u32(ctx, self + LAYER_CHILD) != 0) {
        g_w32(ctx, self + DICE_ROLL_START, 0);
        g_w32(ctx, self + DICE_ROLL_DONE, 0);
        guest_call(ctx, PSO3_Object_Set4Bit6_8024F198, g_u32(ctx, self + LAYER_CHILD));
        guest_call(ctx, PSO3_AeAnim_SetMode_8024F1E4, g_u32(ctx, self + LAYER_CHILD), 0u);
    }
    g_w32(ctx, self + DICE_UPDATED, 1);
}

/* =====================================================================================
 * 0x802639D8  PSO3_TCAeLayDice_Render  (8 instructions)
 * A thunk: returns 0x8021DEB0(r3).
 * ===================================================================================== */
void port_TCAeLayDice_Render(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x802652D8  PSO3_BattleUi_QueueFx12_Thunk  (38 instructions)
 * r3 = the effect holder. f31 = float +0xA8 * float +0xAC. For each of the three effect objects at +0, +8 and
 * +4 that exist, when f31 is greater than the constant at r2-0x3E2C it runs 0x80226B48(object). Frame 0x20;
 * f31 is saved at sp+0x10 and restored. (f0 and f1 are left as the original leaves them for the callee.)
 * ===================================================================================== */
void port_BattleUi_QueueFx12_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const f64 save_ps0 = ctx->fpr[31], save_ps1 = ctx->ps1[31];
    port_save_fpr(ctx, sp + FXHOLDER_SAVE_F31, 31);

    f_lfs(ctx, 1, self + FXHOLDER_SCALE_A);
    f_lfs(ctx, 0, self + FXHOLDER_SCALE_B);
    f_muls(ctx, 31, 1, 0);
    static const u32 offs[3] = { 0x0, 0x8, 0x4 };
    for (int k = 0; k < 3; k++) {
        const u32 obj = g_u32(ctx, self + offs[k]);
        if (obj != 0) {
            f_c(ctx, 0, C_FX_SCALE_MIN);
            if (ctx->fpr[31] > ctx->fpr[0])
                guest_call(ctx, PSO3_BattleUi_QueueFx12_80226B48, obj);
        }
    }

    f_restore(ctx, 31, save_ps0, save_ps1);
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x8026537C  PSO3_BattleHud_GetSlotCardIds  (54 instructions)
 * r4 = the card manager, r5 = a slot id, r6 = output array of halfwords. Looks the slot's card up with
 * 0x8021CA44(manager, slot). If it has kind 2 (halfword +4 of its data) it first adds the id (halfword +8
 * of the data) of the card found by 0x8021C940(manager, 0, byte +0 of its data) when that is not -1; then
 * adds the slot card's own id (+8) when it is not -1. Returns the number of ids written.
 * ===================================================================================== */
void port_BattleHud_GetSlotCardIds(CPUState* ctx)
{
    const u32 mgr = ctx->gpr[4], slot = ctx->gpr[5], out = ctx->gpr[6];
    u32 n = 0;
    const u32 card = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, mgr, slot);
    if (card != 0) {
        u32 d = guest_call(ctx, K_GetData, card);
        if (g_s16(ctx, d + CARDDATA_KIND) == CARD_KIND_LINKED) {
            d = guest_call(ctx, K_GetData, card);
            const u32 other = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, mgr, 0u, (u32)g_s8(ctx, d + CARDDATA_PLAYER));
            if (other != 0) {
                d = guest_call(ctx, K_GetData, other);
                if (g_s16(ctx, d + CARDDATA_CARD_ID) != -1) {
                    d = guest_call(ctx, K_GetData, other);
                    g_w16(ctx, out + 2 * n, g_u16(ctx, d + CARDDATA_CARD_ID));
                    n = 1;
                }
            }
        }
    }
    if (card != 0) {
        u32 d = guest_call(ctx, K_GetData, card);
        if (g_s16(ctx, d + CARDDATA_CARD_ID) != -1) {
            d = guest_call(ctx, K_GetData, card);
            g_w16(ctx, out + 2 * n, g_u16(ctx, d + CARDDATA_CARD_ID));
            n++;
        }
    }
    ctx->gpr[3] = n;
}

/* =====================================================================================
 * 0x80265708  PSO3_TCAeLayBattle0_OnEvent_ResetOn0E  (28 instructions)
 * r3 = the layer, r5 = the event (first word = kind). On kind 0x0E it resets the layer's animation state: +0xDC
 * = const(r2-0x3E08), +0xE8 = 0, +0xF4 = +0xF0 = const(r2-0x3E44), +0x108 / +0xEC / +0x10C / +0x114 / +0x118 /
 * +0x11C / +0x110 = 0, and runs 0x8026417C(layer + 0x120). Returns 0.
 * ===================================================================================== */
void port_TCAeLayBattle0_OnEvent_ResetOn0E(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 ev = ctx->gpr[5];
    ctx->gpr[4] = self;
    if (g_s32(ctx, ev) == EVENT_RESET_ANIM) {
        f_c(ctx, 1, C_F32_M1_0);
        ctx->gpr[0] = 0;
        f_c(ctx, 0, C_F32_ZERO_B);
        f_stfs(ctx, 1, self + HUD_ALPHA);
        g_w32(ctx, self + HUD_FIELD_E8, 0);
        f_stfs(ctx, 0, self + HUD_FIELD_F4);
        f_stfs(ctx, 0, self + HUD_FIELD_F0);
        g_w32(ctx, self + HUD_FIELD_108, 0);
        g_w32(ctx, self + HUD_FIELD_EC, 0);
        g_w32(ctx, self + HUD_FIELD_10C, 0);
        g_w32(ctx, self + HUD_FIELD_114, 0);
        g_w32(ctx, self + HUD_FIELD_118, 0);
        g_w32(ctx, self + HUD_FIELD_11C, 0);
        g_w32(ctx, self + HUD_FIELD_110, 0);
        guest_call(ctx, PSO3_TCAeLayBattle0_ReleaseAll_8026417C, self + HUD_SUBOBJECT);
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x80265778  PSO3_BattleHud_GetMinCardCost  (49 instructions)
 * r3 = the HUD. Scans the 4 x 16 card positions (0x8021C940(owner, index, row) with owner =
 * 0x80201DA0(HUD)); for every card whose data word +0x24 does not have bit 1 set and whose cost byte +0x18 is
 * nonzero it keeps the smallest cost. Returns it, or 0 when no card qualified.
 * ===================================================================================== */
void port_BattleHud_GetMinCardCost(CPUState* ctx)
{
    const u32 hud = ctx->gpr[3];
    s32 best = MIN_COST_NONE;
    for (u32 row = 0; row < 4; row++) {
        for (u32 idx = 0; idx < 0x10; idx++) {
            const u32 owner = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, hud);
            const u32 card = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, owner, idx, row);
            if (card == 0) continue;
            u32 d = guest_call(ctx, K_GetData, card);
            if ((g_u32(ctx, d + CARDDATA_STATE24) & 2u) != 0) continue;
            d = guest_call(ctx, K_GetData, card);
            if (g_s8(ctx, d + CARDDATA_COST) == 0) continue;
            d = guest_call(ctx, K_GetData, card);
            if (best > g_s8(ctx, d + CARDDATA_COST)) {
                d = guest_call(ctx, K_GetData, card);
                best = g_s8(ctx, d + CARDDATA_COST);
            }
        }
    }
    ctx->gpr[3] = best == MIN_COST_NONE ? 0u : (u32)best;
}

/* the body shared by the two slot-record sums: for each of `count` card ids (halfwords at `ids`) it finds the
 * card object (0x8021CA44(owner, id)) and the card record (0x801E97F0(0x801E9C00(id), -1)); sum0 gets the
 * record byte `recOff` (signed), sum1 gets the object's data byte `dataOff` when the object exists and that
 * byte is not negative, else also the record byte. A card without a record adds 0. */
static void slot_record_sums(CPUState* ctx, u32 dataOff, u32 recOff)
{
    const u32 self = ctx->gpr[3], ids = ctx->gpr[4], count = ctx->gpr[5], out0 = ctx->gpr[6], out1 = ctx->gpr[7];
    s32 sum0 = 0, sum1 = 0;
    for (s32 i = 0; i < (s32)count; i++) {
        const u32 id = (u32)g_s16(ctx, ids + 2u * (u32)i);
        const u32 owner = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
        const u32 obj = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, owner, id);
        const u32 r3 = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, id);
        const u32 rec = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, r3, (u32)-1);
        s32 a = 0, b = 0;
        if (rec != 0) {
            bool have = false;
            if (obj != 0) {
                u32 d = guest_call(ctx, K_GetData, obj);
                if (g_s8(ctx, d + dataOff) >= 0) {
                    d = guest_call(ctx, K_GetData, obj);
                    b = g_s8(ctx, d + dataOff);
                    a = g_s8(ctx, rec + recOff);
                    have = true;
                }
            }
            if (!have) {
                a = g_s8(ctx, rec + recOff);
                b = a;
            }
        }
        sum0 += a;
        sum1 += b;
    }
    if (out0 != 0) g_w32(ctx, out0, (u32)sum0);
    if (out1 != 0) g_w32(ctx, out1, (u32)sum1);
}

/* =====================================================================================
 * 0x8026583C  PSO3_Battle_GetCardRecordForSlotB  (62 instructions)
 * r3 = the HUD, r4 = array of card ids (halfwords), r5 = count, r6 / r7 = optional word outputs. Sums, over the
 * ids, the record byte +0x53 (into *r6) and the live card's byte +0x1D, or +0x53 again when the card does not
 * exist or the live byte is negative (into *r7). Cards without a record add 0.
 * ===================================================================================== */
void port_Battle_GetCardRecordForSlotB(CPUState* ctx)
{
    slot_record_sums(ctx, 0x1Du, 0x53u);
}

/* =====================================================================================
 * 0x80265934  PSO3_Battle_GetCardRecordForSlotA  (62 instructions)
 * Same as the B variant but with the record byte +0x4F and the live card's byte +0x1E.
 * ===================================================================================== */
void port_Battle_GetCardRecordForSlotA(CPUState* ctx)
{
    slot_record_sums(ctx, 0x1Eu, 0x4Fu);
}

/* =====================================================================================
 * 0x80265FA0  PSO3_Battle_GetParticipatingPlayerObj  (19 instructions)
 * r3 = the object. Returns the constant 0x98 when 0x801EC080(object) is nonzero and 0x801EB3B0 of its result
 * is nonzero too, else object + 0x94.
 * ===================================================================================== */
void port_Battle_GetParticipatingPlayerObj(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 r = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, self);
    if (r != 0 && guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, r) != 0)
        ctx->gpr[3] = 0x98;
    else
        ctx->gpr[3] = self + 0x94;
}

/* =====================================================================================
 * 0x80267F7C  PSO3_TBattleCamera_ResolveCameraCollision  (146 instructions)
 * r3 = the camera. Sets the pitch offset (+0xA4) to 0 (const r2-0x3DD8); a camera whose pitch (+0xA0) is below
 * the constant r2-0x3DD0 is fine (returns 1). Otherwise it builds, on the matrix stack, the world offset of the
 * camera position (the 12 byte vector at 0x8041B490 rotated by yaw (+0x3C) * const and pitch (+0x9C) * const:
 * PushMatrix, UnitMatrix, RotateY, RotateZ, 0x80388018(vec, out), PopMatrix) in the local vector at sp+8 (its
 * height lowered by const r2-0x3DEC) and asks 0x80252108(camera +0x54, vector) whether it collides. While it
 * does, the offset (+0xA4) is nudged by const r2-0x3DCC (up when the pitch is positive, else down) and the
 * vector rebuilt with pitch + offset; when pitch + offset runs past the limits (const r2-0x3DC8 / r2-0x3DC4) the
 * offset is set to limit - pitch and the result is 0 (no free spot). Once it no longer collides the result is 1,
 * except after a nudge when pitch + offset lies between the constants r2-0x3DC0 and r2-0x3DBC: then 0.
 * Frame 0x70; f29..f31 are saved at sp+0x40 / 0x50 / 0x60 and restored.
 * ===================================================================================== */
void port_TBattleCamera_ResolveCameraCollision(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x70);
    const f64 s29_0 = ctx->fpr[29], s29_1 = ctx->ps1[29];
    const f64 s30_0 = ctx->fpr[30], s30_1 = ctx->ps1[30];
    const f64 s31_0 = ctx->fpr[31], s31_1 = ctx->ps1[31];
    port_save_fpr(ctx, sp + STK_BCAM_SAVE_F31, 31);
    port_save_fpr(ctx, sp + STK_BCAM_SAVE_F30, 30);
    port_save_fpr(ctx, sp + STK_BCAM_SAVE_F29, 29);

    u32 result;
    bool nudged = false;

    f_c(ctx, 1, C_F32_0);
    f_c(ctx, 0, C_F32_0_1);
    f_stfs(ctx, 1, self + BCAM_PITCH_OFFSET);
    f_lfs(ctx, 1, self + BCAM_PITCH_CHECK);
    if (ctx->fpr[1] < ctx->fpr[0]) { result = 1; goto done; }

    g_w32(ctx, sp + STK_BCAM_LOCAL_VEC, g_u32(ctx, BCAM_LOCAL_OFFSET));
    g_w32(ctx, sp + STK_BCAM_LOCAL_Y, g_u32(ctx, BCAM_LOCAL_OFFSET + 4));
    g_w32(ctx, sp + STK_BCAM_LOCAL_Z, g_u32(ctx, BCAM_LOCAL_OFFSET + 8));

    /* the first build: yaw through sp+0x20, pitch through sp+0x28 */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0u);
    f_c(ctx, 1, C_ANGLE_PER_DEG);
    f_lfs(ctx, 0, self + BCAM_YAW);
    f_muls(ctx, 0, 1, 0);
    f_fctiwz_stfd(ctx, 0, sp + STK_BCAM_CONV_A);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0u, g_u32(ctx, sp + STK_BCAM_CONV_A_LO));
    f_c(ctx, 1, C_ANGLE_PER_DEG);
    f_lfs(ctx, 0, self + BCAM_PITCH);
    f_muls(ctx, 0, 1, 0);
    f_fctiwz_stfd(ctx, 0, sp + STK_BCAM_CONV_B);
    guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0u, g_u32(ctx, sp + STK_BCAM_CONV_B_LO));
    guest_call(ctx, PSO3_Nj_CalcVectorCur_80388018, sp + STK_BCAM_LOCAL_VEC, sp + STK_BCAM_WORLD_VEC);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    f_lfs(ctx, 0, sp + STK_BCAM_WORLD_Y);
    f_c(ctx, 30, C_F32_1_0);
    f_c(ctx, 31, C_F32_0);
    f_subs(ctx, 0, 0, 30);
    f_c(ctx, 29, C_ANGLE_PER_DEG);
    f_stfs(ctx, 0, sp + STK_BCAM_WORLD_Y);

    for (;;) {
        if (guest_call(ctx, PSO3_Obj_AdvanceWithCollision, g_u32(ctx, self + BCAM_COLLIDER), sp + STK_BCAM_WORLD_VEC) == 0) break;
        nudged = true;
        f_lfs(ctx, 0, self + BCAM_PITCH);
        if (ctx->fpr[0] > ctx->fpr[31]) {
            f_lfs(ctx, 2, self + BCAM_PITCH_OFFSET);
            f_c(ctx, 1, C_NUDGE_STEP);
            f_c(ctx, 0, C_PITCH_MAX);
            f_adds(ctx, 1, 2, 1);
            f_stfs(ctx, 1, self + BCAM_PITCH_OFFSET);
            f_lfs(ctx, 2, self + BCAM_PITCH);
            f_lfs(ctx, 1, self + BCAM_PITCH_OFFSET);
            f_adds(ctx, 1, 2, 1);
            if (ctx->fpr[1] > ctx->fpr[0]) {
                f_subs(ctx, 0, 0, 2);
                f_stfs(ctx, 0, self + BCAM_PITCH_OFFSET);
                result = 0;
                goto done;
            }
        } else {
            f_lfs(ctx, 2, self + BCAM_PITCH_OFFSET);
            f_c(ctx, 1, C_NUDGE_STEP);
            f_c(ctx, 0, C_PITCH_MIN);
            f_subs(ctx, 1, 2, 1);
            f_stfs(ctx, 1, self + BCAM_PITCH_OFFSET);
            f_lfs(ctx, 2, self + BCAM_PITCH);
            f_lfs(ctx, 1, self + BCAM_PITCH_OFFSET);
            f_adds(ctx, 1, 2, 1);
            if (ctx->fpr[1] < ctx->fpr[0]) {
                f_subs(ctx, 0, 0, 2);
                f_stfs(ctx, 0, self + BCAM_PITCH_OFFSET);
                result = 0;
                goto done;
            }
        }
        /* the rebuilt vector: yaw through sp+0x28, pitch + offset through sp+0x20 */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0u);
        f_lfs(ctx, 0, self + BCAM_YAW);
        f_muls(ctx, 0, 29, 0);
        f_fctiwz_stfd(ctx, 0, sp + STK_BCAM_CONV_B);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0u, g_u32(ctx, sp + STK_BCAM_CONV_B_LO));
        f_lfs(ctx, 1, self + BCAM_PITCH);
        f_lfs(ctx, 0, self + BCAM_PITCH_OFFSET);
        f_adds(ctx, 0, 1, 0);
        f_muls(ctx, 0, 29, 0);
        f_fctiwz_stfd(ctx, 0, sp + STK_BCAM_CONV_A);
        guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0u, g_u32(ctx, sp + STK_BCAM_CONV_A_LO));
        guest_call(ctx, PSO3_Nj_CalcVectorCur_80388018, sp + STK_BCAM_LOCAL_VEC, sp + STK_BCAM_WORLD_VEC);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        f_lfs(ctx, 0, sp + STK_BCAM_WORLD_Y);
        f_subs(ctx, 0, 0, 30);
        f_stfs(ctx, 0, sp + STK_BCAM_WORLD_Y);
    }

    result = 1;
    if (nudged) {
        f_lfs(ctx, 2, self + BCAM_PITCH);
        f_lfs(ctx, 1, self + BCAM_PITCH_OFFSET);
        f_c(ctx, 0, C_BAND_LOW);
        f_adds(ctx, 1, 2, 1);
        if (ctx->fpr[0] < ctx->fpr[1]) {                    /* the original branches away on !(f0 < f1) */
            f_c(ctx, 0, C_BAND_HIGH);
            if (ctx->fpr[1] < ctx->fpr[0]) result = 0;
        }
    }

done:
    ctx->gpr[3] = result;
    f_restore(ctx, 31, s31_0, s31_1);
    f_restore(ctx, 30, s30_0, s30_1);
    f_restore(ctx, 29, s29_0, s29_1);
    port_frame_leave(ctx, 0x70);
}

/* =====================================================================================
 * 0x80268C98  PSO3_TCardCursorFrame_FindSlotWithFlag  (37 instructions)
 * r3 = the cursor frame. Scans the 4 x 16 card positions (0x8021C940(owner, index, row), owner =
 * 0x80201DA0(frame)) and returns the first card whose data word +0xC has a bit in common with the mask
 * in the table at 0x8047DD38 indexed by the frame's halfword +0x28; 0 if none.
 * ===================================================================================== */
void port_TCardCursorFrame_FindSlotWithFlag(CPUState* ctx)
{
    const u32 frame = ctx->gpr[3];
    for (u32 row = 0; row < 4; row++) {
        for (u32 idx = 0; idx < 0x10; idx++) {
            const u32 owner = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, frame);
            const u32 card = guest_call(ctx, PSO3_BattleCtx_GetPlayerSlotEntry_8021C940, owner, idx, row);
            if (card == 0) continue;
            const u32 d = guest_call(ctx, K_GetData, card);
            const u32 flags = g_u32(ctx, d + CARDDATA_FLAGS);
            const s32 kind = g_s16(ctx, frame + CFRAME_KIND);
            const u32 mask = g_u32(ctx, CURSOR_FLAG_MASK_TABLE + (((u32)kind << 2) & 0xFFFFFFFCu));
            if ((mask & flags) != 0) { ctx->gpr[3] = card; return; }
        }
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x80268FFC  PSO3_TCardCursorFrame_RenderCursorFrame  (64 instructions)
 * r3 = the cursor frame. f1 = 0x803906A8(frame + 0xC4, frame + 0x94). If it is below const(r2-0x3D74) the
 * frame's blink phase (word +0x90 * 0x670) goes through 0x80384780 first and the four corner sprites
 * (frame + 0xC4, +0xD0, +0xDC, +0xE8) are drawn with 0x80226FE8(corner, frame +0x54, style, frame
 * halfword +0x28) with the styles 0x08000001, 0x08000003, 0x08000000 and 0x08000002; otherwise with the plain
 * styles 1, 3, 0 and 2. f1 is left as the callee returned it for the draw calls.
 * ===================================================================================== */
void port_TCardCursorFrame_RenderCursorFrame(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 kind = (u32)g_s16(ctx, self + CFRAME_KIND);
    guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, self + CURSOR_SHOWN0, self + CURSOR_TGT0);
    f_c(ctx, 0, C_CURSOR_NEAR);
    static const u32 corner[4] = { CURSOR_SHOWN0, CURSOR_SHOWN1, CURSOR_SHOWN2, CURSOR_SHOWN3 };
    static const u32 style[4]  = { 1, 3, 0, 2 };
    if (ctx->fpr[1] < ctx->fpr[0]) {
        guest_call(ctx, PSO3_Nj_Sin_80384780, g_u32(ctx, self + CURSOR_TICKS) * 0x670u);
        for (int k = 0; k < 4; k++)
            guest_call(ctx, PSO3_UiText_DrawFont10, self + corner[k], g_u32(ctx, self + CFRAME_STYLE_ARG), 0x08000000u + style[k], kind);
    } else {
        for (int k = 0; k < 4; k++)
            guest_call(ctx, PSO3_UiText_DrawFont10, self + corner[k], g_u32(ctx, self + CFRAME_STYLE_ARG), style[k], kind);
    }
}

/* =====================================================================================
 * 0x802691FC  PSO3_AssistCodeForCard  (24 instructions)
 * r3 = a card id (signed halfword). Returns 0 for -1. Otherwise searches the table of (id, code) halfword
 * pairs at 0x8047DD90 (count: the word at r13-0x6C20) and returns the code (signed) of the first pair with
 * that id, or 0.
 * ===================================================================================== */
void port_AssistCodeForCard(CPUState* ctx)
{
    const s32 id = (s32)(s16)ctx->gpr[3];
    if (id == -1) { ctx->gpr[3] = 0; return; }
    const s32 count = g_s32(ctx, SMALL_DATA(SD_ASSIST_PAIR_COUNT));
    ctx->gpr[3] = 0;
    if (count <= 0) return;
    for (u32 i = 0; i < (u32)count; i++) {
        const u32 a = ASSIST_PAIR_TABLE + 4 * i;
        if (g_s16(ctx, a) == id) { ctx->gpr[3] = (u32)g_s16(ctx, a + 2); return; }
    }
    /* Caelum: a modpack's new card without a pair of its own uses the effect of the stock card it was made from */
    const s32 alias = host_card_alias(id);
    if (alias > 0)
        for (u32 i = 0; i < (u32)count; i++) {
            const u32 a = ASSIST_PAIR_TABLE + 4 * i;
            if (g_s16(ctx, a) == alias) { ctx->gpr[3] = (u32)g_s16(ctx, a + 2); return; }
        }
}
