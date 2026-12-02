/* battle3.c - battle UI batch 3: the card-request / board-view helper layer around the active battle
 * "action list" (0x801E5F88 finds the active list entry that most helpers start from), the pad-input tests
 * of the card request (held / pressed / blocked), the card-effect light colour and effect setters, the
 * defense-card usability marking, and the small card-handle / player-slot accessors.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees go
 * through guest_call (ported or not). None of them touches r14..r31 / f14..f31, so the frame words the
 * original wrote for its saved registers need no code here. */

#include "port.h"

void port_TCardRequestBase_UpdateFadeColor(CPUState* ctx);
void port_TBoardViewHelpers_GetCardLightColor(CPUState* ctx);
void port_TBoardViewHelpers_SetCardEffectB(CPUState* ctx);
void port_TBoardViewHelpers_SetCardEffectA(CPUState* ctx);
void port_CardReq_ExecAction_IsHeldWithStick(CPUState* ctx);
void port_CardReq_ExecAction_IsPressedWithStick(CPUState* ctx);
void port_CardReq_ExecAction_IsInputBlocked(CPUState* ctx);
void port_ActionList_IsInactiveOrDone(CPUState* ctx);
void port_CardReq_ExecAction_GetPadIndex(CPUState* ctx);
void port_ActionList_GetActiveField194(CPUState* ctx);
void port_ActionList_FindActive_Thunk(CPUState* ctx);
void port_ActionPool_FindCard(CPUState* ctx);
void port_ActionList_GetActiveRecord(CPUState* ctx);
void port_CardReq_ExecAction_GetBattleController(CPUState* ctx);
void port_ActionList_FindActive(CPUState* ctx);
void port_CardReq_ExecAction_GetChildState(CPUState* ctx);
void port_CardReq_Defense_MarkUsableDefenses(CPUState* ctx);
void port_CardReq_Defense_MarkUsableDefenseCards(CPUState* ctx);
void port_CardReq_ThrowCard_FlagCursorCard(CPUState* ctx);
void port_TBoardViewHelpers_AdjustCardDisplayFlags(CPUState* ctx);
void port_TBoardViewHelpers_DeductHoveredCardCost(CPUState* ctx);
void port_Battle_GetPlayerName(CPUState* ctx);
void port_CardHandle_GetRecord(CPUState* ctx);
void port_CardHandle_GetSlotOwner(CPUState* ctx);
void port_CardRef_ToCardId(CPUState* ctx);
void port_TCardAeNode_GetBattleController(CPUState* ctx);
void port_Battle_GetPlayerSub8C(CPUState* ctx);
void port_Battle_GetPlayerObjWithThunk(CPUState* ctx);
void port_ActionPool_AdvanceToNextPlayer(CPUState* ctx);
void port_PlayerState_IsIdleAtTarget(CPUState* ctx);

/* ---- callees ---- */
static const u32 K_FindActive        = PSO3_ActionList_FindActive;   /* the active list entry (or 0) */
static const u32 K_GetActiveRecord   = PSO3_ActionList_GetActiveRecord_801E5F24;
static const u32 K_GetCursorId       = PSO3_Card_GetSeatIndex_801DD2DC;   /* (entry) -> the cursor card id */
static const u32 K_GetBattleObj      = PSO3_Obj_Get61A0_80158288;   /* (entry) -> the battle object, or 0 */
static const u32 K_PadBase           = G_BATTLE_CARD_TABLE;   /* per-pad record table, 0x50 bytes each, +0x20 = button state */
static const u32 K_PlayerTable       = G_PLAYER_TABLE;   /* four player object pointers */

