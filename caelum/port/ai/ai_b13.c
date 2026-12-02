/* ai_b13.c - readable ports of thirteen AI-planner functions (draft ai_b13).
 *
 *   0x8026B2BC  PSO3_AI_LoadAIPrmFile                 loads the AIPrm weight file by its fixed name
 *   0x8026B2E4  PSO3_AI_LoadWeightFileByName          frees the old weight blob, reads a file into a new one
 *   0x8026B370  PSO3_AI_ReloadWeightFile              drops the weight blob and loads it again
 *   0x8026C57C  PSO3_AI_CreateWeightHandle            builds the 4 per-seat weight handles
 *   0x8026C610  PSO3_AI_NotifySeat                    virtual call on one seat's weight handle
 *   0x8026C6B0  PSO3_AI_LoadTalkAndChains             creates the weight handle set, loads talk/chain tables
 *   0x8026D58C  PSO3_AI_RefreshCounts                 re-reads the live-card count and the two validity flags
 *   0x8026D60C  PSO3_AI_QuickAction_PlanFromRuler     sets the quick-action delay (30 or 150 frames)
 *   0x8026D764  PSO3_AI_WeightForCardEntry            weight (score) of one card-entry candidate
 *   0x8026D944  PSO3_AI_ScoreCandidateAction          scores, picks and commits the quick-action candidates
 *   0x8026E098  PSO3_AI_PhaseEnter_QuickAction        runs the quick-action phase steps
 *   0x8026E0EC  PSO3_AI_PhaseTick_QuickAction         per-frame tick of the quick-action phase
 *   0x8026EA9C  PSO3_AI_ScoreHunter_TargetPriority_27_36  Hunters per-card target priority (weights 0x27..0x36)
 *
 * All of them work on the game's own memory (see port.h). "ai" is the AI context object; its
 * field offsets are named below.
 */
#include "port.h"

/* ---- game functions called (addresses of the recompiled originals) ---- */
static const u32 K_TObject_Ctor         = PSO3_TObject_Ctor_80134A60; /* (this) */
static const u32 K_Heap_Alloc           = PSO3_Heap_Alloc_80134514; /* (size) -> block or 0 */
static const u32 K_SysFreeIfNotNull     = PSO3_SysFreeIfNotNull_8002C674; /* (block) */
static const u32 K_SysAlloc2            = PSO3_SysAlloc2_8002C6BC; /* (size) -> block */
static const u32 K_File_GetSize         = PSO3_File_GetSize_8004D4B4; /* (name) -> size   (disc/file layer) */
static const u32 K_File_Read            = PSO3_File_Read_8004D528; /* (name, buffer) -> result (disc/file layer) */
static const u32 K_WeightHandle_Create  = PSO3_AI_WeightHandle_Create; /* (block, owner, seat) -> handle */
static const u32 K_AITalk_Load          = PSO3_AITalk_Load;
static const u32 K_AIChain_Load         = PSO3_AIChain_Load;
static const u32 K_ComboTable_GetEntry  = PSO3_ComboTable_GetEntry; /* (index) */
static const u32 K_AI_LoadAIPrmFile     = PSO3_AI_LoadAIPrmFile;
static const u32 K_AI_ReloadWeightFile  = PSO3_AI_ReloadWeightFile;
static const u32 K_AI_GetWeight         = PSO3_AI_GetWeight; /* (weights table, id) -> s16 weight */
static const u32 K_AI_IsEnabled         = PSO3_AI_IsEnabled; /* (ai) -> ai[0x38] */
static const u32 K_ActionList_GetActiveField194 = PSO3_ActionList_GetActiveField194_801E5E20; /* () -> pointer to the active action's record, or 0 */
static const u32 K_CardHandle_GetPlayerIndex_b = PSO3_CardHandle_GetPlayerIndex_b; /* (card id) -> seat */
static const u32 K_Battle_GetPlayerObj  = PSO3_Battle_GetPlayerObj_801EC080; /* (seat) -> player object or 0 */
static const u32 K_TCardRuler_Get24     = PSO3_TCardRuler_Get24; /* (ruler) -> ruler[0x24] */
static const u32 K_Object_Get78Bit0     = PSO3_Object_Get78Bit0; /* (obj) -> bit 0 of obj[0x78] (as written by the original) */
static const u32 K_CountLiveCards       = PSO3_AI_Sim_CountLiveCards; /* (battle, player) -> count */
static const u32 K_Card_ValidateSet     = PSO3_Card_ValidateSet_Thunk; /* (battle, cards[]) */
static const u32 K_Card_CanMove         = PSO3_Card_CanMove_Thunk; /* (battle, slot) */
static const u32 K_TCardRulerStat_CreateAndSnapshot = PSO3_TCardRulerStat_CreateAndSnapshot_Thunk;
static const u32 K_Battle_SumPlayerCardStats = PSO3_Battle_SumPlayerCardStats;
static const u32 K_TeamSlots_RemoveAndMove = PSO3_TeamSlots_RemoveAndMove;
static const u32 K_AI_ScoreCandidateAction = PSO3_AI_ScoreCandidateAction;
static const u32 K_AI_QuickAction_PlanFromRuler = PSO3_AI_QuickAction_PlanFromRuler;
static const u32 K_Object_MarkForDelete_Thunk9 = PSO3_Object_MarkForDelete_Thunk9;
static const u32 K_AI_PhaseEnter_QuickAction = PSO3_AI_PhaseEnter_QuickAction;
static const u32 K_FindCardEntry        = PSO3_BattleCtx_FindCardEntry; /* (battle ctx, card id) -> entry ptr or 0 */
static const u32 K_TeamSlots_FindIndexById = PSO3_TeamSlots_FindIndexById; /* (battle ctx, card id) -> s16 index or -1 */
static const u32 K_Table_GetSlot2c      = PSO3_Table_GetSlot2c; /* (battle ctx, player) -> player's card table or 0 */
static const u32 K_AbilityCtx_GetRecordById_Thunk4 = PSO3_AbilityCtx_GetRecordById_Thunk4; /* (battle ctx, card id) -> 0/1 */
static const u32 K_ActionCtx_PrepareExec = PSO3_ActionCtx_PrepareExec_801E50A4; /* (action ctx) */
static const u32 K_Plan_ComputeActionCost = PSO3_Plan_ComputeActionCost; /* (battle ctx, action ctx, 0, 0) -> cost */
static const u32 K_Table_GetSubByte3    = PSO3_Table_GetSubByte3; /* (battle ctx, player) -> s8 (or -1) */
static const u32 K_StatusSlot_EvalConditionByHandles = PSO3_StatusSlot_EvalConditionByHandles_802788F0; /* (ctx, card, h1, h0, -1, -1) */
static const u32 K_Action_CheckLegal    = PSO3_Action_CheckLegal; /* (battle ctx, action ctx) */
static const u32 K_CardRef_ToDeckCardIdFromTable = PSO3_CardRef_ToDeckCardIdFromTable; /* (ai, card a, card b) -> -1/0/1 */
static const u32 K_CardHandle_IsPlayerSlotLive = PSO3_CardHandle_IsPlayerSlotLive; /* (battle ctx, card) - also clears flags */
static const u32 K_Battle_IsPlayerSlotLive_ThunkB = PSO3_Battle_IsPlayerSlotLive_ThunkB; /* (battle ctx, player, cost) - subtracts cost */
static const u32 K_Battle_FindCardSlotAnyPlayer = PSO3_Battle_FindCardSlotAnyPlayer; /* (card id) -> slot ptr or 0 */
static const u32 K_CardTable_GetRecordById_Thunk = PSO3_CardTable_GetRecordById_Thunk_8022C7C0; /* (card id) -> card record */
static const u32 K_GetCardSlot          = PSO3_AI_Sim_GetCardSlot; /* (battle, player, index) -> card slot ptr */
static const u32 K_PlayerIsTeamZero     = PSO3_AI_Sim_PlayerIsTeamZero; /* (battle, player) -> 0/1 */
static const u32 K_GetPlayerTeam        = PSO3_AI_Sim_GetPlayerTeam; /* (battle, player) -> team */
static const u32 K_GetPlayerField28     = PSO3_AI_Sim_GetPlayerField28; /* (battle, player) -> field +0x28 */
static const u32 K_GridDistance         = PSO3_AI_GridDistance; /* (x1, y1, x2, y2) -> distance */
static const u32 K_GridRegion_Init      = PSO3_GridRegion_Init;
static const u32 K_GridRegion_BuildRadius = PSO3_GridRegion_BuildRadius;
static const u32 K_GridRegion_TestBit   = PSO3_GridRegion_TestBit;

