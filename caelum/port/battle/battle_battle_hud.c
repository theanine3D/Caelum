/* p1e - the battle client's per-frame update and the battle HUD/effect feed (builder plan priority 1:
 * these two differ between the PAL and the USA/Japan discs).
 *
 *   0x801EE4E0  PSO3_Battle_ClientTick   (577 instructions)
 *   0x801ED300  PSO3_BattleHud_Update    (532 instructions)
 *
 * Host-side effects: ClientTick reads the pad (virtual slot 0x48 = IsPressedWithStick), plays a sound
 * (PSO3_SE_Play 0x5144D) and issues card requests (PSO3_CardClient_IssueRequest -> packets);
 * BattleHud_Update prints with OSReport and queues action records for the battle display.
 */
#include "port.h"

/* ---- callees ---- */
static const u32 K_Card_GetSeatIndex          = PSO3_Card_GetSeatIndex_801DD2DC;   /* (obj) -> s16 obj+0x5C */
static const u32 K_Battle_GetPlayerBlock38    = PSO3_Battle_GetPlayerBlock38_8022C75C;   /* (seat) -> the seat's player block, or 0 */
static const u32 K_BattlePlayer_Set21C        = PSO3_BattlePlayer_Set21C;   /* (obj, v): obj+0x21C = v */
static const u32 K_AI_NotifySeat              = PSO3_AI_NotifySeat;   /* (seat) */
static const u32 K_Battle_IsPlayerActive      = PSO3_Battle_IsPlayerActive_801EB9E4;   /* (i) -> seat i takes part */
static const u32 K_TCardRuler_Get24           = PSO3_TCardRuler_Get24;   /* (ruler) -> ruler+0x24 */
static const u32 K_Object_Get20D              = PSO3_Object_Get20D;   /* (ruler) -> ruler+0x20 */
static const u32 K_Battle_GetActivePlayerBlock = PSO3_Battle_GetActivePlayerBlock;  /* (i) */
static const u32 K_Battle_GetPlayerBlockIfActive = PSO3_Battle_GetPlayerBlockIfActive; /* (i) */
static const u32 K_Card_FindSlotByIdOffset220 = PSO3_Card_FindSlotByIdOffset220;   /* (client, card ref) -> card slot state or 0 */
static const u32 K_BattleCtx_GetCardStatePtr_Thunk = PSO3_BattleCtx_GetCardStatePtr_Thunk; /* (client, kind, player) */
static const u32 K_TCardAIAnalysis_SetFlagsFromSlot = PSO3_TCardAIAnalysis_SetFlagsFromSlot; /* (client, entry, src, dst) */
static const u32 K_Battle_GetCardRecordForPlayer = PSO3_Battle_GetCardRecordForPlayer_801E97F0; /* (card ref, player) */
static const u32 K_EffectQueue_GetCount       = PSO3_EffectQueue_GetCount;   /* () -> s32 at 0x8057DAE4 */
static const u32 K_EffectQueue_Clear          = PSO3_EffectQueue_Clear;   /* () */
static const u32 K_ActionRecord_Init          = PSO3_ActionRecord_Init;   /* (record) */
static const u32 K_CardSlotState_Copy         = PSO3_CardSlotState_Copy_801EDB50;   /* (dst, src) */
static const u32 K_CardHandle_GetPlayerIndex_b = PSO3_CardHandle_GetPlayerIndex_b;  /* (card ref) -> owner seat or -1 */
static const u32 K_Battle_FindAssistEntry     = PSO3_Battle_FindAssistEntry;   /* (card ref) -> assist entry or 0 */
static const u32 K_Battle_GetPlayerTeam       = PSO3_Battle_GetPlayerTeam_801EF394;   /* (client, seat or -1) */
static const u32 K_Card_IsSpecialId           = PSO3_Card_IsSpecialId;   /* (id) */
static const u32 K_Card_IsId7d                = PSO3_Card_IsId7d;   /* (id) */
static const u32 K_Card_HasBlockingCondition  = PSO3_Card_HasBlockingCondition;   /* (id) */
static const u32 K_BattleSlotTable_Get        = PSO3_BattleSlotTable_Get_801E51F8;   /* (i) */
static const u32 K_BattleSlot_GetSubAe4       = PSO3_BattleSlot_GetSubAe4;   /* (seat) */
static const u32 K_Battle_GetPlayerObj        = PSO3_Battle_GetPlayerObj_801EC080;   /* (i) -> battle player object or 0 */
static const u32 K_Obj_Get61A0                = PSO3_Obj_Get61A0_80158288;   /* (obj) -> obj+0x61A0 */
static const u32 K_Battle_AllPlayersHaveNoSCPos = PSO3_Battle_AllPlayersHaveNoSCPos_8021C7F0; /* (ctx object) */
static const u32 K_OSReport                   = SDK_OSReport;   /* host-side: prints */
static const u32 K_Obj_GetSub20               = PSO3_Obj_GetSub20_801DEA0C;   /* (obj) -> obj+0x20 */
static const u32 K_ActionRecordQueue_Push     = PSO3_ActionRecordQueue_Push;   /* (queue, record) */