/* ---- field offsets ---- */
/* the active list entry (the battle object found by FindActive) */
enum {
    ENTRY_RECORD     = 0x114,   /* the active record (first word = its kind, +0x78 = a flag word) */
    ENTRY_FIELD_194  = 0x194,
    ENTRY_PHASE      = 0x214,   /* < 2 means "not yet in play" */
    ENTRY_SLOT_BLOCK = 0x220,   /* card slot lookup block passed to the defense marking */
    ENTRY_PLAYERS    = 0x250,   /* per-player blocks, PLAYER_BLOCK_STRIDE apart, 0x4C bytes per card */
    ENTRY_FIELD_5F90 = 0x5F90,
};
/* a card request object (this) */
enum {
    CARDREQ_CHILD    = 0x10,    /* child object */
    CARDREQ_FADE_COLOR = 0x14,  /* current colour word */
    CARDREQ_FADE_TARGET = 0x18, /* target colour word */
    CARDREQ_HOVER_INDEX = 0x20, /* hovered card index, 0..15 */
    CARDREQ_HOVER_PLAYER = 0x24 /* hovered card's player, >= 0 */
};
/* the defense board record */
enum {
    BOARD_ENTRIES    = 0x1228,  /* array of 0x24-byte entries */
    BOARD_COUNT      = 0x1738   /* number of entries */
};
/* board entry */
enum {
    BENTRY_SLOT      = 0x1A,    /* assigned slot halfword, -1 = none */
    BENTRY_FLAGS     = 0x20     /* bit 0 = a usable defense was found */
};
/* virtual method offsets (vtable pointer at +8 of the object) */
enum {
    VM_PAD_INDEX     = 0x44,
    VM_BATTLE_CONTROLLER = 0x58,
    VM_CHILD_STATE   = 0x14
};
/* the active record (ENTRY_RECORD) and its card slot / hover records; names as in battle/card_req_3d.c, sys/object_109.c */
enum {
    REC_KIND         = 0x0,     /* first word = the kind of the record (8 is tested) */
    REC_FLAG78       = 0x78,    /* flag word */
    CREC_CARD_ID     = 0x8,     /* s16 card id */
    CREC_FLAGS       = 0xC,     /* flag word, bit 0 = set by FlagCursorCard */
    CREC_COST_BYTE   = 0x17,    /* s8 cost of a card record */
    HOVER_REMAINING  = 0xC      /* hover record: remaining cost */
};
/* an action list node (FindActive walks them) */
enum { ACTNODE_KIND = 0x0, ACTNODE_NEXT = 0xC };
/* board entry stride, card record stride in the entry's player block */
enum { BENTRY_STRIDE = 0x24, CARD_STRIDE = 0x4C, PLAYER_BLOCK_STRIDE = 0x175C };
/* TObjPlayer vtable, player object and player state (same fields as CL_* in battle/battle_battle_hud.c) */
enum {
    OBJ_VTABLE       = 0x18,    /* TObjPlayer: method table */
    OBJ_VT_GET_NAME  = 0x30,    /* method table slot: name of the player */
    PLAYER_BLOCK_8C  = 0x8C,    /* sub-block of a player block */
    CL_PREV_FLAGS    = 0x34,    /* player state: the phase flags last seen */
    CL_PREV_PHASE    = 0x38,    /* the phase last seen */
    CL_PHASE_FLAGS   = 0x40,    /* current phase flags */
    CL_PHASE         = 0x44     /* current phase */
};
/* pad record: 0x50 bytes each in K_PadBase, +0x20 = button state */
enum { PAD_RECORD_SIZE = 0x50, PAD_BUTTON_STATE = 0x20 };
/* button mask bits that the blocked input test suppresses are listed in IsPressedWithStick */

#define VFN8(obj, off) g_u32(ctx, g_u32(ctx, (obj) + 8) + (off))

/* ---- single-precision helpers, the recompiler's own semantics ---- */
static void f_lfs(CPUState* ctx, u32 d, u32 addr) { ctx->fpr[d] = (f64)g_f32(ctx, addr); ctx->ps1[d] = ctx->fpr[d]; }
static void f_c(CPUState* ctx, u32 d, s32 r2off) { f_lfs(ctx, d, CONST_POOL(r2off)); }
static void f_stfs(CPUState* ctx, u32 r, u32 addr) {
    union { f32 f; u32 u; } x; x.f = (f32)ctx->fpr[r]; g_w32(ctx, addr, x.u);
}

/* =====================================================================================
 * 0x801E53B0  PSO3_TCardRequestBase_UpdateFadeColor  (40 instructions)
 * r3 = this. Finds the active entry (0x801E6070 is run first, then FindActive). If there is an entry with a battle
 * object whose test 0x802195F4(object, 0x801EB3B0(entry)) fails and whose word at +0x214 is >= 2, the colour word at
 * this+0x14 is faded with 0x80228724(colour, this+0x18, factor) using the full this+0x18 word; in every other case
 * (no entry, no object, test passed, or +0x214 < 2) the fade uses only the low 24 bits of this+0x18.
 * The factor is the float constant at r2-0x47FC. The result is stored back at this+0x14.
 * ===================================================================================== */
void port_TCardRequestBase_UpdateFadeColor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TCardRequestBase2_NopSlot7, self);
    const u32 ent = guest_call(ctx, K_FindActive, self);
    int full = 0;
    if (ent != 0) {
        const u32 obj = guest_call(ctx, K_GetBattleObj, ent);
        int pass = 0;
        if (obj != 0) {
            const u32 v = guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, ent);
            pass = guest_call(ctx, PSO3_BattleHud_IsSetPhaseReady, obj, v) != 0;
        }
        if (!pass && g_u32(ctx, ent + ENTRY_PHASE) >= 2) full = 1;
    }
    /* fade the current colour towards the target; only the low 24 bits (no alpha) unless the entry is in play */
    const u32 colour = g_u32(ctx, self + CARDREQ_FADE_COLOR);
    u32 arg = g_u32(ctx, self + CARDREQ_FADE_TARGET);
    if (!full) arg &= 0x00FFFFFFu;
    f_c(ctx, 1, -0x47FC);
    const u32 r = guest_call(ctx, PSO3_Color_LerpARGB_80228724, colour, arg);
    g_w32(ctx, self + CARDREQ_FADE_COLOR, r);
    ctx->gpr[3] = r;
}

