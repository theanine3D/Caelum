/* nkcmd1.c - network: received-command handlers (Net_Cmd*) in 0x80091140..0x80093940.
 *
 * Each handler gets the received packet (a guest pointer) in r3 (a few get a second value in r4) and
 * updates the battle/lobby state or the on-screen windows. Every handler here is called by the command
 * dispatcher; see port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

/* ---- callees ---- */
static const u32 K_memset                  = SDK_memset;
static const u32 K_memmove                 = SDK_memmove;
static const u32 K_strncpy                 = SDK_strncpy;
static const u32 K_Nop2                    = PSO3_Nop2;   /* debug print, does nothing but spill its arguments */
static const u32 K_UIObject_MarkForDelete  = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_Scene_GetCurrentSub     = PSO3_Scene_GetCurrentSub_8011BAB0;
static const u32 K_Battle_TeardownAllObjects = PSO3_Battle_TeardownAllObjects;
static const u32 K_AllocAndGetWidgetPos    = PSO3_AllocAndGetWidgetPos;
static const u32 K_TWindow_CopyEntryStrAlloc = PSO3_TWindow_CopyEntryStrAlloc;
static const u32 K_TWindow_UpdateHelper88  = PSO3_TWindow_UpdateHelper88;
static const u32 K_TWindow_AddLine         = PSO3_TWindow_AddLine;
static const u32 K_TWindow_SetEntryTextFromGroup6 = PSO3_TWindow_SetEntryTextFromGroup6;
static const u32 K_TWindow_SyncRectFromTarget = PSO3_TWindow_SyncRectFromTarget_8014E8F0;
static const u32 K_QuestWindow_New_Thunk   = PSO3_QuestWindow_New_Thunk;
static const u32 K_TWindowTournament_Create = PSO3_TWindowTournament_Create;
static const u32 K_UiLayout_GetWidgetPos   = PSO3_UiLayout_GetWidgetPos;
static const u32 K_UI_TeardownAllMenuObjects = PSO3_UI_TeardownAllMenuObjects;
static const u32 K_Window_ApplyPresetForPlayerSlot = PSO3_Window_ApplyPresetForPlayerSlot;
static const u32 K_TObjPlayer_GetBySlot    = PSO3_TObjPlayer_GetBySlot_800D7910;
static const u32 K_TObjPlayer_GetOrCreateStatusObj3B4 = PSO3_TObjPlayer_GetOrCreateStatusObj3B4;
static const u32 K_PlayerBattleCtx_Create  = PSO3_PlayerBattleCtx_Create;
static const u32 K_PlayerBattleCtx_FillFromIdentity = PSO3_PlayerBattleCtx_FillFromIdentity;
static const u32 K_PlayerBattleCtx_Destroy = PSO3_PlayerBattleCtx_Destroy;
static const u32 K_PlayerBattleCtx_Set     = PSO3_PlayerBattleCtx_Set;
static const u32 K_Struct_InitStatus       = PSO3_Struct_InitStatus;
static const u32 K_Battle_SetSessionToken  = PSO3_Battle_SetSessionToken;
static const u32 K_AreaRef_SetArea         = PSO3_AreaRef_SetArea;
static const u32 K_CardMode_Change         = PSO3_CardMode_Change;
static const u32 K_CardBattle_SetActive    = PSO3_CardBattle_SetActive;
static const u32 K_Object_TrySetGlobal     = PSO3_Object_TrySetGlobal;
static const u32 K_PhaseCounter_Create     = PSO3_PhaseCounter_Create;
static const u32 K_BattleField_UpdateFromPacket = PSO3_BattleField_UpdateFromPacket;
static const u32 K_Battle_ClearPendingTransition = PSO3_Battle_ClearPendingTransition;
static const u32 K_TCardRuler_Alloc        = PSO3_TCardRuler_Alloc;
static const u32 K_TCardRuler_InitFromPacket = PSO3_TCardRuler_InitFromPacket;
static const u32 K_TCardRuler_FullStateUpdate = PSO3_TCardRuler_FullStateUpdate;
static const u32 K_TCardRuler_PartialStateUpdate = PSO3_TCardRuler_PartialStateUpdate;
static const u32 K_QuestThread_Create      = PSO3_QuestThread_Create;
static const u32 K_Heap_Alloc              = PSO3_Heap_Alloc_80134514;
static const u32 K_TAdScrollWinGC_Ctor     = PSO3_TAdScrollWinGC_Ctor;
static const u32 K_Flag_TrySetBit1         = PSO3_Flag_TrySetBit1;
static const u32 K_Net_HandleModeRecord    = PSO3_Net_HandleModeRecord;
static const u32 K_SysAlloc2               = PSO3_SysAlloc2_8002C6BC;
static const u32 K_CardTexAram_LoadSlotTex = PSO3_CardTexAram_LoadSlotTex;
static const u32 K_SysFreeIfNotNull        = PSO3_SysFreeIfNotNull_8002C674;
static const u32 K_Net_SndB9_RelayAck      = PSO3_Net_SndB9_RelayAck;
static const u32 K_Net_SndB8_RoomDataAck   = PSO3_Net_SndB8_RoomDataAck;
static const u32 K_Net_SndB7_TurnStartAck  = PSO3_Net_SndB7_TurnStartAck;
static const u32 K_Net_Snd99_ServerTimeAck = PSO3_Net_Snd99_ServerTimeAck;
static const u32 K_TurnStart_ProcessPacket = PSO3_TurnStart_ProcessPacket;
static const u32 K_Battle_SetTurnParams    = PSO3_Battle_SetTurnParams;
static const u32 K_Battle_SetTurnExtra     = PSO3_Battle_SetTurnExtra;
static const u32 K_RankingData_StoreFromPacket = PSO3_RankingData_StoreFromPacket;
static const u32 K_RankingSummary_StoreFromPacket = PSO3_RankingSummary_StoreFromPacket;
static const u32 K_Clock_SyncServerTime    = PSO3_Clock_SyncServerTime;
static const u32 K_SetCard_ProcessPacket   = PSO3_SetCard_ProcessPacket;