/* ---- data addresses ---- */
static const u32 K_WeightBlobPtr   = G_WEIGHT_LIST_HEAD; /* r13-0x42E8: the loaded AIPrm weight-file blob (or 0) */
static const u32 K_WeightHandleSet = G_WEIGHT_HANDLE_SET; /* r13-0x42D8: the object holding the 4 seat weight handles */
static const u32 K_WeightOwnerPtr  = G_WEIGHT_OWNER_PTR; /* r13-0x5054: owner argument for the handle set */
static const u32 K_AIPrmFileName   = G_AIPRM_FILE_NAME; /* the AIPrm file name string */
static const u32 K_WeightHandleVtbl= G_WEIGHT_HANDLE_VTBL; /* vtable stored in the handle-set object at +0x18 */
static const u32 K_PlayerCardRulers= G_PLAYER_TABLE; /* u32[4]: ruler object of each seat */

/* ---- the AI context ("ai") fields ---- */
enum {
    AI_VTABLE        = 0x18,  /* (handle set object) vtable pointer */
    AI_PLAYER        = 0x1C,  /* s16 player index the AI plays for */
    AI_FACTION       = 0x20,  /* 0 = Hunters, otherwise Arkz */
    AI_TEAM_AREA     = 0x24,  /* team-area index; compared with the ruler's +0x24 */
    AI_MODE          = 0x2C,  /* planner mode (0..) */
    AI_ENABLED       = 0x34,  /* phase object: nonzero = enter on first tick */
    AI_DELAY         = 0x48,  /* quick-action countdown (frames) */
    AI_OPTION_COUNT  = 0x50,  /* live card count */
    AI_CARDS         = 0x54,  /* u32[] handles of the candidate cards */
    AI_CARD_COUNT    = 0x6C,  /* result of the card-set validation */
    AI_OWN_SLOT      = 0x70,  /* the controlled card slot */
    AI_CONTROL_FLAG  = 0x94,  /* result of the can-move check */
    AI_WEIGHTS       = 0x2DC, /* the weight table (AI_GetWeight base) */
    AI_BATTLE        = 0xC00, /* the battle/board object */
    AI_ENTRY_COUNT   = 0xE4C, /* number of candidate entries at AI_ENTRIES */
    AI_BATTLE_CTX    = 0xE50, /* the battle context used by the card tables */
    AI_ENTRIES       = 0xCBC  /* entries, stride 0x10 (see ENT_*) */
};
/* a candidate entry (stride 0x10) */
enum {
    ENT_CARD_B       = 0x00,  /* s16 card handle (written to action ctx +0x62) */
    ENT_CARD_A       = 0x02,  /* s16 card id (action ctx +8; the key of the card entry) */
    ENT_RESULT       = 0x04,  /* s16 chosen card handle, -1 if none (written here) */
    ENT_COUNT        = 0x0C,  /* u32 used by AI_WeightForCardEntry (cards of this id) */
    ENT_CARD_ID_W    = 0x02   /* WeightForCardEntry's `lha 2(entry)` */
};
/* the quick-action candidate descriptor read by AI_WeightForCardEntry */
enum {
    CE_CARD_ID       = 0x02,  /* s16 */
    CE_COUNT         = 0x0C   /* s32: count of that card the player holds */
};
/* ENT_STATE_FLAG: u32 at +0x08 of an entry; nonzero = already handled */
enum { ENT_HANDLED = 0x08 };
/* the weight-handle set object (built by CreateWeightHandle) */
enum {
    HSET_SEAT_HANDLES = 0x1C, /* u32[4]: one weight handle per seat */
    HANDLE_VTABLE     = 0x18, /* handle object: vtable pointer */
    VT_NOTIFY         = 0x18, /* vtable slot 6: the per-seat notify/update call */
    HANDLE_SIZE       = 0xE54 /* bytes allocated for one weight handle (= size of an "ai" context) */
};
#define WEIGHT_SET_SIZE 0x2C  /* bytes allocated for the handle-set object */
/* the active action record (ActionList_GetActiveField194) */
enum {
    ACTREC_PLAYER    = 0x04,  /* u32 seat that acts */
    ACTREC_SLOT_ID   = 0x08,  /* u32 id byte of the chosen card slot */
    ACTREC_CARD      = 0x10   /* s16 card id (-1 = none) */
};
/* a card slot on the board (GetCardSlot / FindCardSlotAnyPlayer) */
enum {
    SLOT_ID_BYTE     = 0x01,  /* s8 */
    SLOT_X           = 0x19,  /* s8 grid column */
    SLOT_Y           = 0x1A   /* s8 grid row */
};
/* a card record (CardTable_GetRecordById) */
enum {
    REC_AP           = 0x4F,  /* s8 AP value; tiers <=2, <=4, <=6, <=8, else */
    REC_FLAG_53      = 0x53,  /* s8; > 0 selects weight 0x33 over 0x34 */
    REC_KIND         = 0x8C   /* s8; 1 / 2 add weights 0x31 / 0x32 */
};
/* a hunter-priority candidate (ScoreHunter_TargetPriority) */
enum {
    CAND_CARD_ID     = 0x06,  /* s16 */
    CAND_X           = 0x19,  /* s8 */
    CAND_Y           = 0x1A,  /* s8 */
    CAND_VALUE       = 0x1C   /* s8 tier value: <=2, <=4, <=6, <=8, >=9 */
};
/* a player's card table (Table_GetSlot2c): 6 card records of stride 0x10, first at +0x10 */
enum { CTAB_FIRST = 0x10, CTAB_STRIDE = 0x10, CTAB_CARDS = 6 };
/* AI weight ids (AI_GetWeight); the Hunters id comes first, Arkz second where they differ */
enum {
    W_TARGET_AP_LE2 = 0x27, W_TARGET_AP_LE4 = 0x28, W_TARGET_AP_LE6 = 0x29, W_TARGET_AP_LE8 = 0x2A, W_TARGET_AP_GE9 = 0x2B,
    W_TARGET_VAL_LE2 = 0x2C, W_TARGET_VAL_LE4 = 0x2D, W_TARGET_VAL_LE6 = 0x2E, W_TARGET_VAL_LE8 = 0x2F, W_TARGET_VAL_GE9 = 0x30,
    W_TARGET_KIND_1 = 0x31, W_TARGET_KIND_2 = 0x32, W_TARGET_FLAG_SET = 0x33, W_TARGET_FLAG_CLEAR = 0x34,
    W_TARGET_NEAREST = 0x35, W_TARGET_NEAR_OWN = 0x36,
    W_ENTRY_THRESHOLD_H = 0x60, W_ENTRY_THRESHOLD_A = 0x66,
    W_ENTRY_IN_TEAM_H = 0x61, W_ENTRY_NOT_IN_TEAM_H = 0x62, W_ENTRY_ENOUGH_H = 0x63,
    W_ENTRY_ABIL2_H = 0x64, W_ENTRY_ABIL3_H = 0x65, W_ENTRY_ABIL4_H = 0x66,
    W_ENTRY_IN_TEAM_A = 0x67, W_ENTRY_NOT_IN_TEAM_A = 0x68, W_ENTRY_ENOUGH_A = 0x69,
    W_ENTRY_ABIL2_A = 0x6A, W_ENTRY_ABIL3_A = 0x6B, W_ENTRY_ABIL4_A = 0x6C
};
enum { QUICK_DELAY_NORMAL = 30, QUICK_DELAY_OTHER_SEAT = 150 }; /* frames */
/* the action context built on the stack (0xB4 bytes) */
enum {
    AC_PLAYER        = 0x00,  /* s16 */
    AC_CARD_A        = 0x08,  /* s16 */
    AC_CARD        = 0x50,    /* s16 */
    AC_CARD_B        = 0x62   /* s16 */
};