static const u32 K_Battle_AnyFigureBusy       = PSO3_Battle_AnyFigureBusy_801EAB7C;   /* (mode) */
static const u32 K_SE_Play                    = PSO3_SE_Play_80130608;   /* host-side: plays a sound effect */
static const u32 K_PendingPackets_CheckTimeouts = PSO3_PendingPackets_CheckTimeouts; /* (player obj) */
static const u32 K_Battle_AnyPlayerActiveHas104 = PSO3_Battle_AnyPlayerActiveHas104; /* (client) */
static const u32 K_Battle_GetPlayerObjWithThunk = PSO3_Battle_GetPlayerObjWithThunk; /* () */
static const u32 K_BattleHud_Update           = PSO3_BattleHud_Update;   /* (client) - the host pre-hook (ABAI) sits on it */
static const u32 K_Battle_GetActivePlayerSub  = PSO3_Battle_GetActivePlayerSub;   /* (client) */
static const u32 K_BattlePlayer_SyncStateRecords = PSO3_BattlePlayer_SyncStateRecords; /* (client) */
static const u32 K_Battle_IsPlayersPhaseTurn  = PSO3_Battle_IsPlayersPhaseTurn_801EBDB0;   /* (client, -1) */
static const u32 K_Battle_AllPlayersReady     = PSO3_Battle_AllPlayersReady_801EEE30;   /* (client) */
static const u32 K_TCardAeNode_NotifyOwner    = PSO3_TCardAeNode_NotifyOwner;   /* (client) */
static const u32 K_Battle_IsPlayerParticipating = PSO3_Battle_IsPlayerParticipating_801EB3B0; /* (client) -> +0x78 bit 0 */
static const u32 K_Global_Return1E            = PSO3_Global_Return1E;   /* () -> 1 */
static const u32 K_List_Walk10                = PSO3_List_Walk10;   /* (node) -> the last node of the +0x10 chain */
static const u32 K_Battle_CheckAllReadyAndIdle = PSO3_Battle_CheckAllReadyAndIdle;  /* (client) */
static const u32 K_Object_Get30Bit0           = PSO3_Object_Get30Bit0;   /* (ruler) */
static const u32 K_Action_CheckFields         = PSO3_Action_CheckFields;   /* (client, 1) */
static const u32 K_List_FindLastKind2         = PSO3_List_FindLastKind2_801E58CC;   /* (client) */
static const u32 K_Battle_PlayerHasPendingMove = PSO3_Battle_PlayerHasPendingMove;  /* (client) */
static const u32 K_Object_Get78Bit1           = PSO3_Object_Get78Bit1_801EB398;   /* (client) -> +0x78 bit 1 */
static const u32 K_AssistList_ReadForPhase_Thunk = PSO3_AssistList_ReadForPhase_Thunk; /* (client) */
static const u32 K_TCardRuler_PhaseTimerReset = PSO3_TCardRuler_PhaseTimerReset;   /* (timer) */
static const u32 K_Scene_IsCardBattle         = PSO3_Scene_IsCardBattle_8022D79C;   /* () */
static const u32 K_Map_TimerCode              = PSO3_Map_TimerCode;   /* (phase) */
static const u32 K_Battle_TeamHasUsableDefense = PSO3_Battle_TeamHasUsableDefense;  /* (client) */
static const u32 K_CardClient_IssueRequest    = PSO3_CardClient_IssueRequest;   /* host-side: (client, 0) builds/sends a request */
static const u32 K_Video_IsModeFlag_Thunk     = PSO3_Video_IsModeFlag_Thunk;   /* (client) */
static const u32 K_Battle_CheckPlayerMayActNow = PSO3_Battle_CheckPlayerMayActNow;  /* (client) */
static const u32 K_Object_ProcessSub30        = PSO3_Object_ProcessSub30;   /* (client) */
static const u32 K_Object_CallVf12_Thunk      = PSO3_Object_CallVf12_Thunk;   /* (obj, client) */
static const u32 K_Object_Get4B               = PSO3_Object_Get4B;   /* (node) -> node+4 */

/* ---- globals ---- */
static const u32 K_RulerTable      = G_PLAYER_TABLE;   /* u32[4]: each seat's TCardRuler */
static const u32 K_EffectQueue     = G_EFFECT_QUEUE;   /* the queued "added effect" entries, 0xC bytes each (count: 0x8057DAE4) */
static const u32 K_BattleState     = G_GAME_TURN_SE_MODE;   /* the battle state block (GAME_TURN_SE_MODE in layout.h) */
static const u32 K_HudSeat         = G_GAME_HUD_SEAT;   /* r13-0x5BB8: s32 GAME_HUD_SEAT */
static const u32 K_HudSeatOther    = G_HUD_SEAT_OTHER;   /* r13-0x5BAC: s32 compared with GAME_HUD_SEAT (meaning unknown) */
static const u32 K_ClientStamp     = G_CLIENT_STAMP;   /* r13-0x4420: u32 copied to client+0x48 each update (meaning unknown) */
static const u32 K_ClientFnTables  = G_CLIENT_FN_TABLES;   /* u32[4] battle player objects, then function tables at +0x20/+0x50/+0x84 */
static const u32 K_OSReportAdded   = G_OSREPORT_ADDED;   /* "ADDED %d src %d aff %d \n" */

enum {
    BS_MODE         = 0x02,   /* s8: 1..3 = the assist lookup below is skipped (meaning inferred from use only) */
    BS_TEAM_A       = 0x08,   /* s32[2] per team value (FLAGGED: presumably the team EXP) */
    BS_TEAM_B       = 0x10,   /* s8[2]  per team value (FLAGGED: presumably the team level) */
};

/* the battle client object (TCardPlayerSub, r3 of both functions) */
enum {
    CL_VTABLE       = 0x008,  /* vtable: slot 0x10 = release(obj, 1), 0x14 = phase, 0x1C = run, 0x40 = state bits, 0x48 = pad test */
    CL_CHILD        = 0x010,  /* the child request node (a chain through +0x10) */
    CL_PREV_FLAGS   = 0x034,  /* the phase flags +0x40 last seen */
    CL_PREV_PHASE   = 0x038,  /* the phase +0x44 last seen */
    CL_PHASE_RUNS   = 0x03C,  /* s32 how often the phase handler ran */
    CL_PHASE_FLAGS  = 0x040,  /* bit 0 = phase active, bit 1 = phase restart */
    CL_PHASE        = 0x044,  /* s32 the battle phase (8, 9, 0xA are special) */
    CL_STAMP        = 0x048,  /* = K_ClientStamp */
    CL_REQ_STATE    = 0x050,  /* s32 request state 0..2 (2 = request issued) */
    CL_OUT_FLAGS    = 0x054,  /* bit 0 = defense available, bit 1 = assist read */
    CL_READY        = 0x058,  /* 1 = the players' phase turn and all ready */
    CL_SEAT         = 0x05C,  /* s16 seat */
    CL_WAIT         = 0x064,  /* s32 countdown before NotifyOwner */
    CL_PENDING_FN   = 0x068,  /* nonzero = run a table function once */
    CL_TIMER_CODE   = 0x06C,  /* s32 */
    CL_FIELD_70     = 0x070,  /* cleared when the phase changes */
    CL_TICKS        = 0x074,  /* u32 frames since creation */
    CL_FLAGS        = 0x078,  /* bit 0 = played by the AI, bit 1 = HUD seat + AI, bit 2 = HUD seat out of range, bit 3 = pad 0x100 toggle */
    CL_PAD400_COUNT = 0x07C,  /* s32 pad 0x400 presses */
    CL_FIELD_108    = 0x108,
    CL_TIMER_A      = 0x114,  /* phase timer (first word = function table index) */
    CL_TIMER_B      = 0x194,
    CL_FRAMES       = 0x214,  /* frames since the last phase change */
    CL_RULER_FRAMES = 0x218,  /* frames the seat's ruler was not busy */
    /* per player block i at client + i * 0x175C */
    PB_STRIDE       = 0x175C,
    PB_INDEX        = 0x220,  /* s32 = i */
    PB_TEAM_TRIPLE  = 0x228,  /* s32[4] = block +2, +2, +3, +2 (0 without a block) */
    PB_SIDE_A       = 0x238,  /* s32[2] */
    PB_SIDE_B       = 0x240,  /* s32[2] */
    PB_RULER_20     = 0x248,  /* ruler +0x20, -1 for an inactive seat */
    PB_RULER_24     = 0x24C,  /* ruler +0x24 (the team, see PSO3_Battle_GetPlayerTeam), -1 for an inactive seat */
    PB_TEAM_A       = 0x195C, /* s32[2] = BS_TEAM_A now */
    PB_TEAM_B       = 0x1964, /* s32[2] = BS_TEAM_B now */
    PB_TEAM_A_PREV  = 0x196C, /* s32[2] last frame's PB_TEAM_A */
    PB_TEAM_B_PREV  = 0x1974, /* s32[2] last frame's PB_TEAM_B */
    /* the seat's player block (PSO3_Battle_GetPlayerBlock38) */
    BLK_AI          = 0x07,   /* s8 nonzero = the seat is played by the AI */
};