/* ---- globals (r13-relative) ---- */
enum {
    G_EVENT_FLAGS     = -0x4080,   /* u32 event flag bits (Cmd 0x20 trigger ORs bit 0x20 in) */
    G_GAME_READY      = -0x55f0,   /* u16: 1 once the game-ready command (0x45) arrived */
    G_MENU_STATE      = -0x5998,   /* s32 lobby/menu state number set by several commands */
    G_BATTLE_STATE    = -0x599c,   /* s32 set to 6 by the battle-start command */
    G_NET_HANDLE      = -0x59b0,   /* the network connection handle passed to the Snd* acks */
    G_MY_SLOT         = -0x5bb8,   /* s32 this player's battle slot */
    G_UI_RULER        = -0x592c,   /* TCardRuler object (card-battle board), or 0 */
    G_UI_TOURNAMENT   = -0x5930,   /* tournament list window, or 0 */
    G_UI_LIST_WIN     = -0x5958,   /* current list window (team/info list), or 0 */
    G_UI_SAVED_5954   = -0x5954,   /* a window slot Cmd37 shields from the teardown */
    G_UI_INFO_TEXT    = -0x5924,   /* scrolling info-text window, or 0 */
    G_UI_PENDING_5950 = -0x5950    /* (cleared by Battle_ClearPendingTransition) */
};

/* ---- file-local small state used by the lobby-list commands ---- */
enum {
    G_TEAMSEL_INIT  = -0x58cc,     /* s8 "lazy init done" flag, Cmd 0x42 */
    G_TEAMSEL_STR   = -0x58d0,     /* pointer to the string used as window title, Cmd 0x42 */
    G_INFOCNT_INIT  = -0x58d4,     /* s8 "lazy init done" flag, info counter command */
    G_INFOCNT_STR   = -0x58d8,     /* pointer to the string used as window title */
    G_INFOCNT_VALUE = -0x59a0      /* u16 value copied from the info counter packet */
};

/* TObject: vtable pointer, and its slot 2 (deleting destructor: obj, 1); TObjPlayer: room/guild id */
enum { OBJ_VTABLE = 0x18, VT_DTOR = 0x08, PLAYER_ID_DB0 = 0xDB0, STATUS_REC_BYTE = 0x10 };

/* player name table: 12 slots of 16 bytes (the names of the players in the room) */
#define PLAYER_NAMES   LISADDI(-0x7fb6, -0xd78)
#define PLAYER_NAME_LEN 16u
#define EMPTY_STRING   (GUEST_R2 + (u32)(s32)(-0x6e70))      /* "" */

/* some window / UI objects keep flag bits in a u16 at +0x74 */
enum { UIOBJ_FLAGS = 0x74, UIFLAG_VISIBLE = 0x0001, UIFLAG_HAS_LAYOUT = 0x0200 };

static void uiobj_or_flags(CPUState* ctx, u32 obj, u32 bits)
{
    g_w16(ctx, obj + UIOBJ_FLAGS, g_u16(ctx, obj + UIOBJ_FLAGS) | bits);
}

/* If the window stored in global `off` exists, mark it for deletion and clear the global. */
static void ui_delete_global(CPUState* ctx, s32 off)
{
    u32 obj = g_u32(ctx, SMALL_DATA(off));
    if (obj != 0) {
        guest_call(ctx, K_UIObject_MarkForDelete, obj);
        g_w32(ctx, SMALL_DATA(off), 0);
    }
}

/* =====================================================================================
 * 0x80091140  PSO3_Net_Cmd_TriggerEvent20  (9 instructions)
 * Command "trigger event 0x20": sets bit 0x20 in the event flag word (the original calls the
 * leaf PSO3_Global_Or4080 with r3 = 0x20).
 * ===================================================================================== */
void port_Net_Cmd_TriggerEvent20(CPUState* ctx)
{
    g_w32(ctx, SMALL_DATA(G_EVENT_FLAGS), g_u32(ctx, SMALL_DATA(G_EVENT_FLAGS)) | 0x20u);
    ctx->gpr[3] = 0x20;
}

/* =====================================================================================
 * 0x80091174  PSO3_Net_Cmd45_GameReady  (10 instructions)
 * Command 0x45: the game is ready. Tears down every battle UI object, then sets the
 * game-ready halfword to 1.
 * ===================================================================================== */
void port_Net_Cmd45_GameReady(CPUState* ctx)
{
    guest_call(ctx, K_Battle_TeardownAllObjects);
    g_w16(ctx, SMALL_DATA(G_GAME_READY), 1);
}

/* =====================================================================================
 * 0x8009119C  PSO3_Net_Cmd_BurstJoinIdentity  (20 instructions)
 * A player's identity arrives (burst join). r3 = packet:
 *   +0x04 u32 value stored in the battle context (the identity id)
 *   +0x0C u32 player slot
 *   +0x20     the identity record (name at +0x370 etc., read by PlayerBattleCtx_FillFromIdentity)
 * Creates the battle context for the slot and fills it from the identity; if no context could be
 * made, the slot's context is destroyed instead.
 * ===================================================================================== */
enum { BURST_PKT_ID = 0x04, BURST_PKT_SLOT = 0x0C, BURST_PKT_IDENTITY = 0x20 };