static inline u32 sign_extend16(s32 v) { return (u32)(s32)(s16)v; }

/* weight lookup through the original (reads the weights table pointer at table+4) */
static s32 ai_weight(CPUState* ctx, u32 ai, u32 id) {
    return (s32)guest_call(ctx, K_AI_GetWeight, ai + AI_WEIGHTS, id);
}

/* ======================================================================================
 * 0x8026B2E4  PSO3_AI_LoadWeightFileByName (22 instructions)
 *   Frees the weight blob that is loaded, then reads file `name` into a freshly allocated
 *   blob and stores it in the blob pointer. Returns the file-read result.
 *   HOST EFFECT: file/disc read (File_GetSize, File_Read) and heap alloc/free.
 * ====================================================================================== */
void port_AI_LoadWeightFileByName(CPUState* ctx) {
    u32 name = ctx->gpr[3];
    u32 old = g_u32(ctx, K_WeightBlobPtr);
    if (old != 0) guest_call(ctx, K_SysFreeIfNotNull, old);
    u32 size = guest_call(ctx, K_File_GetSize, name);
    u32 blob = guest_call(ctx, K_SysAlloc2, size);
    g_w32(ctx, K_WeightBlobPtr, blob);
    ctx->gpr[3] = guest_call(ctx, K_File_Read, name, blob);
}