/* the selector shared by the three effect functions below: the original derives it from the type byte (+1) of the
 * looked-up record, but every path ends with -1 (the "use the card's own index" marker), so the specific branch is
 * never taken. */
static s32 effect_selector(void) { return -1; }

/* =====================================================================================
 * 0x801E55B8  PSO3_TBoardViewHelpers_GetCardLightColor  (54 instructions)
 * r3 = this, r4 = out (three floats), r5 = card index. Looks the card up in the active entry (0x801EF508), gets the
 * battle object (0x80158288), clears the three out floats to the constant at r2-0x4800 and, when there is a battle
 * object, returns 0x8021A58C(object, out, index) (the specific-colour attempt is dead code in the original: its
 * selector is always -1). Without a battle object returns 0.
 * ===================================================================================== */
void port_TBoardViewHelpers_GetCardLightColor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], out = ctx->gpr[4], idx = ctx->gpr[5];
    const u32 h = guest_call(ctx, K_FindActive, self);
    const u32 obj = guest_call(ctx, K_GetBattleObj, h);
    const u32 h2 = guest_call(ctx, K_FindActive, self);
    const u32 p = guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, h2, idx);
    s32 sel = -1;
    if (p != 0) sel = effect_selector();
    f_c(ctx, 0, -0x4800);
    f_stfs(ctx, 0, out);
    f_stfs(ctx, 0, out + 4);
    f_stfs(ctx, 0, out + 8);
    if (obj == 0) { ctx->gpr[3] = 0; return; }
    if (sel != -1 && guest_call(ctx, PSO3_TCAeFrm_DrawSlotIfOwnerA, obj, out, (u32)sel) != 0) { ctx->gpr[3] = 1; return; }
    ctx->gpr[3] = guest_call(ctx, PSO3_TCAeFrm_DrawSlotIfOwnerA, obj, out, idx);
}

/* =====================================================================================
 * 0x801E5690  PSO3_TBoardViewHelpers_SetCardEffectB  (49 instructions)
 * r3 = this, r4 = value, r5 = card index. Looks the card up in the active entry (0x801EF508) and takes the battle
 * object of the active entry; with an object returns 0x8021A50C(object, value, index), else 0 (the specific branch
 * is dead code: its selector is always -1).
 * ===================================================================================== */
void port_TBoardViewHelpers_SetCardEffectB(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], val = ctx->gpr[4], idx = ctx->gpr[5];
    const u32 h = guest_call(ctx, K_FindActive, self);
    const u32 p = guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, h, idx);
    const u32 h2 = guest_call(ctx, K_FindActive, self);
    const u32 obj = guest_call(ctx, K_GetBattleObj, h2);
    s32 sel = -1;
    if (p != 0) sel = effect_selector();
    if (obj == 0) { ctx->gpr[3] = 0; return; }
    if (sel != -1 && guest_call(ctx, PSO3_TCAeFrm_DrawSlotIfOwnerB, obj, val, (u32)sel) != 0) { ctx->gpr[3] = 1; return; }
    ctx->gpr[3] = guest_call(ctx, PSO3_TCAeFrm_DrawSlotIfOwnerB, obj, val, idx);
}

/* =====================================================================================
 * 0x801E5754  PSO3_TBoardViewHelpers_SetCardEffectA  (50 instructions)
 * r3 = this, r4 = value, r5 = card index. Same as SetCardEffectB but ending in 0x8021A48C(object, value, index).
 * ===================================================================================== */
void port_TBoardViewHelpers_SetCardEffectA(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], val = ctx->gpr[4], idx = ctx->gpr[5];
    const u32 h = guest_call(ctx, K_FindActive, self);
    const u32 obj = guest_call(ctx, K_GetBattleObj, h);
    const u32 h2 = guest_call(ctx, K_FindActive, self);
    const u32 p = guest_call(ctx, PSO3_Card_FindSlotByIdOffset220, h2, idx);
    s32 sel = -1;
    if (p != 0) sel = effect_selector();
    if (obj == 0) { ctx->gpr[3] = 0; return; }
    if (sel != -1 && guest_call(ctx, PSO3_TCAeFrm_DrawSlotIfOwnerC, obj, val, (u32)sel) != 0) { ctx->gpr[3] = 1; return; }
    ctx->gpr[3] = guest_call(ctx, PSO3_TCAeFrm_DrawSlotIfOwnerC, obj, val, idx);
}