/* an effect queue entry */
enum {
    EQ_SIZE         = 0x0C,
    EQ_SRC          = 0x00,   /* s16 card ref of the source (-1 = none) */
    EQ_DST          = 0x02,   /* s16 card ref of the affected card */
    EQ_BYTE4        = 0x04,
    EQ_STAT0        = 0x05,   /* s8 x3: bit 7 = flag, low 7 bits = value */
    EQ_KIND         = 0x08,   /* u8 bits; 0xA0 = carries the three values */
    EQ_CODE         = 0x09,
    EQ_BYTE_B       = 0x0B,
};

/* the action record built on the stack (record = sp + 8, PSO3_ActionRecord_Init) */
enum {
    HUD_FRAME       = 0x1B0,
    REC_AT          = 0x008,
    REC_KIND        = 0x000,  /* 5, or 6 when the next entry has the same source */
    REC_SRC         = 0x004,  /* card slot state (0x4C bytes): +0 player, +1 kind, +8 card ref, +0x24 flags */
    REC_DST         = 0x050,
    REC_SLOT3       = 0x09C,
    REC_SLOT4       = 0x0E8,
    REC_ASSISTS     = 0x13A,  /* s16 list */
    REC_ASSIST_N    = 0x14C,  /* s32 */
    REC_CODE        = 0x150,  /* s8 = EQ_CODE (a card id) */
    REC_BYTE_B      = 0x151,
    REC_FLAGS       = 0x154,  /* u32 */
    REC_TEAM_GAIN   = 0x158,  /* u8 */
    REC_BYTE_B2     = 0x159,
    SS_PLAYER       = 0x00,
    SS_KIND         = 0x01,
    SS_CARD_ID      = 0x06,
    SS_CARD_REF     = 0x08,
    SS_SLOT_BYTE    = 0x15,
    SS_BYTE16       = 0x16,
    SS_STAT0        = 0x1C,
    SS_FLAGS        = 0x24,
};

/* client vtable slots (offsets into the table at CL_VTABLE) */
enum {
    VT_RELEASE      = 0x10,   /* (node, 1) */
    VT_PHASE        = 0x14,   /* (client) -> the battle phase */
    VT_RUN          = 0x1C,   /* (node) */
    VT_STATE_BITS   = 0x40,   /* (node) -> bit 0 = may act, bit 1 = needs the +0x61A0 object, bit 2, bit 3 */
    VT_PAD_TEST     = 0x48,   /* (client, mask, 0, 0) -> the pad mask is pressed */
};

/* the function tables behind G_CLIENT_FN_TABLES (K_ClientFnTables) */
enum {
    FNT_PHASE_FN    = 0x20,   /* u32[phase]: function run when a new phase starts */
    FNT_PENDING_A   = 0x50,   /* u32[]: one-shot functions, also the "phase not active" function (index 0) */
    FNT_PENDING_B   = 0x84,   /* u32[]: one-shot functions while participating */
};

/* pad masks and sound tested by ClientTick */
enum {
    PAD_TOGGLE      = 0x100,  /* toggles CL_FLAGS bit 3 */
    PAD_COUNT       = 0x400,  /* counted in CL_PAD400_COUNT */
    SE_PAD_TOGGLE   = 0x5144D,
};

/* the seat's player block bytes (PSO3_Battle_GetPlayerBlock38), besides BLK_AI */
enum {
    BLK_SIDE_0      = 0x02,   /* s8 */
    BLK_SIDE_1      = 0x03,   /* s8 */
    BLK_EXTRA_0     = 0x50,   /* s8 */
    BLK_EXTRA_1     = 0x51,   /* s8 */
};

/* the assist entry (PSO3_Battle_FindAssistEntry) and the target's slot table entry */
enum {
    AS_SLOT_ID      = 0x03,   /* s8 -> BattleSlotTable_Get */
    AS_CARDS        = 0x50,   /* s16[9] card refs, -1 ends */
    SL_ENTRY_SIZE   = 0x74,
    SL_COUNT        = 0x03,   /* s8 */
    SL_KEYS         = 0x64,   /* s16[] card refs compared with the source */
    SL_VALUES       = 0x54,   /* s16[] card ref taken when the key matches */
    CS_COUNT        = 0x18,   /* s8 count of the card state's refs */
    CS_REFS         = 0x08,   /* s16[] */
};

/* REC_FLAGS bits */
enum {
    RF_TEAM_GAIN    = 0x0010, /* the team gain is added */
    RF_NO_COPY_B    = 0x0008, /* REC_BYTE_B2 is not copied from REC_BYTE_B */
    RF_ID7D         = 0x0800,
    RF_SPECIAL_ID   = 0x1000,
    RF_VALUES       = 0x2000, /* the three values carried, none flagged (also: blocking condition) */
    RF_VALUES_FLAG  = 0x4000, /* the three values carried, one had bit 7 set */
    RF_LEVEL_UP     = 0x8000,
    SSF_NO_SLOT     = 0x02,   /* SS_FLAGS: no slot state found, ref only */
};

static void or32_p1e(CPUState* ctx, u32 a, u32 bits) { g_w32(ctx, a, g_u32(ctx, a) | bits); }
static void and32_p1e(CPUState* ctx, u32 a, u32 mask) { g_w32(ctx, a, g_u32(ctx, a) & mask); }
static u32 virtual_method(CPUState* ctx, u32 obj, u32 slot) { return g_u32(ctx, g_u32(ctx, obj + CL_VTABLE) + slot); }

/* An s8 effect value: bit 7 marks it (any = 1) and is cleared. */
static u32 strip_flag_p1e(s32 v, int* any)
{
    if (v & 0x80) { *any = 1; v &= 0x7F; }
    return (u32)v;
}