/* ======================================================================================
 * 0x8026B2BC  PSO3_AI_LoadAIPrmFile (10 instructions)
 *   Loads the AIPrm weight file (fixed name string at 0x8041C5E0). Returns its result.
 *   HOST EFFECT: file/disc read.
 * ====================================================================================== */
void port_AI_LoadAIPrmFile(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_AI_LoadWeightFileByName, K_AIPrmFileName);
}

/* ======================================================================================
 * 0x8026B370  PSO3_AI_ReloadWeightFile (14 instructions)
 *   Frees the loaded blob (if any), clears the pointer and loads the AIPrm file again.
 *   HOST EFFECT: file/disc read, heap free.
 * ====================================================================================== */
void port_AI_ReloadWeightFile(CPUState* ctx) {
    u32 blob = g_u32(ctx, K_WeightBlobPtr);
    ctx->gpr[3] = blob;
    if (blob != 0) ctx->gpr[3] = guest_call(ctx, K_SysFreeIfNotNull, blob);
    g_w32(ctx, K_WeightBlobPtr, 0);
    ctx->gpr[3] = guest_call(ctx, K_AI_LoadAIPrmFile);
}

/* ======================================================================================
 * 0x8026C57C  PSO3_AI_CreateWeightHandle (37 instructions)
 *   Constructor of the weight-handle set object `this` (arg r3). Runs the base ctor, stores
 *   the set's vtable at this+0x18, reloads the weight file, then for seats 0..3 allocates
 *   a 0xE54-byte handle, initialises it (WeightHandle_Create) and stores it at this+0x1C+4*seat,
 *   then calls virtual slot 6 (vtable+0x18) of the handle. Returns `this`.
 *   HOST EFFECT: reloads the weight file (disc read); the virtual calls are indirect.
 * ====================================================================================== */
void port_AI_CreateWeightHandle(CPUState* ctx) {
    u32 self = ctx->gpr[3];
    guest_call(ctx, K_TObject_Ctor, self);
    g_w32(ctx, self + AI_VTABLE, K_WeightHandleVtbl);
    guest_call(ctx, K_AI_ReloadWeightFile);
    for (s32 seat = 0; seat < 4; seat++) {
        u32 handle = 0;
        u32 block = guest_call(ctx, K_Heap_Alloc, HANDLE_SIZE);
        if (block != 0)
            handle = guest_call(ctx, K_WeightHandle_Create, block, self, sign_extend16(seat));
        g_w32(ctx, self + HSET_SEAT_HANDLES + 4 * (u32)seat, handle);
        u32 obj = g_u32(ctx, self + HSET_SEAT_HANDLES + 4 * (u32)seat);
        u32 fn = g_u32(ctx, g_u32(ctx, obj + HANDLE_VTABLE) + VT_NOTIFY);   /* INDIRECT CALL: vtable slot 6 */
        guest_call(ctx, fn, obj);
    }
    ctx->gpr[3] = self;
}

/* ======================================================================================
 * 0x8026C610  PSO3_AI_NotifySeat (18 instructions)
 *   arg r3 = seat (s16). If the handle set exists, calls virtual slot 6 (vtable+0x18) of that
 *   seat's handle (set+0x1C+4*seat). Does nothing otherwise.
 *   HOST EFFECT: indirect call, whatever the target does.
 * ====================================================================================== */
void port_AI_NotifySeat(CPUState* ctx) {
    s32 seat = (s16)ctx->gpr[3];
    u32 set = g_u32(ctx, K_WeightHandleSet);
    if (set == 0) return;
    u32 obj = g_u32(ctx, set + HSET_SEAT_HANDLES + 4 * (u32)seat);
    u32 fn = g_u32(ctx, g_u32(ctx, obj + HANDLE_VTABLE) + VT_NOTIFY);       /* INDIRECT CALL: vtable slot 6 */
    ctx->gpr[3] = guest_call(ctx, fn, obj);
}

/* ======================================================================================
 * 0x8026C6B0  PSO3_AI_LoadTalkAndChains (21 instructions)
 *   Allocates (0x2C bytes) and builds the weight-handle set (stored at 0x8057DC48), then
 *   loads the AI talk table and the chain table and touches combo-table entries 0 and 1.
 *   HOST EFFECT: file loads inside AITalk_Load / AIChain_Load / CreateWeightHandle.
 * ====================================================================================== */