/* =====================================================================================
 * 0x801E598C  PSO3_CardReq_ExecAction_IsHeldWithStick  (37 instructions)
 * r3 = this, r4 = button mask. Returns 0 when the active entry has a battle object for which 0x802195F4(object, 0)
 * is nonzero. Otherwise returns 1 if the button mask is held on this request's pad (virtual +0x44 of this gives the
 * pad number; 0x800CA71C tests the pad record at 0x804A2918 + pad * 0x50 + 0x20), else 0.
 * ===================================================================================== */
void port_CardReq_ExecAction_IsHeldWithStick(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], btn = ctx->gpr[4];
    const u32 ent = guest_call(ctx, K_FindActive, self);
    if (ent != 0) {
        const u32 obj = guest_call(ctx, K_GetBattleObj, ent);
        if (obj != 0 && guest_call(ctx, PSO3_BattleHud_IsSetPhaseReady, obj, 0u) != 0) { ctx->gpr[3] = 0; return; }
    }
    /* ask the pad record of this request's pad whether the button is held */
    const u32 pad = guest_call(ctx, VFN8(self, VM_PAD_INDEX), self);
    const u32 r = guest_call(ctx, PSO3_Pad_IsHeldWithStickB, K_PadBase + pad * PAD_RECORD_SIZE + PAD_BUTTON_STATE, btn);
    ctx->gpr[3] = r != 0;
}

/* =====================================================================================
 * 0x801E5B38  PSO3_CardReq_ExecAction_IsPressedWithStick  (94 instructions)
 * r3 = this, r4 = button mask, r5 = "newly pressed" flag, r6 = value for the blocked test. Returns 0 when the
 * action list is inactive or done (0x801E5D88(this, 0)). If the input is blocked (0x801E5CB0(this, r6)) and the
 * mask is one of 2, 4, 0x10, 0x20, 0x40, 0x80, 0x400, 0x10000, 0x20000 it returns 0. Otherwise it asks the pad record
 * (pad number from virtual +0x44) either whether the button was newly pressed (0x800CA5DC, flag set) or is held
 * (0x800CA61C, flag clear); when the answer is yes it runs 0x801E5D5C(this) and returns 1, else returns 0.
 * ===================================================================================== */
void port_CardReq_ExecAction_IsPressedWithStick(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], btn = ctx->gpr[4], flag = ctx->gpr[5], x = ctx->gpr[6];
    if (guest_call(ctx, PSO3_ActionList_IsInactiveOrDone, self, 0u) != 0) { ctx->gpr[3] = 0; return; }
    if (guest_call(ctx, PSO3_CardReq_ExecAction_IsInputBlocked, self, x) != 0) {
        switch ((s32)btn) {
        case 2: case 4: case 0x10: case 0x20: case 0x40: case 0x80: case 0x400: case 0x10000: case 0x20000:
            ctx->gpr[3] = 0; return;
        default: break;
        }
    }
    const u32 pad = guest_call(ctx, VFN8(self, VM_PAD_INDEX), self);
    const u32 rec = K_PadBase + pad * PAD_RECORD_SIZE + PAD_BUTTON_STATE;
    const u32 r = guest_call(ctx, flag != 0 ? PSO3_Pad_IsPressedWithStick : PSO3_Pad_IsPressedWithStickB, rec, btn);
    if (r != 0) {
        guest_call(ctx, PSO3_CardReq_ExecAction_PokeActiveAction, self);
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
}

/* =====================================================================================
 * 0x801E5CB0  PSO3_CardReq_ExecAction_IsInputBlocked  (43 instructions)
 * r3 = this, r4 = flag. Takes the cursor player slot of the active entry (0x801DD2DC) and the player object of that
 * slot from the table at 0x804D6C30. If the object exists and 0x8022BB14(object) is nonzero, or (flag is 0 and
 * 0x8030CCA4(0) is nonzero), the answer is 1. Otherwise, in an online game (0x8022D79C) it asks whether the local
 * slot (0x8022C664) has a chat target (0x802EA3A4) that is busy (0x802EA6A8): answer 1 if so. Else 0.
 * ===================================================================================== */
void port_CardReq_ExecAction_IsInputBlocked(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 ent = guest_call(ctx, K_FindActive, self);
    const s32 slot = (s16)guest_call(ctx, K_GetCursorId, ent);
    const u32 pl = g_u32(ctx, K_PlayerTable + (((u32)slot << 2) & 0xFFFFFFFCu));
    if (pl != 0) {
        if (guest_call(ctx, PSO3_Object_Get30Bit0, pl) != 0) { ctx->gpr[3] = 1; return; }
        if (flag == 0 && guest_call(ctx, PSO3_Global_Check3a98Positive, 0u) != 0) { ctx->gpr[3] = 1; return; }
    }
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0) {
        const s32 mine = (s16)guest_call(ctx, PSO3_Battle_GetLocalPlayerIndex);
        const u32 t = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, (u32)mine);
        if (t != 0 && guest_call(ctx, PSO3_ChatTarget_IsBusy, t) != 0) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}