void port_Net_Cmd_BurstJoinIdentity(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    u32 bctx = guest_call(ctx, K_PlayerBattleCtx_Create, g_u32(ctx, pkt + BURST_PKT_SLOT));
    if (bctx != 0)
        guest_call(ctx, K_PlayerBattleCtx_FillFromIdentity, bctx, pkt + BURST_PKT_IDENTITY, g_u32(ctx, pkt + BURST_PKT_ID));
    else
        guest_call(ctx, K_PlayerBattleCtx_Destroy, g_u32(ctx, pkt + BURST_PKT_SLOT));
}

/* =====================================================================================
 * 0x800911EC  PSO3_Net_Cmd42_TeamSelect  (70 instructions)
 * Command 0x42: the list of teams to choose from. Arguments (set by the dispatcher):
 *   r3 = number of entries, r4 = entry array (28 bytes each), r5 = packet.
 * Entry: +8 s8, +9 s8, +0x0A name string, +0x1B flags (bit 1 = 0x02, bit 2 = 0x04).
 * Packet +0x0A holds the chosen team name (up to 16 chars) which is copied to the team-name buffer.
 * In scene 0x0F the previous list window is deleted and a new window is built, one line per entry.
 * Finally the menu state is set to 6.
 * ===================================================================================== */
enum { TEAMSEL_ENTRY_SIZE = 0x1C };
#define TEAM_NAME_BUF LISADDI(-0x7fb6, -0xd8c)         /* 0x11-byte team-name buffer */

/* TeamSelectEntry fields (named in readability round 3). */
enum {
    TEAMSEL_ENTRY_FLAGS = 0x1B,   /* s8 flags (bit 1 = 0x02, bit 2 = 0x04) */
    TEAMSEL_ENTRY_NAME = 0xA,   /* team name string */
};

/* TeamSelectPacket fields (named in readability round 3). */
enum {
    TEAMSEL_PKT_TEAM_NAME = 0xA,   /* chosen team name (up to 16 chars) */
};

void port_Net_Cmd42_TeamSelect(CPUState* ctx)
{
    const s32 count = (s32)ctx->gpr[3];
    const u32 entries = ctx->gpr[4];
    const u32 pkt = ctx->gpr[5];

    if ((s32)(s8)g_u8(ctx, SMALL_DATA(G_TEAMSEL_INIT)) == 0) {          /* lazy init of the title string */
        g_w8(ctx, SMALL_DATA(G_TEAMSEL_INIT), 1);
        g_w32(ctx, SMALL_DATA(G_TEAMSEL_STR), LISADDI(-0x7fc1, -0x501c));
    }
    ui_delete_global(ctx, G_UI_LIST_WIN);
    if (guest_call(ctx, K_Scene_GetCurrentSub) == 0xF) {
        u32 win = guest_call(ctx, K_AllocAndGetWidgetPos, g_u32(ctx, SMALL_DATA(G_TEAMSEL_STR)));
        for (s32 i = 0; i < count; i++) {
            const u32 e = entries + (u32)i * TEAMSEL_ENTRY_SIZE;
            const u32 b1b = (u32)g_s8(ctx, e + TEAMSEL_ENTRY_FLAGS);
            guest_call(ctx, K_TWindow_CopyEntryStrAlloc, win,
                       b1b & 0x2u, b1b & 0x4u, e + TEAMSEL_ENTRY_NAME,
                       (u32)g_s8(ctx, e + 9), 8u, (u32)g_s8(ctx, e + 8), (u32)i);
        }
        guest_call(ctx, K_TWindow_UpdateHelper88, win);
        uiobj_or_flags(ctx, win, UIFLAG_HAS_LAYOUT);            /* Object_Set74Bit200B */
        g_w32(ctx, SMALL_DATA(G_UI_LIST_WIN), win);
    }
    guest_call(ctx, K_memset, TEAM_NAME_BUF, 0u, 0x11u);
    guest_call(ctx, K_strncpy, TEAM_NAME_BUF, pkt + TEAMSEL_PKT_TEAM_NAME, 0x11u);
    g_w32(ctx, SMALL_DATA(G_MENU_STATE), 6);
}

/* =====================================================================================
 * 0x80091314  PSO3_Net_Cmd_UpdateRosterSlot  (19 instructions)
 * r3 = player slot (0..11). Blanks that slot's 16-byte name in the player-name table and
 * destroys the slot's battle context (the player left the roster).
 * ===================================================================================== */
void port_Net_Cmd_UpdateRosterSlot(CPUState* ctx)
{
    const u32 slot = ctx->gpr[3];
    guest_call(ctx, K_strncpy, PLAYER_NAMES + slot * PLAYER_NAME_LEN, EMPTY_STRING, PLAYER_NAME_LEN);
    guest_call(ctx, K_PlayerBattleCtx_Destroy, slot);
}

/* =====================================================================================
 * 0x800915AC  PSO3_Net_Cmd41_BattleStart  (163 instructions)
 * Command 0x41: the battle starts. r3 = packet:
 *   +0x084 0x80 bytes   copied to the battle-setup block
 *   +0x08C + i*0x43C (i<4)  u32 non-zero = side i is present; +0x090 = value for the side's status byte +0x10
 *   +0x1174 s8 my slot            +0x1175 s8 (G_5BAC)      +0x1176 s8 (G_5994)
 *   +0x1177 s8 (G_59F8)           +0x1178 s8 (G_55C4)      +0x1179 s8 (G_598C)
 *   +0x117A s8 -> Object_Set4I    +0x117C u32 (G_5C38 and G_5290)
 *   +0x1180 u8 = 2 -> TrySetGlobal(1) else TrySetGlobal(0)
 *   +0x1184 + j*0x38 (j<12)  player entries: +0x28 u8 =1 present; +4 u32, +8 name, +0x18 block,
 *                            +0x2A s16, +0x2C u32, +0x30 u32, +0x34 u16, +0x36 u16
 *   +0x1424 session token string
 * Frame: 0x30 (an 8-byte local at +0x10 that is cleared; the 9th argument of PlayerBattleCtx_Set at +8).
 * ===================================================================================== */