void port_AI_LoadTalkAndChains(CPUState* ctx) {
    u32 set = guest_call(ctx, K_Heap_Alloc, WEIGHT_SET_SIZE);
    if (set != 0)
        set = guest_call(ctx, PSO3_AI_CreateWeightHandle, set, g_u32(ctx, K_WeightOwnerPtr));
    g_w32(ctx, K_WeightHandleSet, set);
    guest_call(ctx, K_AITalk_Load);
    guest_call(ctx, K_AIChain_Load);
    guest_call(ctx, K_ComboTable_GetEntry, 0);
    ctx->gpr[3] = guest_call(ctx, K_ComboTable_GetEntry, 1);
}

/* ======================================================================================
 * 0x8026D58C  PSO3_AI_RefreshCounts (32 instructions)
 *   arg r3 = ai. Stores the live-card count of the AI's player at +0x50. Clears +0x6C, and if
 *   the planner mode (+0x2C) is <= 2, sets it from the card-set validation of the cards at
 *   +0x54. Clears +0x94, and if mode <= 3 sets it from the can-move check of the slot at +0x70.
 *   Returns the last callee's result.
 * ====================================================================================== */
void port_AI_RefreshCounts(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    u32 battle = g_u32(ctx, ai + AI_BATTLE);
    u32 r3 = guest_call(ctx, K_CountLiveCards, battle, sign_extend16(g_s16(ctx, ai + AI_PLAYER)));
    g_w32(ctx, ai + AI_OPTION_COUNT, r3);
    g_w32(ctx, ai + AI_CARD_COUNT, 0);
    if (g_s32(ctx, ai + AI_MODE) <= 2) {
        r3 = guest_call(ctx, K_Card_ValidateSet, g_u32(ctx, ai + AI_BATTLE), ai + AI_CARDS);
        g_w32(ctx, ai + AI_CARD_COUNT, r3);
    }
    g_w32(ctx, ai + AI_CONTROL_FLAG, 0);
    if (g_s32(ctx, ai + AI_MODE) <= 3) {
        r3 = guest_call(ctx, K_Card_CanMove, g_u32(ctx, ai + AI_BATTLE), ai + AI_OWN_SLOT);
        g_w32(ctx, ai + AI_CONTROL_FLAG, r3);
    }
    ctx->gpr[3] = r3;
}

/* ======================================================================================
 * 0x8026D60C  PSO3_AI_QuickAction_PlanFromRuler (45 instructions)
 *   arg r3 = ai. Sets the quick-action countdown (+0x48) to 30 frames, or 150 when the active
 *   action's card belongs to ANOTHER seat whose ruler is in the AI's team area and whose player
 *   object has bit 0 of +0x78 clear.
 * ====================================================================================== */
void port_AI_QuickAction_PlanFromRuler(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    g_w32(ctx, ai + AI_DELAY, QUICK_DELAY_NORMAL);
    guest_call(ctx, K_AI_IsEnabled, ai);
    u32 active = guest_call(ctx, K_ActionList_GetActiveField194);
    s32 card = g_s16(ctx, active + ACTREC_CARD);
    ctx->gpr[3] = (u32)card;
    if (card == -1) return;
    u32 seat = guest_call(ctx, K_CardHandle_GetPlayerIndex_b, (u32)card);
    s32 seat16 = (s16)seat;
    u32 ruler = g_u32(ctx, K_PlayerCardRulers + 4 * (u32)seat16);
    u32 playerObj = guest_call(ctx, K_Battle_GetPlayerObj, (u32)seat16);
    ctx->gpr[3] = playerObj;
    if (ruler == 0 || playerObj == 0) return;
    if (seat16 == g_s16(ctx, ai + AI_PLAYER)) { ctx->gpr[3] = (u32)seat16; return; }
    u32 area = guest_call(ctx, K_TCardRuler_Get24, ruler);
    ctx->gpr[3] = area;
    if (g_u32(ctx, ai + AI_TEAM_AREA) != area) return;
    u32 bit = guest_call(ctx, K_Object_Get78Bit0, playerObj);
    ctx->gpr[3] = bit;
    if (bit == 0) g_w32(ctx, ai + AI_DELAY, QUICK_DELAY_OTHER_SEAT);
}

/* ======================================================================================
 * 0x8026E098  PSO3_AI_PhaseEnter_QuickAction (21 instructions)
 *   arg r3 = ai. Runs, in order: ruler-stat create+snapshot, sum of player card stats, team-slot
 *   remove-and-move, ScoreCandidateAction, QuickAction_PlanFromRuler, mark-for-delete.
 *   Returns the last callee's result.
 * ====================================================================================== */
void port_AI_PhaseEnter_QuickAction(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    guest_call(ctx, K_TCardRulerStat_CreateAndSnapshot, ai);
    guest_call(ctx, K_Battle_SumPlayerCardStats, ai);
    guest_call(ctx, K_TeamSlots_RemoveAndMove, ai);
    guest_call(ctx, K_AI_ScoreCandidateAction, ai);
    guest_call(ctx, K_AI_QuickAction_PlanFromRuler, ai);
    ctx->gpr[3] = guest_call(ctx, K_Object_MarkForDelete_Thunk9, ai);
}

/* ======================================================================================
 * 0x8026E0EC  PSO3_AI_PhaseTick_QuickAction (19 instructions)
 *   arg r3 = ai. First tick (+0x34 nonzero): runs PhaseEnter, returns 0 (not done). Later ticks:
 *   decrements the countdown at +0x48 and returns 1 once it is <= 0 (signed; the original's
 *   cntlzw/rlwnm idiom yields 1 for zero and for negative), else 0.
 * ====================================================================================== */