/** PSO3_BattleHud_Update - refresh the client's per-player HUD mirror and feed the queued "added effect"
 * entries to the battle display.
 * r3 = the battle client. First recomputes client+0x78: bit 1 (the seat is AI-played and GAME_HUD_SEAT equals
 * 0x8057C374), bit 0 (the seat's player block byte +7: the AI flag; on its rising edge the client gets +0x21C = 1
 * and the AI is notified), bit 2 (GAME_HUD_SEAT outside 0..3). Then for each seat i: copies its ruler's team
 * values, rolls the team EXP/level (?) pair to last frame's, mirrors bytes of the seat's player block, and for
 * every effect queue entry builds an action record (source/target slot states, assist list, level-up flags) and
 * pushes it to the first battle player's action queue (when AllPlayersHaveNoSCPos), with an OSReport line.
 * The queue is cleared after each seat (so only seat 0 sees the entries). No result.
 * Original 0x801ED300 PSO3_BattleHud_Update, 532 instructions, frame 0x1B0. */
void port_BattleHud_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, HUD_FRAME);
    const u32 rec = sp + REC_AT;
    const u32 rec_src = rec + REC_SRC, rec_dst = rec + REC_DST;

    /* ---- step 1: recompute the client's AI / HUD flag bits (CL_FLAGS bits 0..2) ---- */
    u32 blk = guest_call(ctx, K_Battle_GetPlayerBlock38, guest_call(ctx, K_Card_GetSeatIndex, self));
    if (blk && g_s8(ctx, blk + BLK_AI) && g_s32(ctx, K_HudSeat) == g_s32(ctx, K_HudSeatOther))
        or32_p1e(ctx, self + CL_FLAGS, 2);
    else
        and32_p1e(ctx, self + CL_FLAGS, ~2u);
    if (blk && g_s8(ctx, blk + BLK_AI)) {
        if (!(g_u32(ctx, self + CL_FLAGS) & 1)) {
            guest_call(ctx, K_BattlePlayer_Set21C, self, 1);
            guest_call(ctx, K_AI_NotifySeat, guest_call(ctx, K_Card_GetSeatIndex, self));
        }
        or32_p1e(ctx, self + CL_FLAGS, 1);
    } else {
        and32_p1e(ctx, self + CL_FLAGS, ~1u);
    }
    {
        const s32 hud = g_s32(ctx, K_HudSeat);
        if (hud >= 4 || hud < 0) or32_p1e(ctx, self + CL_FLAGS, 4);
        else and32_p1e(ctx, self + CL_FLAGS, ~4u);
    }
    /* step 2: battle mode 1..3 skips the assist slot lookup below */
    const s32 mode = g_s8(ctx, K_BattleState + BS_MODE);
    const int skip_assist_lookup = (mode >= 1 && mode < 4);

    for (u32 i = 0; i < 4; i++) {
        const u32 pb = self + i * PB_STRIDE;
        /* the seat's ruler values */
        if (guest_call(ctx, K_Battle_IsPlayerActive, i)) {
            g_w32(ctx, pb + PB_RULER_24, guest_call(ctx, K_TCardRuler_Get24, g_u32(ctx, K_RulerTable + 4 * i)));
            g_w32(ctx, pb + PB_RULER_20, guest_call(ctx, K_Object_Get20D, g_u32(ctx, K_RulerTable + 4 * i)));
        } else {
            g_w32(ctx, pb + PB_RULER_24, 0xFFFFFFFFu);
            g_w32(ctx, pb + PB_RULER_20, 0xFFFFFFFFu);
        }
        g_w32(ctx, pb + PB_INDEX, i);
        /* the two team values: keep last frame's, take the new ones */
        for (u32 t = 0; t < 2; t++) {
            g_w32(ctx, pb + PB_TEAM_A_PREV + 4 * t, g_u32(ctx, pb + PB_TEAM_A + 4 * t));
            g_w32(ctx, pb + PB_TEAM_B_PREV + 4 * t, g_u32(ctx, pb + PB_TEAM_B + 4 * t));
            g_w32(ctx, pb + PB_TEAM_A + 4 * t, g_u32(ctx, K_BattleState + BS_TEAM_A + 4 * t));
            g_w32(ctx, pb + PB_TEAM_B + 4 * t, (u32)g_s8(ctx, K_BattleState + BS_TEAM_B + t));
        }
        /* bytes of the seat's player block */
        blk = guest_call(ctx, K_Battle_GetPlayerBlock38, i);
        if (blk) {
            for (u32 j = 0; j < 2; j++) {
                s32 a = g_s8(ctx, blk + j), b = 0;
                const s32 phase = (s32)guest_call(ctx, virtual_method(ctx, self, VT_PHASE), self);
                if (phase >= 3 && guest_call(ctx, K_Battle_GetActivePlayerBlock, i)) {   /* (the original also tests j <= 1) */
                    s32 side = (s32)j;
                    if (guest_call(ctx, K_Battle_GetPlayerBlockIfActive, i)) side = 1 - (s32)j;
                    if (side == 0) { a = g_s8(ctx, blk + BLK_SIDE_0); b = g_s8(ctx, blk + BLK_EXTRA_0); }
                    else           { a = g_s8(ctx, blk + BLK_SIDE_1); b = g_s8(ctx, blk + BLK_EXTRA_1); }
                }
                g_w32(ctx, pb + PB_SIDE_A + 4 * j, (u32)a);
                g_w32(ctx, pb + PB_SIDE_B + 4 * j, (u32)b);
            }
            g_w32(ctx, pb + PB_TEAM_TRIPLE + 0x0, (u32)g_s8(ctx, blk + BLK_SIDE_0));
            g_w32(ctx, pb + PB_TEAM_TRIPLE + 0x4, (u32)g_s8(ctx, blk + BLK_SIDE_0));
            g_w32(ctx, pb + PB_TEAM_TRIPLE + 0x8, (u32)g_s8(ctx, blk + BLK_SIDE_1));
            g_w32(ctx, pb + PB_TEAM_TRIPLE + 0xC, (u32)g_s8(ctx, blk + BLK_SIDE_0));
        } else {
            for (u32 j = 0; j < 2; j++) {
                g_w32(ctx, pb + PB_SIDE_A + 4 * j, 0);
                g_w32(ctx, pb + PB_SIDE_B + 4 * j, 0);
            }
            for (u32 k = 0; k < 4; k++) g_w32(ctx, pb + PB_TEAM_TRIPLE + 4 * k, 0);
        }

        /* ---- step 3: turn each queued effect entry into an action record for the battle display ---- */
        for (u32 n = 0; (s32)n < (s32)guest_call(ctx, K_EffectQueue_GetCount); n++) {
            const u32 e = K_EffectQueue + n * EQ_SIZE;
            const s32 src_ref = g_s16(ctx, e + EQ_SRC);
            if (src_ref == -1 && g_s16(ctx, e + EQ_DST) == -1 && g_u8(ctx, e + EQ_KIND) == 4 && g_u8(ctx, e + EQ_CODE) == 0x7E)
                continue;
            const u32 src = guest_call(ctx, K_Card_FindSlotByIdOffset220, self, (u32)src_ref);
            const u32 dst = guest_call(ctx, K_Card_FindSlotByIdOffset220, self, (u32)g_s16(ctx, e + EQ_DST));
            u32 state = 0;
            if (src)
                state = guest_call(ctx, K_BattleCtx_GetCardStatePtr_Thunk, self,
                                   (u32)g_s8(ctx, src + SS_KIND), (u32)g_s8(ctx, src + SS_PLAYER));
            guest_call(ctx, K_TCardAIAnalysis_SetFlagsFromSlot, self, e, src, dst);
            const u32 crec = guest_call(ctx, K_Battle_GetCardRecordForPlayer, (u32)g_s16(ctx, e + EQ_SRC), 0xFFFFFFFFu);
            const s32 count = (s32)guest_call(ctx, K_EffectQueue_GetCount, crec);
            const int same_src_next = (s32)(n + 1) < count && g_s16(ctx, e + EQ_SRC) == g_s16(ctx, e + EQ_SIZE + EQ_SRC);
            if (!src && !dst) continue;

            guest_call(ctx, K_ActionRecord_Init, rec);
            g_w32(ctx, rec + REC_KIND, same_src_next ? 6 : 5);
            if (src) {
                guest_call(ctx, K_CardSlotState_Copy, rec_src, src);
            } else {
                const s32 ref = g_s16(ctx, e + EQ_SRC);
                g_w16(ctx, rec_src + SS_CARD_REF, (u32)ref);
                or32_p1e(ctx, rec_src + SS_FLAGS, SSF_NO_SLOT);
                g_w8(ctx, rec_src + SS_PLAYER, guest_call(ctx, K_CardHandle_GetPlayerIndex_b, (u32)ref));
            }
            if (dst) {
                guest_call(ctx, K_CardSlotState_Copy, rec_dst, dst);
            } else {
                const s32 ref = g_s16(ctx, e + EQ_DST);
                g_w16(ctx, rec_dst + SS_CARD_REF, (u32)ref);
                or32_p1e(ctx, rec_dst + SS_FLAGS, SSF_NO_SLOT);
                g_w8(ctx, rec_dst + SS_PLAYER, guest_call(ctx, K_CardHandle_GetPlayerIndex_b, (u32)ref));
            }
            g_w8(ctx, rec_dst + SS_BYTE16, g_u8(ctx, e + EQ_BYTE4));
            g_w8(ctx, rec + REC_CODE, g_u8(ctx, e + EQ_CODE));
            g_w32(ctx, rec + REC_FLAGS, g_u8(ctx, e + EQ_KIND));
            g_w8(ctx, rec + REC_BYTE_B, g_u8(ctx, e + EQ_BYTE_B));
            const u32 assist = guest_call(ctx, K_Battle_FindAssistEntry, (u32)g_s16(ctx, rec_src + SS_CARD_REF));

            if (g_u8(ctx, e + EQ_KIND) & 0xA0) {          /* the entry carries three values */
                int any = 0;
                const u32 v0 = strip_flag_p1e(g_s8(ctx, e + EQ_STAT0 + 0), &any);
                const u32 v1 = strip_flag_p1e(g_s8(ctx, e + EQ_STAT0 + 1), &any);
                const u32 v2 = strip_flag_p1e(g_s8(ctx, e + EQ_STAT0 + 2), &any);
                g_w8(ctx, rec_dst + SS_STAT0 + 0, v0);
                g_w8(ctx, rec_dst + SS_STAT0 + 2, v1);       /* (the second and third swap places) */
                g_w8(ctx, rec_dst + SS_STAT0 + 1, v2);
                or32_p1e(ctx, rec + REC_FLAGS, any ? RF_VALUES_FLAG : RF_VALUES);
            }
            if (g_u32(ctx, rec + REC_FLAGS) & RF_TEAM_GAIN) {      /* the team gain of the source's team */
                const s32 team = (s32)guest_call(ctx, K_Battle_GetPlayerTeam, self, (u32)g_s8(ctx, rec_src + SS_PLAYER));
                int level_up = 0;
                u32 gain = 0;
                for (s32 t = 0; t < 2; t++) {
                    if (t != team) continue;
                    const u32 q = pb + 4 * (u32)t;
                    if (g_s32(ctx, q + PB_TEAM_B_PREV) < g_s32(ctx, q + PB_TEAM_B)) level_up = 1;
                    gain += g_u32(ctx, q + PB_TEAM_A) - g_u32(ctx, q + PB_TEAM_A_PREV);
                }
                g_w8(ctx, rec + REC_TEAM_GAIN, gain);
                if (level_up) or32_p1e(ctx, rec + REC_FLAGS, RF_LEVEL_UP);
            }
            if (!(g_u32(ctx, rec + REC_FLAGS) & RF_NO_COPY_B))
                g_w8(ctx, rec + REC_BYTE_B2, g_u8(ctx, rec + REC_BYTE_B));
            if (g_s8(ctx, rec + REC_CODE) > 0) {
                if (guest_call(ctx, K_Card_IsSpecialId, (u32)g_s8(ctx, rec + REC_CODE))) or32_p1e(ctx, rec + REC_FLAGS, RF_SPECIAL_ID);
                if (guest_call(ctx, K_Card_IsId7d, (u32)g_s8(ctx, rec + REC_CODE)))     or32_p1e(ctx, rec + REC_FLAGS, RF_ID7D);
            }
            if (guest_call(ctx, K_Card_HasBlockingCondition, (u32)g_s8(ctx, rec + REC_CODE)))
                or32_p1e(ctx, rec + REC_FLAGS, RF_VALUES);

            /* the assist list */
            if (assist) {
                g_w8(ctx, rec_src + SS_SLOT_BYTE, guest_call(ctx, K_BattleSlotTable_Get, (u32)g_s8(ctx, assist + AS_SLOT_ID)));
                g_w32(ctx, rec + REC_ASSIST_N, 0);
                if (state) {
                    for (s32 k = 0; k < g_s8(ctx, state + CS_COUNT); k++) {
                        const s32 v = g_s16(ctx, state + CS_REFS + 2 * (u32)k);
                        if (v == -1) continue;
                        g_w16(ctx, rec + REC_SLOT3 + SS_CARD_REF, (u32)v);
                        const u32 cnt = g_u32(ctx, rec + REC_ASSIST_N);
                        g_w16(ctx, rec + REC_ASSISTS + 2 * cnt, (u32)v);
                        g_w32(ctx, rec + REC_ASSIST_N, g_u32(ctx, rec + REC_ASSIST_N) + 1);
                    }
                } else {
                    for (u32 k = 0; k < 9; k++) {
                        const s32 v = g_s16(ctx, assist + AS_CARDS + 2 * k);
                        if (v == -1) break;
                        g_w16(ctx, rec + REC_SLOT3 + SS_CARD_REF, (u32)v);
                        g_w16(ctx, rec + REC_ASSISTS + 2 * k, (u32)v);
                        g_w32(ctx, rec + REC_ASSIST_N, g_u32(ctx, rec + REC_ASSIST_N) + 1);
                    }
                }
            }
            /* the target's slot in its owner's slot table */
            if (g_s8(ctx, rec_dst + SS_PLAYER) >= 0 && g_s8(ctx, rec_dst + SS_KIND) >= 0) {
                const u32 sub = guest_call(ctx, K_BattleSlot_GetSubAe4, (u32)g_s8(ctx, rec_dst + SS_PLAYER));
                s32 kind = g_s8(ctx, rec_dst + SS_KIND);
                if (kind > 0) kind -= 6;
                const u32 base = sub + (u32)(kind * SL_ENTRY_SIZE);
                const s32 ref = g_s16(ctx, rec_src + SS_CARD_REF);
                for (s32 m = 0; !skip_assist_lookup && m < g_s8(ctx, base + SL_COUNT); m++) {
                    if (ref == g_s16(ctx, base + SL_KEYS + 2 * (u32)m)) {
                        g_w16(ctx, rec + REC_SLOT4 + SS_CARD_REF, (u32)g_s16(ctx, base + SL_VALUES + 2 * (u32)m));
                        break;
                    }
                }
            }
            /* last step of the entry: push the record to the first battle player's action queue */
            u32 owner = 0;
            for (u32 m = 0; m < 4; m++) {
                const u32 po = guest_call(ctx, K_Battle_GetPlayerObj, m);
                if (!po) continue;
                owner = guest_call(ctx, K_Obj_Get61A0, po);
                if (owner) break;
            }
            if (owner && guest_call(ctx, K_Battle_AllPlayersHaveNoSCPos, owner)) {
                const u32 aff = dst ? (u32)g_s16(ctx, dst + SS_CARD_ID) : 0;
                const u32 srcid = src ? (u32)g_s16(ctx, src + SS_CARD_ID) : 0;
                ctx->cr &= ~0x02000000u;                  /* crclr cr1eq: no float varargs */
                guest_call(ctx, K_OSReport, K_OSReportAdded, n, srcid, aff);
                guest_call(ctx, K_ActionRecordQueue_Push, guest_call(ctx, K_Obj_GetSub20, owner), rec);
            }
        }
        guest_call(ctx, K_EffectQueue_Clear);
    }
    port_frame_leave(ctx, HUD_FRAME);
}