enum { BS_FRAME = 0x30 };
/* packet layout of command 0x41 */
enum {
    BS_PKT_SETUP_BLOCK = 0x84,    /* 0x80 bytes copied to BATTLE_SETUP_BLOCK */
    BS_PKT_SIDE_SIZE   = 0x43C,   /* stride of the 4 side records */
    BS_SIDE_PRESENT    = 0x8C,    /* u32, non-zero = side present */
    BS_SIDE_STATUS     = 0x90,    /* u32, becomes the status byte of the side */
    BS_PKT_MY_SLOT     = 0x1174,
    BS_PKT_SEAT_OTHER  = 0x1175,
    BS_PKT_G5994       = 0x1176,
    BS_PKT_G59F8       = 0x1177,
    BS_PKT_G55C4       = 0x1178,
    BS_PKT_G598C       = 0x1179,
    BS_PKT_OBJ_4I      = 0x117A,
    BS_PKT_G5C38       = 0x117C,
    BS_PKT_MODE        = 0x1180,  /* u8, 2 = TrySetGlobal(1) */
    BS_PKT_PLAYERS     = 0x1184,  /* 12 entries */
    BS_PLAYER_SIZE     = 0x38,
    BS_PKT_SESSION_TOKEN = 0x1424,
    /* player entry fields */
    BSP_U32_4 = 0x04, BSP_NAME = 0x08, BSP_BLOCK = 0x18, BSP_U32_2C = 0x2C, BSP_U32_30 = 0x30,
    BSP_PRESENT = 0x28, BSP_S16_2A = 0x2A, BSP_U16_34 = 0x34, BSP_U16_36 = 0x36,
    /* stack slots */
    STK_ARG9 = 0x08,              /* 9th argument of PlayerBattleCtx_Set */
    STK_CLEARED = 0x10            /* 8-byte local cleared at entry (bytes, halfword, word) */
};
#define BATTLE_SETUP_BLOCK  LISADDI(-0x7fb6, -0xca8)    /* 0x80-byte block */
#define BATTLE_STATUS_TAB   LISADDI(-0x7fb3, 0x71a0)    /* 4 records of 0x14 bytes */
#define BATTLE_ZERO_WORDS   LISADDI(-0x7fb6, -0xcb8)    /* 4 words cleared */
#define BATTLE_SIDE_HALF    LISADDI(-0x7fb2, 0x2d6c)    /* 4 records of 0x48C bytes, halfword 0xFFFF */