void port_AI_PhaseTick_QuickAction(CPUState* ctx) {
    u32 ai = ctx->gpr[3];
    if (g_u32(ctx, ai + AI_ENABLED) != 0) {
        guest_call(ctx, K_AI_PhaseEnter_QuickAction, ai);
        ctx->gpr[3] = 0;
        return;
    }
    s32 left = g_s32(ctx, ai + AI_DELAY) - 1;
    g_w32(ctx, ai + AI_DELAY, (u32)left);
    ctx->gpr[3] = (left <= 0) ? 1u : 0u;
}

/* ======================================================================================
 * 0x8026D764  PSO3_AI_WeightForCardEntry (120 instructions)
 *   args r3 = ai, r4 = candidate {s16 card id at +2, s32 count at +0xC}.
 *   score = count*5
 *         + w(0x61|0x67 faction)  if the card is in the team slots, else w(0x62|0x68)
 *         + w(0x63|0x69)          if count >= the card entry's s16 at +2
 *         + w(0x64|0x65|0x66 | 0x6A|0x6B|0x6C) by how many of the player's 6 table cards are
 *           ability cards (exactly 2 / exactly 3 / >= 4).
 *   The Hunters id (faction 0) comes first. Returns the score.
 * ====================================================================================== */
void port_AI_WeightForCardEntry(CPUState* ctx) {
    u32 ai = ctx->gpr[3], cand = ctx->gpr[4];
    s32 cardId = g_s16(ctx, cand + CE_CARD_ID);
    s32 count = g_s32(ctx, cand + CE_COUNT);
    u32 bctx = g_u32(ctx, ai + AI_BATTLE_CTX);
    s32 player = g_s16(ctx, ai + AI_PLAYER);
    u32 faction = g_u32(ctx, ai + AI_FACTION);
#define FW(hunter, arkz) ai_weight(ctx, ai, faction == 0 ? (hunter) : (arkz))

    u32 entry = guest_call(ctx, K_FindCardEntry, bctx, (u32)cardId);
    s32 score = count * 5;
    u32 idx = guest_call(ctx, K_TeamSlots_FindIndexById, bctx, (u32)cardId);
    if ((s16)idx != -1) score += FW(W_ENTRY_IN_TEAM_H, W_ENTRY_IN_TEAM_A);
    else                score += FW(W_ENTRY_NOT_IN_TEAM_H, W_ENTRY_NOT_IN_TEAM_A);
    if (count >= g_s16(ctx, entry + 2)) score += FW(W_ENTRY_ENOUGH_H, W_ENTRY_ENOUGH_A);

    u32 table = guest_call(ctx, K_Table_GetSlot2c, bctx, sign_extend16(player));
    u32 rec = table + CTAB_FIRST;
    s32 abilities = 0;
    for (s32 i = 0; i < CTAB_CARDS; i++, rec += CTAB_STRIDE) {
        u32 isAbility = guest_call(ctx, K_AbilityCtx_GetRecordById_Thunk4, bctx, sign_extend16(g_s16(ctx, rec)));
        if (isAbility != 0) abilities++;
    }
    if (abilities == 2)      score += FW(W_ENTRY_ABIL2_H, W_ENTRY_ABIL2_A);
    else if (abilities == 3) score += FW(W_ENTRY_ABIL3_H, W_ENTRY_ABIL3_A);
    else if (abilities >= 4) score += FW(W_ENTRY_ABIL4_H, W_ENTRY_ABIL4_A);
#undef FW
    ctx->gpr[3] = (u32)score;
}

/* ======================================================================================
 * 0x8026D944  PSO3_AI_ScoreCandidateAction (195 instructions, frame 0xE0)
 *   arg r3 = ai. For each candidate entry (ai+0xCBC, stride 0x10, count at +0xE4C):
 *     - build an action context on the stack per card of the player's table (6 cards) and keep
 *       the cards whose cost fits the player's budget (Table_GetSubByte3), whose ability is a
 *       real ability card, whose status condition holds and which pass the legality check;
 *     - if any are kept and WeightForCardEntry >= the threshold weight (0x60 Hunters / 0x66
 *       Arkz), pick two cards (the best by the deck-card ordering and the worst); the entry's
 *       result (+4) gets one of them (the "best" if the weight is over 100, else the "worst"),
 *       the slot-live check runs for it and the budget is charged with its cost.
 *   Then the first entry with +8 == 0 and a result is committed into the active action record
 *   (player at +4, card at +0x10, the card slot's byte +1 at +8) and 1 is returned; else 0.
 *   HOST EFFECTS: none directly; mutates player card state (IsPlayerSlotLive clears flags and
 *   re-inits a record; ThunkB subtracts the cost from the stat byte).
 * ====================================================================================== */