/* release a request node: virtual slot 0x10 (node, 1) */
static void release_p1e(CPUState* ctx, u32 node) { guest_call(ctx, virtual_method(ctx, node, VT_RELEASE), node, 1); }
static u32 state_bits_p1e(CPUState* ctx, u32 node) { return guest_call(ctx, virtual_method(ctx, node, VT_STATE_BITS), node); }

/* The +0x40 bit 1 check shared by both run paths of ClientTick: with that bit the node only runs when the client
 * object's +0x61A0 object answers CallVf12 with the client. Returns 0 = do not run. */
static int may_run_p1e(CPUState* ctx, u32 self, u32 node)
{
    if (!(state_bits_p1e(ctx, node) & 2)) return 1;
    if (!guest_call(ctx, K_Obj_Get61A0, self)) return 0;
    return guest_call(ctx, K_Object_CallVf12_Thunk, guest_call(ctx, K_Obj_Get61A0, self), self) != 0;
}

/** PSO3_Battle_ClientTick - the battle client's per-frame update (virtual slot of TCardPlayerSub).
 * r3 = the battle client. Counts frames (nothing more before the third); outside figure animations reads the
 * pad (0x100 toggles +0x78 bit 3 with a sound, 0x400 counts +0x7C); seat 0 checks every player's pending
 * packet timeouts; then when the client's seat is active: HUD update, active player sub, state record sync,
 * the ready flag (+0x58), and the phase machine on +0x50 (request state 0..2): phase changes reset the phase
 * timers, pick the timer code, run the phase's table function (0x8046D970 + 4 * phase) or issue a card
 * request; otherwise the last request node of the +0x10 chain is driven by its state bits (virtual 0x40)
 * and run (virtual 0x1C) / released (virtual 0x10). No result.
 * Original 0x801EE4E0 PSO3_Battle_ClientTick, 577 instructions (frame 0x20, no locals used). */