void port_Net_Cmd41_BattleStart(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, BS_FRAME);

    /* PSO3_Struct_Clear8Bytes3(sp + STK_CLEARED), inlined */
    g_w8(ctx, sp + STK_CLEARED, 0);
    g_w8(ctx, sp + STK_CLEARED + 1, 0);
    g_w16(ctx, sp + STK_CLEARED + 2, 0);
    g_w32(ctx, sp + STK_CLEARED + 4, 0);

    /* copy the 0x80-byte setup block out of the packet */
    guest_call(ctx, K_memmove, BATTLE_SETUP_BLOCK, pkt + BS_PKT_SETUP_BLOCK, 0x80u);

    /* reset the per-side owned flags and side halfwords */
    for (u32 i = 0; i < 4; i++) {
        g_w8(ctx, G_SC_OWNED_FLAGS + i, 0);
        g_w16(ctx, BATTLE_SIDE_HALF + i * 0x48C, 0xFFFFu);
    }

    guest_call(ctx, K_Battle_TeardownAllObjects);
    guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4ff8), (u32)g_s8(ctx, pkt + BS_PKT_MY_SLOT));

    /* store the per-battle globals from the packet */
    g_w32(ctx, SMALL_DATA(G_MY_SLOT), (u32)g_s8(ctx, pkt + BS_PKT_MY_SLOT));
    g_w32(ctx, G_HUD_SEAT_OTHER, (u32)g_s8(ctx, pkt + BS_PKT_SEAT_OTHER));
    g_w32(ctx, G_SD_NET_SEND_MODE, (u32)g_s8(ctx, pkt + BS_PKT_G5994));
    g_w32(ctx, G_MULTI_RESTORE_FLAG, (u32)g_s8(ctx, pkt + BS_PKT_G55C4));           /* PSO3_Global_Set55c4 */
    g_w32(ctx, G_NPC_DIFFICULTY, (u32)g_s8(ctx, pkt + BS_PKT_G59F8));
    g_w32(ctx, SMALL_DATA(-0x598c), (u32)g_s8(ctx, pkt + BS_PKT_G598C));
    g_w32(ctx, G_GAME_SESSION_SEED, g_u32(ctx, pkt + BS_PKT_G5C38));               /* PSO3_Global_Set5c38 */
    g_w32(ctx, LISADDI(-0x7fb7, 0x7980) + 4, (u32)g_s8(ctx, pkt + BS_PKT_OBJ_4I));   /* PSO3_Object_Set4I */

    if (g_u8(ctx, pkt + BS_PKT_MODE) == 2)
        guest_call(ctx, K_Object_TrySetGlobal, 1u);
    else
        guest_call(ctx, K_Object_TrySetGlobal, 0u);
    g_w32(ctx, G_RNG_SEED_8057CC90, g_u32(ctx, pkt + BS_PKT_G5C38));               /* PSO3_Global_Set5290 */

    /* destroy the player objects of all 12 slots */
    for (u32 slot = 0; slot < 12; slot++) {
        u32 obj = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
        if (obj != 0) {
            guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_DTOR), obj, 1u);      /* virtual destructor */
            guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4fe8), slot);
        }
    }

    for (u32 i = 0; i < 4; i++) g_w32(ctx, BATTLE_ZERO_WORDS + i * 4, 0);
    g_w32(ctx, G_SD_AREA_FLAGS_SRC, 0);                                       /* PSO3_Global_Clear5678 */

    /* init the 4 side status records; present sides get their status byte */
    for (u32 i = 0; i < 4; i++) {
        const u32 status = BATTLE_STATUS_TAB + i * 0x14;
        const u32 side = pkt + i * BS_PKT_SIDE_SIZE;
        guest_call(ctx, K_Struct_InitStatus, status);
        if (g_u32(ctx, side + BS_SIDE_PRESENT) != 0)
            g_w8(ctx, status + STATUS_REC_BYTE, g_u32(ctx, side + BS_SIDE_STATUS));
    }

    /* create (or destroy) the battle context of each of the 12 player entries */
    for (u32 j = 0; j < 12; j++) {
        const u32 p = pkt + BS_PKT_PLAYERS + j * BS_PLAYER_SIZE;
        if (g_u8(ctx, p + BSP_PRESENT) == 1) {
            u32 bctx = guest_call(ctx, K_PlayerBattleCtx_Create, j);
            if (bctx != 0) {
                g_w32(ctx, sp + STK_ARG9, g_u32(ctx, p + BSP_U32_30));   /* 9th argument */
                guest_call(ctx, K_PlayerBattleCtx_Set, bctx, p + BSP_NAME, (u32)g_s16(ctx, p + BSP_S16_2A),
                           g_u32(ctx, p + BSP_U32_4), g_u16(ctx, p + BSP_U16_34), g_u16(ctx, p + BSP_U16_36),
                           p + BSP_BLOCK, g_u32(ctx, p + BSP_U32_2C));
            }
        } else {
            guest_call(ctx, K_PlayerBattleCtx_Destroy, j);
        }
    }

    /* session token, battle state 6, enter card-battle mode 0x19 */
    guest_call(ctx, K_Battle_SetSessionToken, pkt + BS_PKT_SESSION_TOKEN);
    g_w32(ctx, SMALL_DATA(G_BATTLE_STATE), 6);
    guest_call(ctx, K_AreaRef_SetArea, LISADDI(-0x7fb5, -0x60e0), 0u, 0u);
    guest_call(ctx, K_CardMode_Change, 0x19u);
    guest_call(ctx, K_CardBattle_SetActive);
    g_w32(ctx, G_BATTLE_START_FLAG, 1);                                       /* PSO3_Global_Set5ec8One */

    port_frame_leave(ctx, BS_FRAME);
}

/* =====================================================================================
 * 0x80091850  PSO3_Net_Cmd37_PhaseEnd  (33 instructions)
 * Command 0x37: a battle phase ended. r3 = packet:
 *   +1 u8 (1 = full reset)   +4 u32 phase value   +8 text for the phase window
 * With +1 == 1 the battle UI is torn down (but the window in G_UI_SAVED_5954 survives), the
 * player-slot window preset is re-applied and the menu state is cleared. Then a phase-counter window
 * is created for (phase, my slot) and the packet text is added to it as a line (mode 2).
 * ===================================================================================== */
void port_Net_Cmd37_PhaseEnd(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];

    if (g_u8(ctx, pkt + 1) == 1) {
        const u32 keep = g_u32(ctx, SMALL_DATA(G_UI_SAVED_5954));
        g_w32(ctx, SMALL_DATA(G_UI_SAVED_5954), 0);
        guest_call(ctx, K_Battle_TeardownAllObjects);
        guest_call(ctx, K_Window_ApplyPresetForPlayerSlot);
        g_w32(ctx, SMALL_DATA(G_UI_SAVED_5954), keep);
        g_w32(ctx, SMALL_DATA(G_MENU_STATE), 0);
    }
    u32 win = guest_call(ctx, K_PhaseCounter_Create, LISADDI(-0x7fc1, -0x502c), LISADDI(-0x7fc1, -0x5024),
                         g_u32(ctx, pkt + 4), g_u32(ctx, SMALL_DATA(G_MY_SLOT)));
    if (win != 0)
        guest_call(ctx, K_TWindow_AddLine, win, pkt + 8, 2u);
}

/* =====================================================================================
 * 0x800918F4  PSO3_Net_Cmd35_BattleFieldUpdate  (8 instructions)
 * Command 0x35: r3 = packet; the battle-field state is updated from it.
 * ===================================================================================== */
void port_Net_Cmd35_BattleFieldUpdate(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_BattleField_UpdateFromPacket, ctx->gpr[3]);
}

/* Shared head of commands 0x3D / 0x32 / 0x34: if a list window exists, close the pending
 * transition window, make sure the card ruler (board) object exists, and hand the packet to it
 * through `update` (the TCardRuler method for that command). */