void port_AI_ScoreCandidateAction(CPUState* ctx) {
    enum { FRAME = 0xE0, LOC_CARDS = 0x08, LOC_COSTS = 0x14, LOC_ACTION = 0x2C };
    u32 ai = ctx->gpr[3];
    u32 sp = port_frame_enter(ctx, FRAME);
    s32 player = g_s16(ctx, ai + AI_PLAYER);
    u32 bctx = g_u32(ctx, ai + AI_BATTLE_CTX);
    const u32 act = sp + LOC_ACTION;

    for (s32 e = 0; e < g_s32(ctx, ai + AI_ENTRY_COUNT); e++) {
        u32 ent = ai + AI_ENTRIES + 0x10 * (u32)e;
        s32 kept = 0;
        u32 table = guest_call(ctx, K_Table_GetSlot2c, bctx, sign_extend16(player));
        u32 card = table + CTAB_FIRST;
        for (s32 j = 0; j < CTAB_CARDS; j++, card += CTAB_STRIDE) {
            guest_call(ctx, K_ActionCtx_PrepareExec, act);
            g_w16(ctx, act + AC_CARD_A, (u32)g_s16(ctx, ent + ENT_CARD_A));
            g_w16(ctx, act + AC_CARD, (u32)g_s16(ctx, card));
            g_w16(ctx, act + AC_CARD_B, (u32)g_s16(ctx, ent + ENT_CARD_B));
            g_w16(ctx, act + AC_PLAYER, (u32)player);
            s32 cost = (s32)guest_call(ctx, K_Plan_ComputeActionCost, bctx, act, 0, 0);
            s32 budget = (s32)guest_call(ctx, K_Table_GetSubByte3, bctx, sign_extend16(player));
            u32 isAbility = guest_call(ctx, K_AbilityCtx_GetRecordById_Thunk4, bctx, sign_extend16(g_s16(ctx, card)));
            u32 cond = guest_call(ctx, K_StatusSlot_EvalConditionByHandles, bctx,
                                  sign_extend16(g_s16(ctx, card)), sign_extend16(g_s16(ctx, ent + ENT_CARD_A)),
                                  sign_extend16(g_s16(ctx, ent + ENT_CARD_B)), 0xFFFFFFFFu, 0xFFFFFFFFu);
            u32 legal = guest_call(ctx, K_Action_CheckLegal, bctx, act);
            if (isAbility != 0 && cond != 0 && legal != 0 && budget >= cost) {
                g_w16(ctx, sp + LOC_CARDS + 2 * (u32)kept, (u32)g_s16(ctx, card));
                g_w32(ctx, sp + LOC_COSTS + 4 * (u32)kept, (u32)cost);
                kept++;
            }
        }
        if (kept <= 0) continue;

        s32 weight = (s32)guest_call(ctx, PSO3_AI_WeightForCardEntry, ai, ent);
        s32 threshold = ai_weight(ctx, ai, g_u32(ctx, ai + AI_FACTION) == 0 ? W_ENTRY_THRESHOLD_H : W_ENTRY_THRESHOLD_A);
        if (weight < threshold) continue;

        s32 bestA = -1, bestB = -1;      /* card handles (sign-extended s16), -1 = none yet */
        u32 costA = 0, costB = 0;
        int preferA = weight > 100;
        for (s32 k = 0; k < kept; k++) {
            s32 c = g_s16(ctx, sp + LOC_CARDS + 2 * (u32)k);
            u32 cc = g_u32(ctx, sp + LOC_COSTS + 4 * (u32)k);
            /* A: replaced when the new card orders strictly above the held one (> 0) */
            if ((s16)bestA == -1 ||
                (s32)guest_call(ctx, K_CardRef_ToDeckCardIdFromTable, ai, (u32)bestA, (u32)c) > 0) {
                bestA = c; costA = cc;
            }
            /* B: replaced when the comparison against the held one is negative (< 0) */
            if ((s16)bestB == -1 ||
                (s32)guest_call(ctx, K_CardRef_ToDeckCardIdFromTable, ai, (u32)bestB, (u32)c) < 0) {
                bestB = c; costB = cc;
            }
        }
        s32 chosen = preferA ? bestA : bestB;
        g_w16(ctx, ent + ENT_RESULT, (u32)chosen);
        guest_call(ctx, K_CardHandle_IsPlayerSlotLive, bctx, (u32)chosen);
        guest_call(ctx, K_Battle_IsPlayerSlotLive_ThunkB, bctx, sign_extend16(player), preferA ? costA : costB);
    }

    /* commit the first entry that has a result and is not yet handled */
    u32 result = 0;
    s32 n = g_s32(ctx, ai + AI_ENTRY_COUNT);
    for (s32 e = 0; e < n; e++) {
        u32 ent = ai + AI_ENTRIES + 0x10 * (u32)e;
        if (g_u32(ctx, ent + ENT_HANDLED) != 0) continue;
        if (g_s16(ctx, ent + ENT_RESULT) == -1) continue;
        guest_call(ctx, K_AI_IsEnabled, ai);
        u32 active = guest_call(ctx, K_ActionList_GetActiveField194);
        u32 slot = guest_call(ctx, K_Battle_FindCardSlotAnyPlayer, sign_extend16(g_s16(ctx, ent + ENT_RESULT)));
        g_w32(ctx, active + ACTREC_PLAYER, (u32)player);
        g_w16(ctx, active + ACTREC_CARD, (u32)g_s16(ctx, ent + ENT_CARD_A));
        g_w32(ctx, active + ACTREC_SLOT_ID, (u32)g_s8(ctx, slot + SLOT_ID_BYTE));
        result = 1;
        break;
    }
    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = result;
}