/* =====================================================================================
 * 0x801E5D88  PSO3_ActionList_IsInactiveOrDone  (26 instructions)
 * r3 = this, r4 = value. Returns 1 when there is no active entry, no battle object, or 0x802195F4(object, value) is
 * nonzero, or the entry's word at +0x214 is below 2; else 0.
 * ===================================================================================== */
void port_ActionList_IsInactiveOrDone(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], v = ctx->gpr[4];
    const u32 ent = guest_call(ctx, K_FindActive, self);
    u32 res = 1;
    if (ent != 0) {
        const u32 obj = guest_call(ctx, K_GetBattleObj, ent);
        if (obj != 0 && guest_call(ctx, PSO3_BattleHud_IsSetPhaseReady, obj, v) == 0 && g_u32(ctx, ent + ENTRY_PHASE) >= 2)
            res = 0;
    }
    ctx->gpr[3] = res;
}

/* =====================================================================================
 * 0x801E5DF0  PSO3_CardReq_ExecAction_GetPadIndex  (12 instructions)
 * r3 = this. Returns virtual method +0x44 (the pad number) of the active entry.
 * ===================================================================================== */
void port_CardReq_ExecAction_GetPadIndex(CPUState* ctx)
{
    const u32 ent = guest_call(ctx, K_FindActive, ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, VFN8(ent, VM_PAD_INDEX), ent);
}

/* =====================================================================================
 * 0x801E5E20  PSO3_ActionList_GetActiveField194  (13 instructions)
 * r3 = this. Returns the address of the active entry's field +0x194, or 0 without an active entry.
 * ===================================================================================== */
void port_ActionList_GetActiveField194(CPUState* ctx)
{
    const u32 ent = guest_call(ctx, K_FindActive, ctx->gpr[3]);
    ctx->gpr[3] = ent ? ent + ENTRY_FIELD_194 : 0;
}

/* =====================================================================================
 * 0x801E5E54  PSO3_ActionList_FindActive_Thunk  (13 instructions)
 * r3 = this. Returns the address of the active entry's field +0x5F90, or 0 without an active entry.
 * ===================================================================================== */
void port_ActionList_FindActive_Thunk(CPUState* ctx)
{
    const u32 ent = guest_call(ctx, K_FindActive, ctx->gpr[3]);
    ctx->gpr[3] = ent ? ent + ENTRY_FIELD_5F90 : 0;
}

/* =====================================================================================
 * 0x801E5ED8  PSO3_ActionPool_FindCard  (19 instructions)
 * r3 = this, r4 / r5 = the search values. Returns 0x801EF5EC(active entry, r4, r5), or 0 without an active entry.
 * ===================================================================================== */
void port_ActionPool_FindCard(CPUState* ctx)
{
    const u32 a4 = ctx->gpr[4], a5 = ctx->gpr[5];
    const u32 ent = guest_call(ctx, K_FindActive, ctx->gpr[3]);
    ctx->gpr[3] = ent ? guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_801EF5EC, ent, a4, a5) : 0;
}

/* =====================================================================================
 * 0x801E5F24  PSO3_ActionList_GetActiveRecord  (13 instructions)
 * r3 = this. Returns the address of the active entry's record at +0x114, or 0 without an active entry.
 * ===================================================================================== */
void port_ActionList_GetActiveRecord(CPUState* ctx)
{
    const u32 ent = guest_call(ctx, K_FindActive, ctx->gpr[3]);
    ctx->gpr[3] = ent ? ent + ENTRY_RECORD : 0;
}

/* =====================================================================================
 * 0x801E5F58  PSO3_CardReq_ExecAction_GetBattleController  (12 instructions)
 * r3 = this. Returns virtual method +0x58 (the battle controller) of the active entry.
 * ===================================================================================== */
void port_CardReq_ExecAction_GetBattleController(CPUState* ctx)
{
    const u32 ent = guest_call(ctx, K_FindActive, ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, VFN8(ent, VM_BATTLE_CONTROLLER), ent);
}

/* =====================================================================================
 * 0x801E5F88  PSO3_ActionList_FindActive  (9 instructions)
 * r3 = the head of a linked list (next pointer at +0xC). Returns the first node whose first word is 1, or 0.
 * ===================================================================================== */
void port_ActionList_FindActive(CPUState* ctx)
{
    u32 p = ctx->gpr[3];
    while (p != 0 && g_s32(ctx, p + ACTNODE_KIND) != 1) p = g_u32(ctx, p + ACTNODE_NEXT);
    ctx->gpr[3] = p;
}

/* =====================================================================================
 * 0x801E5FAC  PSO3_CardReq_ExecAction_GetChildState  (20 instructions)
 * r3 = this. Returns virtual method +0x14 of the child object at this+0x10, or 0 when there is no child.
 * ===================================================================================== */