static void card_ruler_update(CPUState* ctx, u32 pkt, u32 update)
{
    if (g_u32(ctx, SMALL_DATA(G_UI_LIST_WIN)) != 0) {
        guest_call(ctx, K_Battle_ClearPendingTransition);
        if (g_u32(ctx, SMALL_DATA(G_UI_RULER)) == 0) {
            u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, 0xD5u);
            g_w32(ctx, SMALL_DATA(G_UI_RULER), guest_call(ctx, K_TCardRuler_Alloc, pos, g_u32(ctx, SMALL_DATA(G_MY_SLOT))));
        }
        u32 ruler = g_u32(ctx, SMALL_DATA(G_UI_RULER));
        if (ruler != 0)
            guest_call(ctx, update, ruler, pkt);
    }
}

/* =====================================================================================
 * 0x80091914  PSO3_Net_Cmd3d_CardGameInit  (27 instructions)
 * Command 0x3D: r3 = packet; initialises the card ruler from the packet.
 * ===================================================================================== */
void port_Net_Cmd3d_CardGameInit(CPUState* ctx)
{
    card_ruler_update(ctx, ctx->gpr[3], K_TCardRuler_InitFromPacket);
}

/* =====================================================================================
 * 0x80091980  PSO3_Net_CmdInfoCounter  (105 instructions)
 * An info/counter list. r3 = packet:
 *   +1 u8 number of records (0 = close all menus)   +4 u16 value (stored in G_INFOCNT_VALUE)
 *   +8 records of 0x2C bytes: +4 u32 group id, +9 u8, +0x0A u8, +0x0C text
 * Builds a window with the lines and a tournament list window next to it (scene 0x0F only).
 * In menu states 0x1D / 0x1F every record is a line; otherwise only the first record of
 * each group id.
 * ===================================================================================== */
enum {
    INFOCNT_REC_SIZE = 0x2C,
    INFOCNT_PKT_VALUE = 0x04,   /* packet: u16 value */
    INFOCNT_REC_GROUP = 0x04,   /* record: u32 group id */
    INFOCNT_REC_B9 = 0x09,      /* record: u8 */
    INFOCNT_REC_BA = 0x0A,      /* record: u8 */
    INFOCNT_REC_TEXT = 0x0C     /* record: text */
};

void port_Net_CmdInfoCounter(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];

    if ((s32)(s8)g_u8(ctx, SMALL_DATA(G_INFOCNT_INIT)) == 0) {
        g_w8(ctx, SMALL_DATA(G_INFOCNT_INIT), 1);
        g_w32(ctx, SMALL_DATA(G_INFOCNT_STR), LISADDI(-0x7fc1, -0x501c));
    }
    const s32 count = (s32)g_u8(ctx, pkt + 1);
    const u32 recs = pkt + 8;
    if (count <= 0) {
        guest_call(ctx, K_UI_TeardownAllMenuObjects);
        return;
    }
    g_w16(ctx, SMALL_DATA(G_INFOCNT_VALUE), g_u16(ctx, pkt + INFOCNT_PKT_VALUE));
    ui_delete_global(ctx, G_UI_TOURNAMENT);
    ui_delete_global(ctx, G_UI_LIST_WIN);

    if (guest_call(ctx, K_Scene_GetCurrentSub) != 0xF) return;

    u32 win = guest_call(ctx, K_QuestWindow_New_Thunk, g_u32(ctx, SMALL_DATA(G_INFOCNT_STR)));
    u32 shown = 0;
    const s32 state = g_s32(ctx, SMALL_DATA(G_MENU_STATE));
    if (state == 0x1D || state == 0x1F) {
        for (s32 i = 0; i < count; i++) {
            const u32 e = recs + (u32)i * INFOCNT_REC_SIZE;
            guest_call(ctx, K_TWindow_SetEntryTextFromGroup6, win, g_u8(ctx, e + INFOCNT_REC_B9), e + INFOCNT_REC_TEXT,
                       g_u8(ctx, e + INFOCNT_REC_BA), (u32)i);
            shown++;
        }
    } else {
        u32 prev = g_u32(ctx, recs + INFOCNT_REC_GROUP) + 1;                      /* never equal to the first record's id */
        for (s32 i = 0; i < count; i++) {
            const u32 e = recs + (u32)i * INFOCNT_REC_SIZE;
            const u32 group = g_u32(ctx, e + INFOCNT_REC_GROUP);
            if (prev != group) {
                prev = group;
                guest_call(ctx, K_TWindow_SetEntryTextFromGroup6, win, 0u, e + INFOCNT_REC_TEXT, 0u, (u32)i);
                shown++;
            }
        }
    }
    guest_call(ctx, K_TWindow_UpdateHelper88, win);
    g_w32(ctx, win + 0x34, g_u32(ctx, GUEST_R2 + (u32)(s32)(-0x6e6c)));   /* float at +0x34 := constant */
    guest_call(ctx, K_TWindow_SyncRectFromTarget, win);
    uiobj_or_flags(ctx, win, UIFLAG_HAS_LAYOUT);
    uiobj_or_flags(ctx, win, UIFLAG_VISIBLE);
    g_w32(ctx, SMALL_DATA(G_UI_LIST_WIN), win);

    u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, 0x26u);
    g_w32(ctx, SMALL_DATA(G_UI_TOURNAMENT),
          guest_call(ctx, K_TWindowTournament_Create, pos, g_u32(ctx, SMALL_DATA(G_MY_SLOT)), pkt, shown));
}

/* =====================================================================================
 * 0x80091B34  PSO3_Net_Cmd32_BattleFullState  (27 instructions)
 * Command 0x32: r3 = packet with the full battle state, applied through the card ruler.
 * ===================================================================================== */
void port_Net_Cmd32_BattleFullState(CPUState* ctx)
{
    card_ruler_update(ctx, ctx->gpr[3], K_TCardRuler_FullStateUpdate);
}