/* ======================================================================================
 * 0x8026EA9C  PSO3_AI_ScoreHunter_TargetPriority_27_36 (202 instructions, frame 0x70)
 *   args r3 = ai, r4 = candidate (card id s16 at +6, x/y bytes at +0x19/+0x1A, s8 at +0x1C).
 *   Sum of weights:
 *     AP tier of the card record (s8 +0x4F: <=2,<=4,<=6,<=8,>=9) -> 0x27..0x2B
 *     candidate's s8 at +0x1C (<=2,<=4,<=6,<=8 -> 0x2C..0x2F, and >=9 also 0x30)
 *     0x36 if the candidate's square is within radius 1 of the AI's own card
 *     0x31 / 0x32 if the record's s8 +0x8C is 1 / 2
 *     0x33 if the record's s8 +0x53 > 0, else 0x34
 *     0x35 if the own card is not farther from the candidate than from every other card of
 *          the same-team players whose field +0x28 is 1 (min distance, starting at 1000)
 *   Returns the sum. Uses a grid region on the stack at sp+8 (init, build radius, test bit).
 * ====================================================================================== */
void port_AI_ScoreHunter_TargetPriority_27_36(CPUState* ctx) {
    enum { FRAME = 0x70, LOC_REGION = 0x08 };
    u32 ai = ctx->gpr[3], cand = ctx->gpr[4];
    u32 sp = port_frame_enter(ctx, FRAME);
    u32 region = sp + LOC_REGION;

    u32 rec = guest_call(ctx, K_CardTable_GetRecordById_Thunk, sign_extend16(g_s16(ctx, cand + CAND_CARD_ID)));
    s32 candVal = g_s8(ctx, cand + CAND_VALUE);
    s32 ap = g_s8(ctx, rec + REC_AP);
    s32 score = 0;

    if (ap <= 2)      score = ai_weight(ctx, ai, W_TARGET_AP_LE2);
    else if (ap <= 4) score = ai_weight(ctx, ai, W_TARGET_AP_LE4);
    else if (ap <= 6) score = ai_weight(ctx, ai, W_TARGET_AP_LE6);
    else if (ap <= 8) score = ai_weight(ctx, ai, W_TARGET_AP_LE8);
    else              score = ai_weight(ctx, ai, W_TARGET_AP_GE9);

    if (candVal <= 2)      score += ai_weight(ctx, ai, W_TARGET_VAL_LE2);
    else if (candVal <= 4) score += ai_weight(ctx, ai, W_TARGET_VAL_LE4);
    else if (candVal <= 6) score += ai_weight(ctx, ai, W_TARGET_VAL_LE6);
    else if (candVal <= 8) score += ai_weight(ctx, ai, W_TARGET_VAL_LE8);
    if (candVal >= 9)      score += ai_weight(ctx, ai, W_TARGET_VAL_GE9);

    u32 battle = g_u32(ctx, ai + AI_BATTLE);
    u32 own = guest_call(ctx, K_GetCardSlot, battle, sign_extend16(g_s16(ctx, ai + AI_PLAYER)), 0);
    guest_call(ctx, K_GridRegion_Init, region, 0);
    guest_call(ctx, K_GridRegion_BuildRadius, region, (u32)g_s8(ctx, own + SLOT_X), (u32)g_s8(ctx, own + SLOT_Y), 1);
    if (guest_call(ctx, K_GridRegion_TestBit, region, (u32)g_s8(ctx, cand + CAND_X), (u32)g_s8(ctx, cand + CAND_Y)) != 0)
        score += ai_weight(ctx, ai, W_TARGET_NEAR_OWN);

    s32 sub = g_s8(ctx, rec + REC_KIND);
    if (sub == 1)      score += ai_weight(ctx, ai, W_TARGET_KIND_1);
    else if (sub == 2) score += ai_weight(ctx, ai, W_TARGET_KIND_2);

    if (g_s8(ctx, rec + REC_FLAG_53) > 0) score += ai_weight(ctx, ai, W_TARGET_FLAG_SET);
    else                           score += ai_weight(ctx, ai, W_TARGET_FLAG_CLEAR);

    battle = g_u32(ctx, ai + AI_BATTLE);
    u32 myTeam = guest_call(ctx, K_PlayerIsTeamZero, battle, sign_extend16(g_s16(ctx, ai + AI_PLAYER)));
    s32 minDist = 1000;
    for (s32 p = 0; p < 4; p++) {
        battle = g_u32(ctx, ai + AI_BATTLE);
        u32 team = guest_call(ctx, K_GetPlayerTeam, battle, sign_extend16(p));
        if ((s32)myTeam != (s32)team) continue;
        battle = g_u32(ctx, ai + AI_BATTLE);
        if (guest_call(ctx, K_GetPlayerField28, battle, sign_extend16(p)) != 1) continue;
        battle = g_u32(ctx, ai + AI_BATTLE);
        s32 live = (s32)guest_call(ctx, K_CountLiveCards, battle, sign_extend16(p));
        for (s32 k = 1; k < live; k++) {
            battle = g_u32(ctx, ai + AI_BATTLE);
            u32 other = guest_call(ctx, K_GetCardSlot, battle, sign_extend16(p), (u32)k);
            s32 d = (s32)guest_call(ctx, K_GridDistance,
                                    (u32)g_s8(ctx, own + SLOT_X), (u32)g_s8(ctx, own + SLOT_Y),
                                    (u32)g_s8(ctx, other + SLOT_X), (u32)g_s8(ctx, other + SLOT_Y));
            if (minDist > d) minDist = d;
        }
    }
    s32 d = (s32)guest_call(ctx, K_GridDistance,
                            (u32)g_s8(ctx, own + SLOT_X), (u32)g_s8(ctx, own + SLOT_Y),
                            (u32)g_s8(ctx, cand + CAND_X), (u32)g_s8(ctx, cand + CAND_Y));
    if (d <= minDist) score += ai_weight(ctx, ai, W_TARGET_NEAREST);

    port_frame_leave(ctx, FRAME);
    ctx->gpr[3] = (u32)score;
}