void port_CardReq_ExecAction_GetChildState(CPUState* ctx)
{
    const u32 child = g_u32(ctx, ctx->gpr[3] + CARDREQ_CHILD);
    ctx->gpr[3] = child ? guest_call(ctx, VFN8(child, VM_CHILD_STATE), child) : 0;
}

/* BoardEntry fields (named in readability round 3). */
enum {
    BENTRY_FIRST_CARD = 0x18,   /* s16 first card id passed to CanUseDefense */
};

/* =====================================================================================
 * 0x801E638C  PSO3_CardReq_Defense_MarkUsableDefenses  (50 instructions)
 * r3 = the board record, r4 / r5 = values passed on. For each of the board's entries (count at +0x1738, 0x24 bytes
 * each from +0x1228) that has no assigned slot yet (halfword +0x1A == -1): tries the defense kinds 1..6; for the
 * first kind whose record (0x801EF58C(kind, r4, r5)) passes the check 0x801E6704(entry+0x18, record+8, entry+0,
 * r4, r5, record+0x17, 0, 0) it sets bit 0 of the entry's flags (+0x20) and goes to the next entry.
 * ===================================================================================== */
void port_CardReq_Defense_MarkUsableDefenses(CPUState* ctx)
{
    const u32 base = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    /* for each board entry without a slot, find the first defense kind (1..6) that can be used */
    for (s32 i = 0, off = 0; i < g_s32(ctx, base + BOARD_COUNT); i++, off += BENTRY_STRIDE) {
        const u32 e = base + (u32)off + BOARD_ENTRIES;
        for (u32 kind = 1; (s32)kind < 7; kind++) {
            const u32 rec = guest_call(ctx, PSO3_CardSlotRec_Get_801EF58C, kind, a, b);
            if (rec == 0 || g_s16(ctx, e + BENTRY_SLOT) != -1) continue;
            const u32 ok = guest_call(ctx, PSO3_CardReq_Defense_CanUseDefense, (u32)g_s16(ctx, e + BENTRY_FIRST_CARD), (u32)g_s16(ctx, rec + CREC_CARD_ID),
                                      (u32)g_s16(ctx, e + 0), a, b, rec + CREC_COST_BYTE, 0u, 0u);
            if (ok != 0) {
                g_w32(ctx, e + BENTRY_FLAGS, g_u32(ctx, e + BENTRY_FLAGS) | 1u);
                break;
            }
        }
    }
}

/* =====================================================================================
 * 0x801E6454  PSO3_CardReq_Defense_MarkUsableDefenseCards  (20 instructions)
 * r3 = this, r4 = the board record. Marks the usable defenses of the board (0x801E638C) using the cursor card id of
 * the active entry and the active entry's field at +0x220.
 * ===================================================================================== */
void port_CardReq_Defense_MarkUsableDefenseCards(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], board = ctx->gpr[4];
    const u32 ent = guest_call(ctx, K_FindActive, self);
    const u32 ent2 = guest_call(ctx, K_FindActive, self);
    const s32 id = (s16)guest_call(ctx, K_GetCursorId, ent2);
    guest_call(ctx, PSO3_CardReq_Defense_MarkUsableDefenses, board, (u32)id, ent + ENTRY_SLOT_BLOCK);
}

/* =====================================================================================
 * 0x801E7868  PSO3_CardReq_ThrowCard_FlagCursorCard  (27 instructions)
 * r3 = this, r4 = a card slot record. Gets the cursor card id (0x801DD2DC of the active entry) and the battle
 * controller (virtual +0x58 of this); when 0x802745F0(controller, id, record halfword +8) is nonzero it sets bit 0 of
 * the record's flag word at +0xC.
 * ===================================================================================== */
void port_CardReq_ThrowCard_FlagCursorCard(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 ent = guest_call(ctx, K_FindActive, self);
    const u32 id = guest_call(ctx, K_GetCursorId, ent);
    const u32 ctl = guest_call(ctx, VFN8(self, VM_BATTLE_CONTROLLER), self);
    if (guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_Thunk, ctl, id, (u32)g_s16(ctx, rec + CREC_CARD_ID)) != 0)
        g_w32(ctx, rec + CREC_FLAGS, g_u32(ctx, rec + CREC_FLAGS) | 1u);
}

/* =====================================================================================
 * 0x801E81A8  PSO3_TBoardViewHelpers_AdjustCardDisplayFlags  (39 instructions)
 * r3 = this, r4 = card slot, r5 = pointer to a display flag word. If the slot is the cursor card of the active entry
 * and the active record's word at +0x78 is nonzero and the flags intersect 0x3000E, bit 4 (0x10) is set. Then, when
 * the active record's first word is 8, the flags get 0x18003 set.
 * ===================================================================================== */