/* =====================================================================================
 * 0x80091C9C  PSO3_Net_Cmd_LoadPlayerExtraData_Wrapper  (8 instructions)
 * r3 = packet; creates the quest thread object for it (returns the object or 0).
 * ===================================================================================== */
void port_Net_Cmd_LoadPlayerExtraData_Wrapper(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_QuestThread_Create, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x80091D34  PSO3_Net_Cmd_ReceiveInfoText  (32 instructions)
 * r3 = text (up to 0xFFF chars). If no info window exists: the text is copied to the info buffer
 * (NUL terminated) and a scrolling info window (0x54 bytes) is built on it. The menu state becomes 0x1B.
 * ===================================================================================== */
#define INFO_TEXT_BUF LISADDI(-0x7fb6, -0x9a8)          /* 0x1000 bytes */

void port_Net_Cmd_ReceiveInfoText(CPUState* ctx)
{
    const u32 text = ctx->gpr[3];
    if (g_u32(ctx, SMALL_DATA(G_UI_INFO_TEXT)) == 0) {
        guest_call(ctx, K_strncpy, INFO_TEXT_BUF, text, 0x1000u);
        g_w8(ctx, INFO_TEXT_BUF + 0xFFF, 0);
        u32 win = guest_call(ctx, K_Heap_Alloc, 0x54u);
        if (win != 0)
            win = guest_call(ctx, K_TAdScrollWinGC_Ctor, win, g_u32(ctx, G_OBJ_LAYER_UI_MAIN), 2u, INFO_TEXT_BUF);
        g_w32(ctx, SMALL_DATA(G_UI_INFO_TEXT), win);
    }
    g_w32(ctx, SMALL_DATA(G_MENU_STATE), 0x1B);
}

/* =====================================================================================
 * 0x80091DD4  PSO3_Net_Cmd_MergeRankingEntries_dcc8  (27 instructions)
 * r3 = array of 0x11C-byte ranking records (first u32 = target index), r4 = number of records.
 * Each record is copied into table[index] (13 entries of 0x11C bytes); a record whose index is > 12
 * ends the loop.
 * ===================================================================================== */
enum { RANKING_REC_SIZE = 0x11C, RANKING_MAX_INDEX = 0xC };
#define RANKING_TABLE LISADDI(-0x7fb6, -0x1b04)

void port_Net_Cmd_MergeRankingEntries_dcc8(CPUState* ctx)
{
    const u32 recs = ctx->gpr[3];
    const s32 count = (s32)ctx->gpr[4];
    for (s32 i = 0; i < count; i++) {
        const u32 src = recs + (u32)i * RANKING_REC_SIZE;
        const u32 index = g_u32(ctx, src);
        if (index > RANKING_MAX_INDEX) break;
        const u32 dst = RANKING_TABLE + index * RANKING_REC_SIZE;
        /* PSO3_Net_CopyBlock11c: a plain 0x11C-byte copy */
        for (u32 off = 0; off < RANKING_REC_SIZE; off += 4)
            g_w32(ctx, dst + off, g_u32(ctx, src + off));
    }
}

/* =====================================================================================
 * 0x80091EC0  PSO3_Net_Cmd_KickPlayersByRoom  (33 instructions)
 * r3 = packet: +1 u8 number of entries; entries of 12 bytes from +4: +4 u32 room id, +8 u32 value
 * (low byte used). For every entry and every player object (slots 0..11) whose room id (+0xDB0)
 * matches, the object's status object (+0x3B4) is fetched/created with that byte.
 * The entry count is re-read each iteration like the original.
 * ===================================================================================== */
enum { KICK_REC_ROOM = 0x04, KICK_REC_VALUE = 0x08 };

void port_Net_Cmd_KickPlayersByRoom(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    u32 rec = pkt + 4;
    for (s32 i = 0; i < (s32)g_u8(ctx, pkt + 1); i++, rec += 12) {
        for (u32 slot = 0; slot < 12; slot++) {
            u32 obj = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
            if (obj != 0 && g_u32(ctx, obj + PLAYER_ID_DB0) == g_u32(ctx, rec + KICK_REC_ROOM))
                guest_call(ctx, K_TObjPlayer_GetOrCreateStatusObj3B4, obj, g_u32(ctx, rec + KICK_REC_VALUE) & 0xFFu);
        }
    }
}

/* 0x80092024  PSO3_Net_Cmd_MiscTrigger_4  (8 instructions): r3 = packet, forwarded to Flag_TrySetBit1. */
void port_Net_Cmd_MiscTrigger_4(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_Flag_TrySetBit1, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x80092044  PSO3_Net_Cmd34_PartialState  (27 instructions)
 * Command 0x34: r3 = packet with a partial battle state, applied through the card ruler.
 * ===================================================================================== */
void port_Net_Cmd34_PartialState(CPUState* ctx)
{
    card_ruler_update(ctx, ctx->gpr[3], K_TCardRuler_PartialStateUpdate);
}

/* 0x800920B0  PSO3_Net_Cmd_MiscTrigger_2  (8 instructions): r3 = packet, forwarded to Net_HandleModeRecord. */
void port_Net_Cmd_MiscTrigger_2_nkcmd1(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_Net_HandleModeRecord, ctx->gpr[3]);
}

/* RelayPacket fields (named in readability round 3). */
enum {
    RELAYPKT_DATA_LEN = 0xC,   /* u16 length of the card texture data */
    RELAYPKT_DATA = 0x10,   /* card texture data bytes (RELAYPKT_DATA_LEN long) */
};

/* =====================================================================================
 * 0x800920D0  PSO3_Net_Cmd_RelayPacket  (30 instructions)
 * r3 = packet (may be 0): +4 u32, +8 u32, +0x0C u16 data length, +0x10 data. The data is copied
 * to a temporary buffer (length + 0x20) and loaded as a card texture slot (LoadSlotTex(buf, len,
 * +4, +8); the buffer is freed afterwards). Always answers with the B9 relay ack.
 * HOST-SIDE: sends a network packet (Snd B9).
 * ===================================================================================== */
void port_Net_Cmd_RelayPacket(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    if (pkt != 0) {
        u32 buf = guest_call(ctx, K_SysAlloc2, g_u16(ctx, pkt + RELAYPKT_DATA_LEN) + 0x20);
        if (buf != 0) {
            u32 len = g_u16(ctx, pkt + RELAYPKT_DATA_LEN);
            if (len != 0)
                guest_call(ctx, K_memmove, buf, pkt + RELAYPKT_DATA, len);
            guest_call(ctx, K_CardTexAram_LoadSlotTex, buf, g_u16(ctx, pkt + RELAYPKT_DATA_LEN),
                       g_u32(ctx, pkt + 4), g_u32(ctx, pkt + 8));
            guest_call(ctx, K_SysFreeIfNotNull, buf);
        }
    }
    guest_call(ctx, K_Net_SndB9_RelayAck, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)));
}