static void clienttick_body_p1e(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 tables = K_ClientFnTables;

    const u32 old_ticks = g_u32(ctx, self + CL_TICKS);
    g_w32(ctx, self + CL_TICKS, old_ticks + 1);
    if (g_u32(ctx, self + CL_TICKS) < 3) {
        /* 2026-11-22: the original returns here with r3 = the old tick count (lwz r3,0x74(r3)) and r4 = 0x80470000
         * (lis r4,-0x7fb9) - a caller reads them: leaving r3 = self changed an online replay's sends
         * (online_mod_test, PSO_PORT_VERIFY: only r3 differed) */
        ctx->gpr[3] = old_ticks;
        ctx->gpr[4] = 0x80470000u;
        ctx->gpr[0] = old_ticks + 1;
        return;
    }

    /* the pad (host-side: reads the controller) */
    if (!guest_call(ctx, K_Battle_AnyFigureBusy, 0)) {
        if (guest_call(ctx, virtual_method(ctx, self, VT_PAD_TEST), self, PAD_TOGGLE, 0, 0)) {
            guest_call(ctx, K_SE_Play, SE_PAD_TOGGLE, 0, 0, 0);
            const u32 f = g_u32(ctx, self + CL_FLAGS);
            g_w32(ctx, self + CL_FLAGS, (f & 8) ? (f & ~8u) : (f | 8));
        }
        if (guest_call(ctx, virtual_method(ctx, self, VT_PAD_TEST), self, PAD_COUNT, 0, 0))
            g_w32(ctx, self + CL_PAD400_COUNT, g_u32(ctx, self + CL_PAD400_COUNT) + 1);
    }
    if ((s16)guest_call(ctx, K_Card_GetSeatIndex, self) == 0) {
        for (u32 i = 0; i < 4; i++) {
            ctx->gpr[30] = i;                                   /* the original's loop counter lives in r30 */
            const u32 po = guest_call(ctx, K_Battle_GetPlayerObj, i);
            if (po) guest_call(ctx, K_PendingPackets_CheckTimeouts, po);
        }
        ctx->gpr[30] = 4;
    }
    if (!guest_call(ctx, K_Battle_AnyPlayerActiveHas104, self)) return;
    guest_call(ctx, K_Battle_GetPlayerObjWithThunk);
    guest_call(ctx, K_BattleHud_Update, self);
    guest_call(ctx, K_Battle_GetActivePlayerSub, self);
    guest_call(ctx, K_BattlePlayer_SyncStateRecords, self);
    u32 ready = 0;
    ctx->gpr[30] = 0;                                           /* r30 = the ready flag */
    if (guest_call(ctx, K_Battle_IsPlayersPhaseTurn, self, 0xFFFFFFFFu) && guest_call(ctx, K_Battle_AllPlayersReady, self))
        ready = 1;
    ctx->gpr[30] = ready;
    g_w32(ctx, self + CL_READY, ready);
    {
        const s32 st = g_s32(ctx, self + CL_REQ_STATE);
        if (st >= 3 || st < 0) return;
    }
    if (g_u32(ctx, self + CL_WAIT) != 0) g_w32(ctx, self + CL_WAIT, g_u32(ctx, self + CL_WAIT) - 1);
    else guest_call(ctx, K_TCardAeNode_NotifyOwner, self);

    /* a pending one-shot table function, indexed by the phase timer's first word */
    if (g_u32(ctx, self + CL_PENDING_FN) != 0) {
        u32 table = tables + FNT_PENDING_A;
        if (guest_call(ctx, K_Battle_IsPlayerParticipating, self) && guest_call(ctx, K_Global_Return1E, self))
            table = tables + FNT_PENDING_B;
        if (g_u32(ctx, table + 4 * g_u32(ctx, self + CL_TIMER_A)) != 0) {
            const u32 last = guest_call(ctx, K_List_Walk10, self);
            guest_call(ctx, g_u32(ctx, table + 4 * g_u32(ctx, self + CL_TIMER_A)), last, table);
        }
        g_w32(ctx, self + CL_PENDING_FN, 0);
        return;
    }

    guest_call(ctx, K_Battle_CheckAllReadyAndIdle, self);
    {
        const u32 ruler = g_u32(ctx, K_RulerTable + 4 * (u32)g_s16(ctx, self + CL_SEAT));
        if (ruler && guest_call(ctx, K_Object_Get30Bit0, ruler)) g_w32(ctx, self + CL_RULER_FRAMES, 0);
        else g_w32(ctx, self + CL_RULER_FRAMES, g_u32(ctx, self + CL_RULER_FRAMES) + 1);
    }
    g_w32(ctx, self + CL_FRAMES, g_u32(ctx, self + CL_FRAMES) + 1);

    if (guest_call(ctx, K_Action_CheckFields, self, 1)) {
        /* ---- a phase step is due ---- */
        int issue = 0;
        if (g_u32(ctx, self + CL_CHILD) != 0) {
            const u32 last = guest_call(ctx, K_List_FindLastKind2, self);
            const u32 child = g_u32(ctx, self + CL_CHILD);
            if (last != child) {
                if (child) release_p1e(ctx, child);
                g_w32(ctx, self + CL_REQ_STATE, 0);
            }
        }
        if (!guest_call(ctx, K_Battle_PlayerHasPendingMove, self)) return;
        ctx->gpr[30] = 0;                                       /* r30 = the issue flag */

        const int bit1 = guest_call(ctx, K_Object_Get78Bit1, self) != 0;
        const s32 ph = g_s32(ctx, self + CL_PHASE);
        if ((!bit1 || ph == 8 || ph == 9) && (g_u32(ctx, self + CL_PHASE_FLAGS) & 1)) {
            g_w32(ctx, self + CL_OUT_FLAGS, 0);
            const s32 ph2 = g_s32(ctx, self + CL_PHASE);
            if ((g_u32(ctx, self + CL_PHASE_FLAGS) & 2) && ph2 != 9 && ph2 != 0xA) {
                /* phase restart */
                g_w32(ctx, self + CL_PHASE_RUNS, 0);
                g_w32(ctx, self + CL_FIELD_108, 0);
                g_w32(ctx, self + CL_PREV_PHASE, g_u32(ctx, self + CL_PHASE));
                g_w32(ctx, self + CL_REQ_STATE, 2);
                g_w32(ctx, self + CL_PREV_FLAGS, g_u32(ctx, self + CL_PHASE_FLAGS));
                if (g_u32(ctx, self + CL_CHILD)) release_p1e(ctx, g_u32(ctx, self + CL_CHILD));
                if (guest_call(ctx, K_AssistList_ReadForPhase_Thunk, self)) {
                    const s32 p = g_s32(ctx, self + CL_PHASE);
                    if (p != 0xA && p != 9) or32_p1e(ctx, self + CL_OUT_FLAGS, 2);
                }
            } else {
                /* a new phase */
                guest_call(ctx, K_TCardRuler_PhaseTimerReset, self + CL_TIMER_A);
                guest_call(ctx, K_TCardRuler_PhaseTimerReset, self + CL_TIMER_B);
                if (g_s32(ctx, self + CL_PHASE) != g_s32(ctx, self + CL_PREV_PHASE) ||
                    g_s32(ctx, self + CL_PREV_FLAGS) != g_s32(ctx, self + CL_PHASE_FLAGS))
                    g_w32(ctx, self + CL_FIELD_70, 0);
                if (g_s32(ctx, self + CL_PHASE) == 1 && guest_call(ctx, K_Battle_GetPlayerTeam, self, 0xFFFFFFFFu) == 0 &&
                    !guest_call(ctx, K_Scene_IsCardBattle))    /* (r3 = the team, 0: the callee ignores it) */
                    g_w32(ctx, self + CL_TIMER_CODE, 0xA);
                else
                    g_w32(ctx, self + CL_TIMER_CODE, guest_call(ctx, K_Map_TimerCode, g_u32(ctx, self + CL_PHASE)));
                g_w32(ctx, self + CL_PREV_PHASE, g_u32(ctx, self + CL_PHASE));
                g_w32(ctx, self + CL_PREV_FLAGS, g_u32(ctx, self + CL_PHASE_FLAGS));
                g_w32(ctx, self + CL_REQ_STATE, 1);
                if (g_u32(ctx, self + CL_CHILD)) {
                    release_p1e(ctx, g_u32(ctx, self + CL_CHILD));
                    g_w32(ctx, self + CL_PHASE_RUNS, 0);
                    g_w32(ctx, self + CL_FIELD_108, 0);
                }
                g_w32(ctx, self + CL_FRAMES, 0);
                const int assists = guest_call(ctx, K_AssistList_ReadForPhase_Thunk, self) != 0;
                const s32 p = g_s32(ctx, self + CL_PHASE);
                if (assists && p != 0xA && p != 9) {
                    or32_p1e(ctx, self + CL_OUT_FLAGS, 2);
                    issue = 1;
                    ctx->gpr[30] = 1;
                } else {
                    guest_call(ctx, K_AssistList_ReadForPhase_Thunk, self);
                    const u32 fn = g_u32(ctx, tables + FNT_PHASE_FN + 4 * g_u32(ctx, self + CL_PHASE));
                    if (fn) {
                        guest_call(ctx, fn, self);           /* r4 = the callee's leftover, as in the original */
                        g_w32(ctx, self + CL_PHASE_RUNS, g_u32(ctx, self + CL_PHASE_RUNS) + 1);
                    }
                }
            }
        } else {
            /* the phase is not active: reset */
            g_w32(ctx, self + CL_OUT_FLAGS, 0);
            g_w32(ctx, self + CL_TIMER_CODE, 0);
            g_w32(ctx, self + CL_PHASE_RUNS, 0);
            g_w32(ctx, self + CL_FIELD_108, 0);
            g_w32(ctx, self + CL_PREV_PHASE, g_u32(ctx, self + CL_PHASE));
            g_w32(ctx, self + CL_PREV_FLAGS, g_u32(ctx, self + CL_PHASE_FLAGS));
            g_w32(ctx, self + CL_REQ_STATE, 0);
            g_w32(ctx, self + CL_FRAMES, 0);
            if (g_s32(ctx, self + CL_PHASE) == 8 && guest_call(ctx, K_AssistList_ReadForPhase_Thunk, self))
                or32_p1e(ctx, self + CL_OUT_FLAGS, 2);
            if (g_s32(ctx, self + CL_PREV_PHASE) != 8 &&
                (!guest_call(ctx, K_Battle_IsPlayerParticipating, self) || guest_call(ctx, K_Object_Get78Bit1, self))) {
                if (g_u32(ctx, self + CL_CHILD) != 0) {
                    const u32 last = guest_call(ctx, K_List_FindLastKind2, self);
                    const u32 child = g_u32(ctx, self + CL_CHILD);
                    if (last != child && child) release_p1e(ctx, child);
                }
                if (g_u32(ctx, self + CL_CHILD) == 0 && g_u32(ctx, tables + FNT_PENDING_A) != 0) {
                    g_w32(ctx, self + CL_TIMER_A, 0);
                    guest_call(ctx, g_u32(ctx, tables + FNT_PENDING_A), self);
                    g_w32(ctx, self + CL_PHASE_RUNS, g_u32(ctx, self + CL_PHASE_RUNS) + 1);
                }
            } else {
                if (g_u32(ctx, self + CL_CHILD)) release_p1e(ctx, g_u32(ctx, self + CL_CHILD));
            }
        }
        /* common tail */
        if (g_s32(ctx, self + CL_PREV_PHASE) == 8 && guest_call(ctx, K_Battle_TeamHasUsableDefense, self))
            or32_p1e(ctx, self + CL_OUT_FLAGS, 1);
        g_w32(ctx, self + CL_STAMP, g_u32(ctx, K_ClientStamp));
        if (issue) {
            guest_call(ctx, K_CardClient_IssueRequest, self, 0);
            g_w32(ctx, self + CL_REQ_STATE, 2);
        }
        return;
    }

    /* ---- no phase step: drive the current request node ---- */
    if (g_s32(ctx, self + CL_REQ_STATE) == 2) return;
    if (g_s32(ctx, self + CL_PREV_PHASE) != 0xA && !guest_call(ctx, K_Video_IsModeFlag_Thunk, self) &&
        !guest_call(ctx, K_Object_Get78Bit1, self)) {
        guest_call(ctx, K_CardClient_IssueRequest, self, 0);
        g_w32(ctx, self + CL_REQ_STATE, 2);
        if (g_u32(ctx, self + CL_CHILD)) release_p1e(ctx, g_u32(ctx, self + CL_CHILD));
    }
    u32 node = self;                                   /* the last node of the +0x10 chain */
    while (node && g_u32(ctx, node + CL_CHILD)) node = g_u32(ctx, node + CL_CHILD);
    ctx->gpr[30] = node;                               /* the original walks the chain in r30 */

    int run = -1;                                      /* -1 = skip to the release check */
    if ((state_bits_p1e(ctx, node) & 5) || !guest_call(ctx, K_Battle_AnyFigureBusy, 1)) {
        if (state_bits_p1e(ctx, node) & 1) {
            int may_act = 0;
            ctx->gpr[31] = 0;                          /* the original keeps may_act in r31 */
            if (guest_call(ctx, K_Battle_IsPlayerParticipating, self))
                may_act = 1;
            else if ((state_bits_p1e(ctx, node) & 8) && guest_call(ctx, K_Battle_CheckPlayerMayActNow, self))
                may_act = 1;
            ctx->gpr[31] = (u32)may_act;
            if (may_act || guest_call(ctx, K_Object_ProcessSub30, self)) {
                if (!may_act) g_w32(ctx, self + CL_WAIT, 5);
                if (guest_call(ctx, K_Battle_IsPlayerParticipating, self) && guest_call(ctx, K_Battle_AllPlayersReady, self))
                    run = 1;
                else
                    run = may_run_p1e(ctx, self, node);
            }
        } else {
            if (guest_call(ctx, K_Battle_IsPlayerParticipating, self)) run = 1;
            else run = may_run_p1e(ctx, self, node);
        }
    }
    if (run == 1) guest_call(ctx, virtual_method(ctx, node, VT_RUN), node);
    if (guest_call(ctx, K_Object_Get4B, node) && node) release_p1e(ctx, node);
}

/** PSO3_Battle_ClientTick wrapper (2026-11-22): the original keeps r29 = the client, r31 = its function tables
 * (0x8046D950) and r30 = its loop counter / ready flag / issue flag in callee-saved registers during every call;
 * callees spill them into their frames and later uninitialised stack reads (packet padding) pick them up - an
 * online replay's sends differed by 8 bytes with r29..r31 left as the caller's. Same values here, restored on return. */
void port_Battle_ClientTick(CPUState* ctx)
{
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + CL_TICKS) + 1 >= 3) { ctx->gpr[29] = self; ctx->gpr[31] = K_ClientFnTables; }
    clienttick_body_p1e(ctx);
    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
}