void port_TBoardViewHelpers_AdjustCardDisplayFlags(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4], fl = ctx->gpr[5];
    const u32 ent = guest_call(ctx, K_FindActive, self);
    const s32 cur = (s16)guest_call(ctx, K_GetCursorId, ent);
    if ((s32)slot == cur) {
        const u32 rec = guest_call(ctx, K_GetActiveRecord, self);
        if (g_s32(ctx, rec + REC_FLAG78) != 0) {
            const u32 f = g_u32(ctx, fl);
            if ((f & 0x3000Eu) != 0) g_w32(ctx, fl, f | 0x10u);
        }
    }
    const u32 rec2 = guest_call(ctx, K_GetActiveRecord, self);
    if (g_s32(ctx, rec2 + REC_KIND) == 8)
        g_w32(ctx, fl, g_u32(ctx, fl) | 0x18003u);
}

/* =====================================================================================
 * 0x801E8244  PSO3_TBoardViewHelpers_DeductHoveredCardCost  (41 instructions)
 * r3 = this, r4 = a hover record (+0 card slot, +0xC remaining cost). When the record's slot is the cursor card of the
 * active entry and this->+0x24 (player, >= 0) and this->+0x20 (card index, 0..15) are valid, finds the card's
 * record in the active entry (+0x250 + player * 0x175C + index * 0x4C); the byte at +0x17 of it (signed) is
 * deducted from the record's remaining cost unless that would go negative.
 * ===================================================================================== */
void port_TBoardViewHelpers_DeductHoveredCardCost(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 ent = guest_call(ctx, K_FindActive, self);
    const s32 cur = (s16)guest_call(ctx, K_GetCursorId, ent);
    if (g_s32(ctx, rec) != cur) return;
    const s32 player = g_s32(ctx, self + CARDREQ_HOVER_PLAYER), idx = g_s32(ctx, self + CARDREQ_HOVER_INDEX);
    if (player < 0 || idx < 0 || idx >= 0x10) return;
    const u32 ent2 = guest_call(ctx, K_FindActive, self);
    const u32 card = ent2 + (u32)player * PLAYER_BLOCK_STRIDE + (u32)idx * CARD_STRIDE + ENTRY_PLAYERS;
    if (card == 0) return;
    /* deduct the card's cost byte from the remaining cost unless it would go negative */
    const s32 left = g_s32(ctx, rec + HOVER_REMAINING) - g_s8(ctx, card + CREC_COST_BYTE);
    if (left >= 0) g_w32(ctx, rec + HOVER_REMAINING, (u32)left);
}

/* =====================================================================================
 * 0x801E9724  PSO3_Battle_GetPlayerName  (35 instructions)
 * r3 = player slot. Looks up the slot's lobby record (0x8022C75C of the signed halfword). The name is 0x802EA8F8(chat
 * target) when the slot has a chat target (0x802EA3A4), else the TObjPlayer of the slot's (0x800D7910) virtual +0x30
 * (vtable at +0x18) or 0. If the lobby record exists and its signed byte +7 is nonzero, the answer is instead the
 * fixed string at r2-0x47A0.
 * ===================================================================================== */
void port_Battle_GetPlayerName(CPUState* ctx)
{
    const u32 slot = ctx->gpr[3];
    const u32 rec = guest_call(ctx, PSO3_Battle_GetPlayerBlock38_8022C75C, (u32)(s32)(s16)slot);
    u32 name;
    const u32 t = guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, slot);
    if (t != 0) {
        name = guest_call(ctx, PSO3_PlayerBattleCtx_GetName, t);
    } else {
        const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
        if (p != 0) name = guest_call(ctx, g_u32(ctx, g_u32(ctx, p + OBJ_VTABLE) + OBJ_VT_GET_NAME), p);
        else name = 0;
    }
    if (rec != 0 && g_s8(ctx, rec + 7) != 0) name = G_STR_COM;
    ctx->gpr[3] = name;
}

/* =====================================================================================
 * 0x801E97B0  PSO3_CardHandle_GetRecord  (16 instructions)
 * r3 = a card handle. Returns 0x801E97F0(card id of the handle, slot owner of the handle).
 * ===================================================================================== */
void port_CardHandle_GetRecord(CPUState* ctx)
{
    const u32 h = ctx->gpr[3];
    const s32 owner = (s16)guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, h);
    const u32 id = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, h);
    ctx->gpr[3] = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, id, (u32)owner);
}

/* =====================================================================================
 * 0x801E9B7C  PSO3_CardHandle_GetSlotOwner  (24 instructions)
 * r3 = a card handle (signed halfword; -1 = none). Returns -1 for none. The top nibble of the handle (bits 12..15)
 * is the owner + 1: 1..4 gives owner 0..3, any other nonzero value gives -1, and 0 means "look it up" (0x80230910).
 * ===================================================================================== */