/* 0x80092148  PSO3_Net_Cmd3a_SetCard  (8 instructions): command 0x3A, r3 = packet, handled by SetCard_ProcessPacket. */
void port_Net_Cmd3a_SetCard(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_SetCard_ProcessPacket, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x80092168  PSO3_Net_Cmd_StoreRoomData  (15 instructions)
 * r3 = packet: +4 u32 length, +8 data. The data is copied to the room-data buffer and the B8 ack is sent.
 * HOST-SIDE: sends a network packet (Snd B8).
 * ===================================================================================== */
#define ROOM_DATA_BUF LISADDI(-0x7fb3, 0x79c8)

void port_Net_Cmd_StoreRoomData(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, K_memmove, ROOM_DATA_BUF, pkt + 8, g_u32(ctx, pkt + 4));
    guest_call(ctx, K_Net_SndB8_RoomDataAck, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)));
}

/* TurnStartPacket fields (named in readability round 3). */
enum {
    TURNPKT_PARAM_A = 0x14,   /* u32 first turn parameter */
    TURNPKT_PARAM_B = 0x18,   /* u32 second turn parameter */
    TURNPKT_EXTRA = 0x1C,   /* u32 extra turn value */
};

/* =====================================================================================
 * 0x800921A4  PSO3_Net_Cmd38_TurnStart  (18 instructions)
 * Command 0x38: r3 = packet; +0x14 u32 and +0x18 u32 are the turn parameters, +0x1C u32 an extra
 * value. Processes the packet, stores the turn values and sends the B7 ack.
 * HOST-SIDE: sends a network packet (Snd B7).
 * ===================================================================================== */
void port_Net_Cmd38_TurnStart(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    guest_call(ctx, K_TurnStart_ProcessPacket, pkt);
    guest_call(ctx, K_Battle_SetTurnParams, g_u32(ctx, pkt + TURNPKT_PARAM_A), g_u32(ctx, pkt + TURNPKT_PARAM_B));
    guest_call(ctx, K_Battle_SetTurnExtra, g_u32(ctx, pkt + TURNPKT_EXTRA));
    guest_call(ctx, K_Net_SndB7_TurnStartAck, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)));
}

/* 0x800921EC  PSO3_Net_Cmd_MergeRankingEntries  (8 instructions): r3 = packet, stored by RankingData_StoreFromPacket. */
void port_Net_Cmd_MergeRankingEntries(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_RankingData_StoreFromPacket, ctx->gpr[3]);
}

/* 0x8009220C  PSO3_Net_Cmd_MiscTrigger_3  (8 instructions): r3 = packet, stored by RankingSummary_StoreFromPacket. */
void port_Net_Cmd_MiscTrigger_3(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_RankingSummary_StoreFromPacket, ctx->gpr[3]);
}

/* =====================================================================================
 * 0x8009222C  PSO3_Net_Cmd_MiscTrigger_1  (10 instructions)
 * r3 = packet with the server time: synchronises the clock, then sends the 0x99 server-time ack.
 * HOST-SIDE: sends a network packet (Snd 99); Clock_SyncServerTime reads the calendar time.
 * ===================================================================================== */
void port_Net_Cmd_MiscTrigger_1(CPUState* ctx)
{
    guest_call(ctx, K_Clock_SyncServerTime, ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, K_Net_Snd99_ServerTimeAck, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)));
}

/* =====================================================================================
 * 0x800938BC  PSO3_Net_Cmd_PlayerExitSimple  (34 instructions)
 * A player leaves. r3 = player slot, r4 = value stored in the global at r13-0x5BAC. The slot's
 * player object (if any) is destroyed through its virtual destructor, the slot's name in the
 * player-name table is blanked and its battle context destroyed.
 * ===================================================================================== */
void port_Net_Cmd_PlayerExitSimple(CPUState* ctx)
{
    const u32 slot = ctx->gpr[3];
    g_w32(ctx, G_HUD_SEAT_OTHER, ctx->gpr[4]);
    u32 obj = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
    if (obj != 0) {
        guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_DTOR), obj, 1u);        /* virtual destructor */
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4f28), slot);
    }
    guest_call(ctx, K_strncpy, PLAYER_NAMES + slot * PLAYER_NAME_LEN, EMPTY_STRING, PLAYER_NAME_LEN);
    guest_call(ctx, K_PlayerBattleCtx_Destroy, slot);
}