void port_CardHandle_GetSlotOwner(CPUState* ctx)
{
    const u32 h = ctx->gpr[3];
    const s32 v = (s16)h;
    if (v == -1) { ctx->gpr[3] = (u32)-1; return; }
    const u32 nib = ((u32)v >> 12) & 0xFu;
    if (nib == 0) { ctx->gpr[3] = guest_call(ctx, PSO3_CardHandle_GetPlayerIndex_80230910, h, 0u); return; }
    if (nib >= 1 && nib <= 4) ctx->gpr[3] = (u32)(s32)(s16)(nib - 1);
    else ctx->gpr[3] = (u32)-1;
}

/* =====================================================================================
 * 0x801E9C00  PSO3_CardRef_ToCardId  (21 instructions)
 * r3 = a card handle (signed halfword; -1 = none). Returns -1 for none. A handle with a nonzero top nibble holds the
 * card id in its low 12 bits (ids >= 1000 give -1); a handle with a zero nibble is looked up with 0x8022C7E0.
 * ===================================================================================== */
void port_CardRef_ToCardId(CPUState* ctx)
{
    const u32 h = ctx->gpr[3];
    const s32 v = (s16)h;
    if (v == -1) { ctx->gpr[3] = (u32)-1; return; }
    if ((((u32)v >> 12) & 0xFu) == 0) { ctx->gpr[3] = guest_call(ctx, PSO3_CardRef_ToDeckCardId, h, (u32)v); return; }
    const u32 id = (u32)v & 0xFFFu;
    ctx->gpr[3] = (s32)id >= 0x3E8 ? (u32)-1 : (u32)(s32)(s16)id;
}

/* =====================================================================================
 * 0x801E9CC8  PSO3_TCardAeNode_GetBattleController  (8 instructions)
 * Tail-forwards its arguments to 0x8022B82C and returns its result.
 * ===================================================================================== */
void port_TCardAeNode_GetBattleController(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_GetBattleController4414_8022B82C, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
}

/* =====================================================================================
 * 0x801E9CE8  PSO3_Battle_GetPlayerSub8C  (22 instructions)
 * r3 = player slot (signed halfword). If 0x801EB9E4(slot) is nonzero returns the address +0x8C inside that slot's
 * player object (table at 0x804D6C30), else 0.
 * ===================================================================================== */
void port_Battle_GetPlayerSub8C(CPUState* ctx)
{
    const u32 slot = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Battle_IsPlayerActive_801EB9E4, (u32)(s32)(s16)slot) != 0) {
        const u32 pl = g_u32(ctx, K_PlayerTable + ((((u32)(s32)(s16)slot) << 2) & 0xFFFFFFFCu));
        ctx->gpr[3] = pl + PLAYER_BLOCK_8C;
    } else {
        ctx->gpr[3] = 0;
    }
}

/* =====================================================================================
 * 0x801E9DA0  PSO3_Battle_GetPlayerObjWithThunk  (18 instructions)
 * For each player number 0..3: gets the player object (0x801EC080) and, when there is one, advances it to its
 * next position (0x801E9DE8).
 * ===================================================================================== */
void port_Battle_GetPlayerObjWithThunk(CPUState* ctx)
{
    for (u32 i = 0; i < 4; i++) {
        const u32 p = guest_call(ctx, PSO3_Battle_GetPlayerObj_801EC080, i);
        if (p != 0) guest_call(ctx, PSO3_ActionPool_AdvanceToNextPlayer, p);
    }
}

/* =====================================================================================
 * 0x801E9DE8  PSO3_ActionPool_AdvanceToNextPlayer  (10 instructions)
 * r3 = a player state. Returns 0x801EA198(state, state+0x44, state+0x40).
 * ===================================================================================== */
void port_ActionPool_AdvanceToNextPlayer(CPUState* ctx)
{
    const u32 p = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_ActionPool_FindNextActablePlayer, p, p + CL_PHASE, p + CL_PHASE_FLAGS);
}

/* =====================================================================================
 * 0x801E9E10  PSO3_PlayerState_IsIdleAtTarget  (26 instructions)
 * r3 = a player state. Returns 0 when 0x801E9E78(state) is nonzero; otherwise 1 if the position words (+0x34, +0x38)
 * equal the target words (+0x40, +0x44), else 0.
 * ===================================================================================== */
void port_PlayerState_IsIdleAtTarget(CPUState* ctx)
{
    const u32 s = ctx->gpr[3];
    if (guest_call(ctx, PSO3_PlayerState_HasPendingMove, s) != 0) { ctx->gpr[3] = 0; return; }
    ctx->gpr[3] = (g_s32(ctx, s + CL_PREV_FLAGS) == g_s32(ctx, s + CL_PHASE_FLAGS) && g_s32(ctx, s + CL_PREV_PHASE) == g_s32(ctx, s + CL_PHASE));
}
