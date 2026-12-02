/* online2.c - online / lobby / chat / network functions (batch 2): the lobby menu dispatcher and its
 * state handlers, the network settings-flag builder, connection-profile loading and reset, the symbol-chat
 * collision class, the lobby warp object, the online scene, the lobby record helpers, the TCP socket and
 * game-protocol objects and the quest-download server start.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All callees
 * go through guest_call (ported or not). Functions that talk to the network, draw or play sounds do so only
 * through those callees. Not ported from this batch: PSO3_NetSession_Ctor (0x80098C74, 442 instructions). */

#include "port.h"

#include "layout.h"

/* ---- names of game-object fields, r13 globals and constants (layout.h names win where they exist) ---- */

/* r13 globals (SMALL_DATA offsets) */
#define LOBBY_LIST_WINDOW          (-0x5958)  /* the open team / game list window (0 = none) */
#define LOBBY_MENU_STATE           (-0x5998)  /* lobby menu state number, index of TLobby_Update's handler table */
#define LOBBY_DATA_PTR             (-0x59B0)  /* the lobby data record: team list, status byte */
#define LOBBY_CHOSEN_INDEX         (-0x591C)  /* index of the team chosen in the list */
#define LOBBY_TEAM_OPTIONS_WINDOW  (-0x5944)  /* the team-options window */
#define LOBBY_COUNTER_WINDOW       (-0x5948)  /* the counter (reception desk) window */
#define LOBBY_DRAW_FLAG            (-0x51CC)  /* when set, TLobby_Update draws its sprite each frame */
#define LOBBY_BGM_SEASON           (-0x568C)  /* season number used to pick the lobby BGM cue */
#define LOBBY_SEASON_NUMBER        (-0x598C)  /* season number of the lobby */
#define LOBBY_WORD_597C            (-0x597C)
#define LOBBY_SCENE_ROOT           (-0x5064)  /* parent object that lobby players are attached to */
#define SETFLAGS_CURSOR            (-0x5884)  /* write cursor of the settings-flag entry array */
#define NETCFG_WORD_57CC           (-0x57CC)
#define NETCFG_DEVICE_FLAG         (-0x57DC)  /* 1 when the EXI device kind check passed */
#define NETCFG_WORD_57E8           (-0x57E8)
#define CHAT_SENSOR_HANDLE         (-0x56C4)
#define SYMCHAT_COLLI_BUF          (-0x56A0)  /* 24 collision entries of 0x58 bytes */
#define SYMCHAT_RES_ARG            (-0x7BB0)
#define NET_CARD_SLOT_MODE         (-0x5D02)  /* s16: 1 = slot A only, 2 = slot B only, else both */
#define NET_CARD_FOUND_FLAGS       (-0x5814)  /* u16: bit 0 = settings found on a card */
#define NET_CARD_INITIALISED       (-0x5812)  /* u16 */
#define NET_CARD_WORKAREA          (-0x5818)
#define GAMEPROTO_CONN_LIST        (-0x5538)  /* connection list head object */
#define GAMEPROTO_INSTANCE         (-0x5534)
#define GAMEPROTO_OBJ_ID           (-0x7A48)
#define TCPSOCKET_OBJ_ID           (-0x7FB0)
#define QUESTDL_SERVER             (-0x5454)  /* the quest-download VM server (0 = not started) */
#define QUESTDL_SERVER_ARG         (-0x5074)
#define WARPLOBBY_TABLE_OWNER      (-0x5610)
#define WARPLOBBY_OBJ_ID           (-0x7AA8)
#define SCENE15_NET_FAILED         (-0x55E8)
#define SCENE15_WORD_555C          (-0x555C)
#define SCENE15_WORD_55EC          (-0x55EC)
#define SCENE15_HALF_55F0          (-0x55F0)
#define SCENE15_WORD_55E4          (-0x55E4)
#define SCENE15_ONLINE_FLAG        (-0x3B40)
#define SCENE15_DIALING_ARG        (-0x5044)

/* constant pool (CONST_POOL offsets) */
#define F32_0_0                    (-0x6A04)  /* f32 0.0 */
#define MENUSEL_ARG_0_0            (-0x6E70)  /* f32 0.0: last two arguments of Net_SndMenuSelection */
#define WARPLOBBY_ROW_STEP         (-0x6A08)  /* f32 4.0: row position step per frame */
#define WARPLOBBY_SCROLL_STEP      (-0x6A00)  /* f32 336.0: scroll step per frame */
#define WARPLOBBY_MENU_W           (-0x6A18)  /* f32 288.0: destination menu width */
#define WARPLOBBY_MENU_H           (-0x6A14)  /* f32 160.0: destination menu height */

enum {
    OBJ_VTABLE = 0x18,                /* game object: vtable pointer */

    /* team record list in the lobby data record (LOBBY_DATA_PTR) */
    TEAM_REC_LIST = 0x3DA8,           /* first 0x1c-byte team record */
    TEAM_REC_SIZE = 0x1C,
    TEAM_REC_COUNT = 0x3920,          /* s32 number of records */
    TEAM_REC_FLAGS = 0x3DC3,          /* flag byte of a record (flag 2 = blocked) */
    CHOSEN_TEAM_OUT = 0x1C,           /* offset in the menu argument that receives the chosen record */
    NETLINK_STATUS_BYTE = 0x2A,       /* status byte of the lobby data record */

    /* network object at G_BATTLE_CARD_TABLE */
    NETOBJ_FLAGS = 0x10,
    NETOBJ_FLAG_LISTING = 0x400,      /* set: refresh the info of the entry under the cursor */

    /* settings description / flag entries */
    SETDESC_SUBREC = 4,
    SETDESC_CHAIN_A = 0x2C,
    SETDESC_CHAIN_B = 0x30,
    SETFLAGS_BITS = 4,                /* entry word 1: the bit mask */
    SETFLAGS_ENTRY_SIZE = 8,
    SETFLAGS_SUBREC = 0x8,
    SETFLAGS_SUB_WORD0 = 0x10,
    SETFLAGS_SUB_WORD1 = 0x20,
    SETFLAGS_CHAIN_A = 0x40,
    SETFLAGS_CHAIN_B = 0x80,

    /* TObjWarpLobby */
    WARPLOBBY_MODE = 0x88,            /* clamped to 0..1 */
    WARPLOBBY_RANGE = 0xAC,           /* f32 trigger range */
    WARPLOBBY_DEST_MENU = 0xB0,       /* the open destination menu window (0 = none) */
    WARPLOBBY_SCROLL = 0xC4,          /* f32 scroll position */
    WARPLOBBY_ROW_POS = 0xC8,         /* f32 row position, wraps at the table entry count - 1 */
    WARPLOBBY_FLAG_CC = 0xCC,         /* 0 when mode is 1, else 1 */
    WARPLOBBY_WORD_D0 = 0xD0,
    WARPLOBBY_WORD_D4 = 0xD4,
    WARPLOBBY_TABLE = 0xD8,           /* table pointer; +4 = entry count */
    WARPLOBBY_WORD_DC = 0xDC,
    WARPLOBBY_TABLE_REC = 0x434,      /* offset of the table record in the WARPLOBBY_TABLE_OWNER object */

    /* TGameProtocol / TTcpSocket / quest download server */
    GAMEPROTO_SLOT = 0x1C,            /* round-robin connection slot 0..3 */
    TCP_BUFFER_2884 = 0x2884,
    TCP_BUFFER_30BC = 0x30BC,
    QUESTDL_STATE = 0x2A0,

    /* connection objects (as CONN_* in net/net_1_2.c): linked list walked by TGameProtocol_Update */
    CONN_ID = 0x6,                    /* u16 id, compared with the protocol's round-robin slot */
    CONN_NEXT = 0xC,                  /* next connection in the list */
    CONN_RX_BUSY = 0x2B,              /* u8 receive pending */
    CONNLIST_FIRST = 0x14,            /* connection list head object: first connection */

    /* common TObject field */
    OBJ_POS = 0x38,                   /* vec3 position */

    /* lobby player record (PKEDITOR_* as in sys/ply_on_count_over.c) */
    PKEDITOR_RECORD24 = 0x34C,
    PKEDITOR_STRUCT50 = 0x370,
    PKEDITOR_PALETTES = 0x3C0,
    JOINREC_SIZE = 0x43C,             /* one join-list / player record (as in net/lobby_lobby.c) */
    LOBBYREC_PLAYERS_END = 0x32E0,

    /* settings block at G_ISP_NAME_BUF */
    SETTINGS_PROFILES = 0x7DC,        /* the three connection profile slots */
    PROFILE_SLOT1 = 0x1CC,
    PROFILE_SLOT2 = 0x398,
    PROFILE_SIZE = 0x1CC,
    PROFILE_USE_0 = 0x1C8,            /* "in use" word of slot 0 / 1 / 2 (a slot's own is +0x1C8) */
    PROFILE_USE_1 = 0x394,
    PROFILE_USE_2 = 0x560,
    PROFILE_TEXT_80 = 0x80,           /* text field at +0x80 (slot 0; slot 2 at PROFILE_SLOT2 + it = 0x418) */
    PROFILE_SLOT2_TEXT_80 = 0x418,
    PROFILE_NUM_A = 0x1C0,
    PROFILE_NUM_B = 0x1C4,
    SETTINGS_NAME_A = 0xE6C,          /* 0x20-byte name buffers */
    SETTINGS_NAME_B = 0xE8C,
    SETTINGS_ONLINE_FLAG = 0xE68,
    SETTINGS_CARD_LOGIN = 0xD40,      /* card login record (address, words, texts, port) */
    LOGIN_WORD_18 = 0x18,
    LOGIN_TEXT_1C = 0x1C,
    LOGIN_TEXT_3C = 0x3C,
    LOGIN_TEXT_7C = 0x7C,
    LOGIN_TEXT_FC = 0xFC,
    LOGIN_PORT = 0x11C,
    LOGIN_VALID = 0x120,
};

/* ---- prototypes ---- */
void port_TLobby_Menu_TeamList(CPUState* ctx);
void port_TLobby_Menu_TeamOptions(CPUState* ctx);
void port_TLobby_Menu_CounterMain(CPUState* ctx);
void port_TLobby_Menu_TaisenTeam(CPUState* ctx);
void port_TLobby_Update(CPUState* ctx);
void port_NetConfig_BuildSettingsFlags(CPUState* ctx);
void port_NetConfig_BuildSettingsFlagsAlt(CPUState* ctx);
void port_NetConfig_ResetAll(CPUState* ctx);
void port_ChatSensor_Load(CPUState* ctx);
void port_TOSymbolchatColli_ClassShutdown(CPUState* ctx);
void port_TOSymbolchatColli_ClassInit(CPUState* ctx);
void port_Lobby_PlaySeasonalBgm(CPUState* ctx);
void port_Lobby_GetPlayerInRange(CPUState* ctx);
void port_TObjWarpLobby_OpenDestMenu(CPUState* ctx);
void port_TObjWarpLobby_Update(CPUState* ctx);
void port_TObjWarpLobby_Dtor(CPUState* ctx);
void port_TObjWarpLobby_Ctor(CPUState* ctx);
void port_TObjWarpLobby_Create(CPUState* ctx);
void port_Scene_ReloadLobbyBlocking(CPUState* ctx);
void port_Scene15_Online_Exit(CPUState* ctx);
void port_Scene15_Online_Tick(CPUState* ctx);
void port_Scene15_Online_Enter(CPUState* ctx);
void port_TObjPlayer_UpdateLobbyFlag20000(CPUState* ctx);
void port_LobbyRec_ByteSwapAll(CPUState* ctx);
void port_LobbyRec_CopyToSlotA(CPUState* ctx);
void port_Net_LoadSettingsFromCard(CPUState* ctx);
void port_NetConfig_LoadConnectionProfiles(CPUState* ctx);
void port_TTcpSocket_Ctor(CPUState* ctx);
void port_TGameProtocol_Update(CPUState* ctx);
void port_TGameProtocol_Dtor(CPUState* ctx);
void port_TGameProtocol_Ctor(CPUState* ctx);
void port_QuestDl_StartVmServer(CPUState* ctx);
void port_TQuestVmDownLoadServer_StateErrorAck(CPUState* ctx);

/* ---- callees ---- */
static const u32 K_memset                = SDK_memset;
static const u32 K_strncpy               = SDK_strncpy;
static const u32 K_BuildSettingsFlags    = PSO3_NetConfig_BuildSettingsFlags;

/* PSO3_TLobby_Menu_TeamList - original 0x80098220, 87 instructions.
 * The "team list" menu state: while the team-list window (r13-0x5958) is open, wait for its answer. If the
 * answer is positive it closes the window and, in state 0x24, copies the chosen 0x1c-byte team record
 * into the argument and goes to menu state 3; otherwise it remembers the chosen index (r13-0x591c), and either
 * shows the "blocked" menu (flag 2 set in the record) or tells the chosen team with a message. If the window
 * was cancelled it closes it and calls the lobby reset; otherwise (no answer yet) with a flag on the
 * network object it refreshes the entry under the cursor. */
void port_TLobby_Menu_TeamList(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 w = g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW));
    ctx->gpr[3] = w;
    if (w == 0) return;
    /* step 1: the window was answered */
    if (guest_call(ctx, PSO3_Field74_Bit1, w) != 0) {
        /* state 0x24: hand the chosen team record back to the caller and open the make-team menu */
        if (g_s32(ctx, SMALL_DATA(LOBBY_MENU_STATE)) == 0x24) {
            const u32 idx = guest_call(ctx, PSO3_TWindow_SelectedEntryArg, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW)));
            guest_call(ctx, PSO3_Window_Close, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW)));
            const u32 base = g_u32(ctx, SMALL_DATA(LOBBY_DATA_PTR));
            g_w32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW), 0);
            guest_call(ctx, PSO3_Copy8Bytes, arg + CHOSEN_TEAM_OUT, base + idx * TEAM_REC_SIZE + TEAM_REC_LIST);
            guest_call(ctx, PSO3_TLobby_OpenMakeTeam, 3);
            return;
        }
        const u32 idx = guest_call(ctx, PSO3_TWindow_SelectedEntryArg, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW)));
        g_w32(ctx, SMALL_DATA(LOBBY_CHOSEN_INDEX), idx);
        guest_call(ctx, PSO3_Window_Close, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW)));
        /* other states: remember the choice, then either show the blocked-team menu or send the selection */
        const u32 off = g_u32(ctx, SMALL_DATA(LOBBY_CHOSEN_INDEX)) * TEAM_REC_SIZE;
        const u32 base = g_u32(ctx, SMALL_DATA(LOBBY_DATA_PTR));
        g_w32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW), 0);
        const u32 rec = base + off;
        if (g_u8(ctx, rec + TEAM_REC_FLAGS) & 2) {
            ctx->gpr[3] = base;
            guest_call(ctx, PSO3_Lobby_CreateTeamListWidgets);
        } else {
            guest_call(ctx, PSO3_Net_SndMenuSelection, base, off + TEAM_REC_LIST + base, CONST_POOL(MENUSEL_ARG_0_0), CONST_POOL(MENUSEL_ARG_0_0));
            guest_call(ctx, PSO3_TLobby_CloseAllWindows);
        }
        return;
    }
    /* step 2: the window was cancelled - close it and tear the menus down */
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4_b, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW))) != 0) {
        guest_call(ctx, PSO3_Window_Close, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW)));
        g_w32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW), 0);
        guest_call(ctx, PSO3_UI_TeardownAllMenuObjects);
        return;
    }
    {
        /* step 3: no answer yet - ask the server for info on the entry under the cursor */
        const u32 netobj = g_u32(ctx, G_BATTLE_CARD_TABLE);
        ctx->gpr[3] = netobj;
        if (g_u32(ctx, netobj + NETOBJ_FLAGS) & NETOBJ_FLAG_LISTING) {
            const u32 idx = guest_call(ctx, PSO3_TWindow_SelectedEntryArg, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW)));
            const u32 base = g_u32(ctx, SMALL_DATA(LOBBY_DATA_PTR));
            g_w32(ctx, SMALL_DATA(LOBBY_CHOSEN_INDEX), idx);
            if ((s32)idx < g_s32(ctx, base + TEAM_REC_COUNT)) {
                guest_call(ctx, PSO3_Net_Snd09_MenuItemInfoRequest, base, base + idx * TEAM_REC_SIZE + TEAM_REC_LIST);
            }
        }
    }
}

/* PSO3_TLobby_Menu_TeamOptions - original 0x8009837C, 41 instructions.
 * The team-options menu state: if its window (r13-0x5944) is open and answered, the answer (0, 1 or 2)
 * selects the next menu state (0x800969D8, state 2 via 0x8009692C, or 0x8009690C); if it was cancelled
 * the cancel handler runs and, if it asks for it, the lobby reset. With no window the reset runs. */
void port_TLobby_Menu_TeamOptions(CPUState* ctx) {
    const u32 w = g_u32(ctx, SMALL_DATA(LOBBY_TEAM_OPTIONS_WINDOW));
    ctx->gpr[3] = w;
    if (w == 0) { guest_call(ctx, PSO3_UI_TeardownAllMenuObjects); return; }
    const s32 ans = (s32)guest_call(ctx, PSO3_Window_GetCurrentEntry, w);
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, g_u32(ctx, SMALL_DATA(LOBBY_TEAM_OPTIONS_WINDOW))) != 0) {
        if (ans == 1) guest_call(ctx, PSO3_TLobby_OpenMakeTeam, 2);
        else if (ans >= 2) { if (ans < 3) guest_call(ctx, PSO3_UI_TeardownAllMenuObjects_Thunk); }
        else if (ans >= 0) guest_call(ctx, PSO3_Lobby_GameListRequestSnd08);
        return;
    }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, SMALL_DATA(LOBBY_TEAM_OPTIONS_WINDOW))) != 0) guest_call(ctx, PSO3_UI_TeardownAllMenuObjects);
}

/* PSO3_TLobby_Menu_CounterMain - original 0x80098420, 46 instructions.
 * The counter (reception desk) menu state: with the window at r13-0x5948 answered, the answer 0..7 picks one of
 * eight handlers (jump table at 0x80446A94 -> 0x80096A3C, 0x8009687C, 0x80096728, 0x80096478, 0x80096414,
 * 0x80096104, 0x80096264, 0x80096194). Cancelled -> cancel handler and maybe reset; no window -> reset. */
void port_TLobby_Menu_CounterMain(CPUState* ctx) {
    static const u32 handler[8] = { PSO3_Window_MenuCreate4A, PSO3_Window_MenuCreate4B, PSO3_Lobby_TeardownAndRefreshMenu, PSO3_Window_BuildMenu4,
                                    PSO3_TLobby_RequestTournamentList_State1C, PSO3_Window_MenuCreate4C, PSO3_TLobby_RequestEntryCheck_State1F, PSO3_Lobby_CreateSpecialPopup };
    const u32 w = g_u32(ctx, SMALL_DATA(LOBBY_COUNTER_WINDOW));
    ctx->gpr[3] = w;
    if (w == 0) { guest_call(ctx, PSO3_UI_TeardownAllMenuObjects); return; }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, w) != 0) {
        const u32 ans = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, SMALL_DATA(LOBBY_COUNTER_WINDOW)));
        if (ans <= 7) guest_call(ctx, handler[ans]);
        return;
    }
    if (guest_call(ctx, PSO3_TWindowBase_GetFlag4, g_u32(ctx, SMALL_DATA(LOBBY_COUNTER_WINDOW))) != 0) guest_call(ctx, PSO3_UI_TeardownAllMenuObjects);
}

/* PSO3_TLobby_Menu_TaisenTeam - original 0x80098578, 48 instructions.
 * The "versus team" menu state: when its window (r13-0x5958) is answered it closes it, then loads the chosen
 * 0x1c-byte team record and sets menu state 6; otherwise, with the network flag on, it refreshes the entry
 * under the cursor. */
void port_TLobby_Menu_TaisenTeam(CPUState* ctx) {
    const u32 w = g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW));
    ctx->gpr[3] = w;
    if (w == 0) return;
    if (guest_call(ctx, PSO3_Field74_Bit1, w) != 0) {
        const u32 idx = guest_call(ctx, PSO3_TWindow_SelectedEntryArg, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW)));
        guest_call(ctx, PSO3_Window_Close, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW)));
        const u32 base = g_u32(ctx, SMALL_DATA(LOBBY_DATA_PTR));
        g_w32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW), 0);
        guest_call(ctx, PSO3_Net_SndMenuSelection, base, idx * TEAM_REC_SIZE + TEAM_REC_LIST + base, 0x803F0000u - 0x4DC0u, CONST_POOL(MENUSEL_ARG_0_0));
        guest_call(ctx, PSO3_TLobby_CloseMenus);
        g_w32(ctx, SMALL_DATA(LOBBY_MENU_STATE), 6);
        return;
    }
    {
        const u32 netobj = g_u32(ctx, G_BATTLE_CARD_TABLE);
        ctx->gpr[3] = netobj;
        if (g_u32(ctx, netobj + NETOBJ_FLAGS) & NETOBJ_FLAG_LISTING) {
            const u32 idx = guest_call(ctx, PSO3_TWindow_SelectedEntryArg, g_u32(ctx, SMALL_DATA(LOBBY_LIST_WINDOW)));
            const u32 base = g_u32(ctx, SMALL_DATA(LOBBY_DATA_PTR));
            guest_call(ctx, PSO3_Net_Snd09_MenuItemInfoRequest, base, idx * TEAM_REC_SIZE + TEAM_REC_LIST + base);
        }
    }
}

/* PSO3_TLobby_Update - original 0x80098638, 95 instructions.
 * The lobby state machine, called every frame: the state number at r13-0x5998 (0..0x29, jump table at
 * 0x80446AB4) selects the handler of that menu state (handlers get the caller's r3 untouched). State 13
 * returns right after its handler and state 24 returns at once. After the handler: if the global at
 * r13-0x51cc is set it calls 0x80017BB4; it asks 0x800A40B8 for the connection status; when the status byte
 * at (r13-0x59b0)+0x2a is zero and 0x800A4134 says online and the status is not negative it is finished;
 * otherwise it clears the byte, calls 0x801299F0 and then 0x80096B34 (status negative) or 0x80096BCC. */
void port_TLobby_Update(CPUState* ctx) {
    static const u32 handler[42] = {
        0,          PSO3_TLobby_Menu_TaisenTeam, PSO3_TLobby_Menu_TaisenTeam, PSO3_TLobby_Menu_CounterMain, PSO3_TLobby_Menu_TeamOptions, PSO3_TLobby_Menu_TournamentYesNo, PSO3_TLobby_Menu_TeamList, PSO3_TLobby_Menu_ShipJump,
        PSO3_TLobby_Menu_BlockJump, PSO3_TLobby_Menu_ChatInputSubmit, PSO3_TLobby_Menu_ChatInputSubmit, PSO3_TLobby_Menu_TeamNameSubmit, 0,          PSO3_TLobby_IdleTimeoutExit, PSO3_TLobby_ServerTime_WaitClose, 0,
        0,          0,          PSO3_TLobby_Menu_InfoBoardList, 0,          0,          PSO3_TLobby_InfoText2_WaitClose, PSO3_TLobby_Menu_SimpleSelect, PSO3_TLobby_InfoText_WaitClose,
        1,          PSO3_TLobby_Menu_MakeTeamKind, PSO3_TLobby_Menu_ArrowColor, PSO3_TLobby_MessageBox_WaitClose, PSO3_TLobby_Menu_QuestListSelect, PSO3_TLobby_Menu_GameOrTeamList, PSO3_TLobby_Menu_PasswordEntrySubmit, PSO3_TLobby_Menu_ListBrowseInfo,
        PSO3_TLobby_Menu_CancelTournamentEntry, PSO3_TLobby_Menu_TeamConfirm, PSO3_TLobby_Menu_TeamJoinOrCreate, PSO3_TLobby_Menu_TeamJoinOrCreate, PSO3_TLobby_Menu_TeamList, PSO3_TLobby_Menu_TeamNameSubmit, PSO3_TLobby_Menu_QuestListSelect, PSO3_TLobby_Menu_QuestListSelect,
        PSO3_TLobby_Menu_GameOrTeamList, PSO3_TLobby_Menu_GameOrTeamList };
    /* run the handler of the current menu state (0 = none, 1 = leave at once) */
    const u32 st = g_u32(ctx, SMALL_DATA(LOBBY_MENU_STATE));
    if (st <= 0x29) {
        const u32 h = handler[st];
        if (h == 1) return;
        if (h != 0) guest_call(ctx, h);
        if (st == 13) return;
    }
    if (g_u32(ctx, SMALL_DATA(LOBBY_DRAW_FLAG)) != 0) guest_call(ctx, PSO3_Ui_DrawRotScaledSprite_Thunk);
    /* poll the network stack; on a lost link or negative status fall through to the battle-end recovery */
    const s32 status = (s32)guest_call(ctx, PSO3_Net_ProcessStack);
    u32 p = g_u32(ctx, SMALL_DATA(LOBBY_DATA_PTR));
    if ((s32)(int8_t)g_u8(ctx, p + NETLINK_STATUS_BYTE) == 0) {
        ctx->gpr[3] = status;
        ctx->gpr[4] = p;
        if (guest_call(ctx, PSO3_Net_IsLinkUp) != 0 && status >= 0) return;
    }
    p = g_u32(ctx, SMALL_DATA(LOBBY_DATA_PTR));
    g_w8(ctx, p + NETLINK_STATUS_BYTE, 0);
    /* clear the status byte and run the recovery that matches the status sign */
    guest_call(ctx, PSO3_OnlineQuestMenu_Cancel, p);
    if (status < 0) guest_call(ctx, PSO3_TLobby_OnBattleEnd_ReturnToLobby);
    else guest_call(ctx, PSO3_TLobby_OnBattleEnd_WinRefund);
}

/* PSO3_NetConfig_BuildSettingsFlags - original 0x800A026C, 79 instructions.
 * Walks a settings description (a record at r3: flags word, optional sub-record at +4, and two chained
 * descriptions at +0x2c and +0x30) and builds an array of 8-byte entries at the cursor r13-0x5884: entry.word0
 * = the description, entry.word1 = a bitmask of which parts are present (bit0..2 = flag bits 0..2 of the
 * description clear, 8 = sub-record present, 0x10/0x20 = sub-record words 0 / 1 non-zero, 0x40 / 0x80 = the
 * chained descriptions). Each chained one gets the next entry (cursor + 8) and is processed recursively. */
void port_NetConfig_BuildSettingsFlags(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    u32 e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
    g_w32(ctx, e, p);
    e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
    g_w32(ctx, e + SETFLAGS_BITS, 0);
    for (int bit = 0; bit < 3; bit++) {
        if ((g_u32(ctx, p) & (1u << bit)) == 0) {
            e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
            g_w32(ctx, e + SETFLAGS_BITS, g_u32(ctx, e + SETFLAGS_BITS) | (1u << bit));
        }
    }
    const u32 sub = g_u32(ctx, p + SETDESC_SUBREC);
    if (sub != 0) {
        e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
        g_w32(ctx, e + SETFLAGS_BITS, g_u32(ctx, e + SETFLAGS_BITS) | SETFLAGS_SUBREC);
        if (g_u32(ctx, sub) != 0) {
            e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
            g_w32(ctx, e + SETFLAGS_BITS, g_u32(ctx, e + SETFLAGS_BITS) | SETFLAGS_SUB_WORD0);
        }
        if (g_u32(ctx, sub + SETDESC_SUBREC) != 0) {
            e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
            g_w32(ctx, e + SETFLAGS_BITS, g_u32(ctx, e + SETFLAGS_BITS) | SETFLAGS_SUB_WORD1);
        }
    }
    u32 c = g_u32(ctx, p + SETDESC_CHAIN_A);
    ctx->gpr[3] = c;
    if (c != 0) {
        e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
        g_w32(ctx, e + SETFLAGS_BITS, g_u32(ctx, e + SETFLAGS_BITS) | SETFLAGS_CHAIN_A);
        e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
        g_w32(ctx, SMALL_DATA(SETFLAGS_CURSOR), e + SETFLAGS_ENTRY_SIZE);
        guest_call(ctx, K_BuildSettingsFlags, c);
    }
    c = g_u32(ctx, p + SETDESC_CHAIN_B);
    ctx->gpr[3] = c;
    if (c != 0) {
        e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
        g_w32(ctx, e + SETFLAGS_BITS, g_u32(ctx, e + SETFLAGS_BITS) | SETFLAGS_CHAIN_B);
        e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR));
        g_w32(ctx, SMALL_DATA(SETFLAGS_CURSOR), e + SETFLAGS_ENTRY_SIZE);
        guest_call(ctx, K_BuildSettingsFlags, c);
    }
}

/* PSO3_NetConfig_BuildSettingsFlagsAlt - original 0x800A03A8, 14 instructions.
 * Sets the output cursor (r13-0x5884) to the buffer in r4, builds the flag entries for the description in r3,
 * then terminates the array: the next entry's first word is zeroed. Returns the address of that entry. */
void port_NetConfig_BuildSettingsFlagsAlt(CPUState* ctx) {
    const u32 desc = ctx->gpr[3], buf = ctx->gpr[4];
    g_w32(ctx, SMALL_DATA(SETFLAGS_CURSOR), buf);
    guest_call(ctx, K_BuildSettingsFlags, desc);
    const u32 e = g_u32(ctx, SMALL_DATA(SETFLAGS_CURSOR)) + SETFLAGS_ENTRY_SIZE;
    g_w32(ctx, SMALL_DATA(SETFLAGS_CURSOR), e);
    g_w32(ctx, e, 0);
    ctx->gpr[3] = e;
}

/* PSO3_NetConfig_ResetAll - original 0x800A5388, 57 instructions.
 * Resets the three 0x1cc-byte connection-profile slots at 0x804A0848+0x7DC (clears them and their
 * "in use" words at +0x1c8, +0x394, +0x560), clears the globals r13-0x57cc / -0x57dc / -0x57e8, sets
 * r13-0x57dc to 1 when 0x800A3AFC says so, reloads the profiles (0x800A474C) and copies the two 31-character
 * names (from profile +0x418 and +0x80) into the 0x20-byte buffers at 0x804A0848+0xE6C and +0xE8C. */
void port_NetConfig_ResetAll(CPUState* ctx) {
    /* base = settings block; prof = the three 0x1cc-byte connection profile slots */
    const u32 base = G_ISP_NAME_BUF;
    const u32 prof = base + SETTINGS_PROFILES;
    guest_call(ctx, K_memset, prof, 0, PROFILE_SIZE);
    guest_call(ctx, K_memset, prof + PROFILE_SLOT1, 0, PROFILE_SIZE);
    guest_call(ctx, K_memset, prof + PROFILE_SLOT2, 0, PROFILE_SIZE);
    g_w32(ctx, prof + PROFILE_USE_0, 0);
    g_w32(ctx, prof + PROFILE_USE_1, 0);
    g_w32(ctx, prof + PROFILE_USE_2, 0);
    g_w32(ctx, SMALL_DATA(NETCFG_WORD_57CC), 0);
    g_w32(ctx, SMALL_DATA(NETCFG_DEVICE_FLAG), 0);
    g_w32(ctx, SMALL_DATA(NETCFG_WORD_57E8), 0);
    if (guest_call(ctx, PSO3_Exi_IsDeviceKind) != 0) g_w32(ctx, SMALL_DATA(NETCFG_DEVICE_FLAG), 1);
    guest_call(ctx, PSO3_NetConfig_LoadConnectionProfiles);
    guest_call(ctx, K_memset, base + SETTINGS_NAME_A, 0, 0x20);
    guest_call(ctx, K_strncpy, base + SETTINGS_NAME_A, prof + PROFILE_SLOT2_TEXT_80, 0x1F);
    guest_call(ctx, K_memset, base + SETTINGS_NAME_B, 0, 0x20);
    guest_call(ctx, K_strncpy, base + SETTINGS_NAME_B, prof + PROFILE_TEXT_80, 0x1F);
}

/* PSO3_ChatSensor_Load - original 0x800B3A54, 13 instructions.
 * Loads the chat-sensor resource named by the string at 0x803EBE60 and stores the handle at r13-0x56c4. */
void port_ChatSensor_Load(CPUState* ctx) {
    const u32 h = guest_call(ctx, PSO3_File_LoadDecryptCached, G_STR_CHAT_SENSOR_PRS);
    g_w32(ctx, SMALL_DATA(CHAT_SENSOR_HANDLE), h);
}

/* PSO3_TOSymbolchatColli_ClassShutdown - original 0x800B7230, 11 instructions.
 * Frees the symbol-chat collision class buffer (r13-0x56a0) and clears the pointer. */
void port_TOSymbolchatColli_ClassShutdown(CPUState* ctx) {
    guest_call(ctx, PSO3_OperatorDelete_800A546C, g_u32(ctx, SMALL_DATA(SYMCHAT_COLLI_BUF)));
    g_w32(ctx, SMALL_DATA(SYMCHAT_COLLI_BUF), 0);
}

/* PSO3_TOSymbolchatColli_ClassInit - original 0x800B725C, 38 instructions.
 * Allocates the 0x840-byte buffer of 24 symbol-chat collision entries (0x58 bytes each) into r13-0x56a0,
 * registers it with the resource object (0x8004D46C / 0x8004B1CC / 0x8002C674), initialises the 24 entries
 * with 0x80025DF4 and clears the three words at 0x804A23F0. */
void port_TOSymbolchatColli_ClassInit(CPUState* ctx) {
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, 0x840);
    g_w32(ctx, SMALL_DATA(SYMCHAT_COLLI_BUF), buf);
    const u32 res = guest_call(ctx, PSO3_SetGlobal5C28_Call59138, g_u32(ctx, SMALL_DATA(SYMCHAT_RES_ARG)));
    if (res != 0) guest_call(ctx, PSO3_PRS_Decompress, res, g_u32(ctx, SMALL_DATA(SYMCHAT_COLLI_BUF)));
    guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, res);
    for (u32 i = 0, off = 0; i < 0x18; i++, off += 0x58)
        guest_call(ctx, PSO3_ByteSwap32And16InPlace4, g_u32(ctx, SMALL_DATA(SYMCHAT_COLLI_BUF)) + off);
    for (u32 o = 0; o < 12; o += 4) g_w32(ctx, G_SYMBOLCHAT_COLLI_ENTRY_PTRS + o, 0);
    ctx->gpr[3] = 0xC;
}

/* PSO3_Lobby_PlaySeasonalBgm - original 0x800B7438, 73 instructions (frame 0x20).
 * Picks the lobby background-music cue. It copies a 3-word table (0x803EC248) to its stack, asks the scene
 * (0x8011BAB0) for the current sub-scene and, in the lobby (15), stores the season number from r13-0x598c in
 * r13-0x568c (otherwise it clears it and calls 0x802CB5D0). The season number then selects a cue string
 * (jump table at 0x8044DEA0, 15 entries; cues 1,3,4,5,6,7,9,10,12,14 have their own string, the others use
 * the leftover r3) which is played by 0x8013125C. */
void port_Lobby_PlaySeasonalBgm(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 tab = 0x803EC248u;
    g_w32(ctx, sp + 8, g_u32(ctx, tab));
    g_w32(ctx, sp + 0xC, g_u32(ctx, tab + 4));
    g_w32(ctx, sp + 0x10, g_u32(ctx, tab + 8));
    u32 r3 = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    if ((s32)r3 == 0xF) {
        const s32 a = g_s32(ctx, SMALL_DATA(LOBBY_WORD_597C));
        const u32 b = g_u32(ctx, SMALL_DATA(LOBBY_SEASON_NUMBER));
        g_w32(ctx, SMALL_DATA(LOBBY_BGM_SEASON), b);
        r3 = (a >= 0xF) ? g_u32(ctx, sp + 0x10) : g_u32(ctx, sp + 0xC);
    } else {
        g_w32(ctx, SMALL_DATA(LOBBY_BGM_SEASON), 0);
        r3 = guest_call(ctx, PSO3_Battle_GetStageBgmFile);
    }
    ctx->gpr[3] = r3;
    static const u32 cue[15] = { 0, G_STR_JINGLEBELL_ADX, 0, G_STR_VALENTIN_ADX, G_STR_EASTER_ADX, G_STR_HALLOWEEN_ADX, G_STR_OPEN_ADX,
                                 G_STR_SHOGATSU_ADX, 0, G_STR_VALENTIN_ADX, G_STR_WEDDING_ADX, 0, G_STR_LIVE_ADX, 0, G_STR_LIVE_ADX };
    const u32 idx = g_u32(ctx, SMALL_DATA(LOBBY_BGM_SEASON));
    if (idx <= 0xE && cue[idx] != 0) guest_call(ctx, PSO3_BGM_PlayFile_8013125C, cue[idx]);
    else guest_call(ctx, PSO3_BGM_PlayFile_8013125C);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Lobby_GetPlayerInRange - original 0x800C4610, 34 instructions.
 * (this = r3, player slot = r4 & 0xffff, range = f1). Looks up the player object for the slot; if it exists
 * and the distance between its position (+0x38) and this object's position (+0x38) from 0x8008C188 is
 * less than range squared (single precision) and the player is not flagged by 0x800D254C (returns 1),
 * returns the player object, else 0. */
void port_Lobby_GetPlayerInRange(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double range = ctx->fpr[1];
    const u32 pl = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, ctx->gpr[4] & 0xFFFFu);
    if (pl != 0) {
            guest_call(ctx, PSO3_Vec3_DistXZSq_b, self + OBJ_POS, pl + OBJ_POS);
        const float f31 = (float)range;
        const float lim = f31 * f31;
        if (ctx->fpr[1] < (double)lim) {
            if (guest_call(ctx, PSO3_TObj_HasFlag334_100, pl) == 1) { ctx->gpr[3] = 0; return; }
            ctx->gpr[3] = pl;
            return;
        }
    }
    ctx->gpr[3] = 0;
}

/* PSO3_TObjWarpLobby_OpenDestMenu - original 0x800C486C, 46 instructions.
 * (this = r3). Builds the warp-destination menu window: gets the layout entry 0x33, creates a 0x14-line
 * menu from it, stores it in this+0xb0, adds 5 entries (texts 0x70..0x74, id 0xf+i, style 6) then 15
 * entries (texts 0x61..0x6f, id i, style 6), sets its size (288 x 160) and opens it. */
void port_TObjWarpLobby_OpenDestMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 r3 = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0x33);
    r3 = guest_call(ctx, PSO3_TWindowMenu_Create4, r3, 0x14);
    g_w32(ctx, self + WARPLOBBY_DEST_MENU, r3);
    for (u32 i = 0; i < 5; i++) {
        const u32 txt = guest_call(ctx, PSO3_Text_GetGroup6, 0x70 + i);
        guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + WARPLOBBY_DEST_MENU), txt, 6, 0xF + i);
    }
    for (u32 i = 0; i < 15; i++) {
        const u32 txt = guest_call(ctx, PSO3_Text_GetGroup6, 0x61 + i);
        guest_call(ctx, PSO3_TWindow_AddItem, g_u32(ctx, self + WARPLOBBY_DEST_MENU), txt, 6, i);
    }
    ctx->fpr[1] = g_f32(ctx, CONST_POOL(WARPLOBBY_MENU_W));
    ctx->fpr[2] = g_f32(ctx, CONST_POOL(WARPLOBBY_MENU_H));
    guest_call(ctx, PSO3_TWindow_SetScrollBottom, g_u32(ctx, self + WARPLOBBY_DEST_MENU));
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, g_u32(ctx, self + WARPLOBBY_DEST_MENU));
    guest_call(ctx, PSO3_TWindowBase_SetFlag10, g_u32(ctx, self + WARPLOBBY_DEST_MENU));
    guest_call(ctx, PSO3_ShortCut_Call1547d4IfActive);
}

/* PSO3_TObjWarpLobby_Update - original 0x800C49C0, 82 instructions.
 * (this = r3). Per frame: advances the float at +0xc8 by a constant (4.0), wrapping it to 0 when it passes
 * the entry count of the table at +0xd8 minus one, and advances the float at +0xc4 by 336.0. Then, if
 * a player is in range (0x800C4610 with the range at +0xac and the player slot from r13-0x5bb8) and the
 * object's vtable slot 0x40 accepts, it opens the destination menu once (+0xb0) and, when the menu has
 * an answer (0x80021620), takes it (0x8016BD28), deletes the window and hands the answer to 0x8009655C;
 * when no player is in range or the vtable call refuses, an open menu is closed and cleared. */
void port_TObjWarpLobby_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    float f0 = g_f32(ctx, CONST_POOL(WARPLOBBY_ROW_STEP));
    float f1 = g_f32(ctx, self + WARPLOBBY_ROW_POS);
    f0 = f1 + f0;
    { union { float f; u32 u; } x; x.f = f0; g_w32(ctx, self + WARPLOBBY_ROW_POS, x.u); }
    u32 r3 = g_u32(ctx, self + WARPLOBBY_TABLE);
    f0 = g_f32(ctx, self + WARPLOBBY_ROW_POS);
    r3 = g_u32(ctx, r3 + 4);
    f1 = (float)(double)(u32)(r3 - 1);       /* the 0x43300000 / 2^52 int-to-float trick */
    if (f1 < f0) {
        union { float f; u32 u; } x; x.f = g_f32(ctx, CONST_POOL(F32_0_0)); g_w32(ctx, self + WARPLOBBY_ROW_POS, x.u);
    }
    f1 = g_f32(ctx, self + WARPLOBBY_SCROLL);
    f0 = g_f32(ctx, CONST_POOL(WARPLOBBY_SCROLL_STEP));
    f0 = f1 + f0;
    { union { float f; u32 u; } x; x.f = f0; g_w32(ctx, self + WARPLOBBY_SCROLL, x.u); }
    /* is a player within range of this warp? */
    const u32 slot = g_u32(ctx, G_GAME_HUD_SEAT);
    ctx->fpr[1] = g_f32(ctx, self + WARPLOBBY_RANGE);
    const u32 pl = guest_call(ctx, PSO3_Lobby_GetPlayerInRange, self, slot & 0xFFFFu);
    if (pl != 0) {
        const u32 vt = g_u32(ctx, self + OBJ_VTABLE);
        const u32 fn = g_u32(ctx, vt + 0x40);
        if (guest_call(ctx, fn, self) != 0) {
            if (g_u32(ctx, self + WARPLOBBY_DEST_MENU) == 0) {
                if (guest_call(ctx, PSO3_TObjInfoCol_IsGlobal5998Zero) != 0) guest_call(ctx, PSO3_TObjWarpLobby_OpenDestMenu, self);
            }
            r3 = g_u32(ctx, self + WARPLOBBY_DEST_MENU);
            ctx->gpr[3] = r3;
            if (r3 != 0) {
                if (guest_call(ctx, PSO3_TWindowBase_GetFlag2, r3) != 0) {
                    const u32 ans = guest_call(ctx, PSO3_Window_GetCurrentEntry, g_u32(ctx, self + WARPLOBBY_DEST_MENU));
                    const u32 win = g_u32(ctx, self + WARPLOBBY_DEST_MENU);
                    if (win != 0) {
                        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, win);
                        g_w32(ctx, self + WARPLOBBY_DEST_MENU, 0);
                        guest_call(ctx, PSO3_ShortCut_Call15481cIfActive);
                    }
                    guest_call(ctx, PSO3_Lobby_RefreshAndChange, ans);
                }
            }
            return;
        }
    }
    r3 = g_u32(ctx, self + WARPLOBBY_DEST_MENU);
    ctx->gpr[3] = r3;
    if (r3 != 0) {
        guest_call(ctx, PSO3_Window_Close, r3);
        g_w32(ctx, self + WARPLOBBY_DEST_MENU, 0);
        guest_call(ctx, PSO3_ShortCut_Call15481cIfActive);
    }
}

/* PSO3_TObjWarpLobby_Dtor - original 0x800C4B08, 22 instructions.
 * (this = r3, flags = r4). If this is non-null: sets the vtable to 0x8044FAF0, runs the base destructor
 * 0x800C3BE4 (this, 0) and, when the (signed 16-bit) flag is positive, frees the object (0x801344EC).
 * Returns this. */
void port_TObjWarpLobby_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 flags = (s16)ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, 0x80450000u - 0x510u);
        guest_call(ctx, PSO3_TObjAreaWarp_Dtor, self, 0);
        if (flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TObjWarpLobby_Ctor - original 0x800C4B60, 53 instructions.
 * (this = r3). Runs the base constructor 0x800C3C70, sets the vtable (0x8044FAF0), copies the id from
 * r13-0x7aa8 to this+0, clears the floats at +0xc4 / +0xc8 and the words +0xb0 / +0xd0 / +0xd4 / +0xdc,
 * takes the table pointer (the word at +4 of the record at (r13-0x5610)+0x434) into +0xd8, clamps the
 * mode at +0x88 to 0..1 and sets +0xcc to 0 when the mode is 1, else 1. Returns this. */
void port_TObjWarpLobby_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TObjAreaWarp_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, 0x80450000u - 0x510u);
    const float f0 = g_f32(ctx, CONST_POOL(F32_0_0));
    g_w32(ctx, self + 0, g_u32(ctx, SMALL_DATA(WARPLOBBY_OBJ_ID)));
    { union { float f; u32 u; } x; x.f = f0; g_w32(ctx, self + WARPLOBBY_ROW_POS, x.u); g_w32(ctx, self + WARPLOBBY_SCROLL, x.u); }
    g_w32(ctx, self + WARPLOBBY_DEST_MENU, 0);
    g_w32(ctx, self + WARPLOBBY_WORD_D0, 0);
    g_w32(ctx, self + WARPLOBBY_WORD_D4, 0);
    u32 r3 = g_u32(ctx, SMALL_DATA(WARPLOBBY_TABLE_OWNER));
    r3 = g_u32(ctx, r3 + WARPLOBBY_TABLE_REC);
    g_w32(ctx, self + WARPLOBBY_TABLE, g_u32(ctx, r3 + 4));
    g_w32(ctx, self + WARPLOBBY_WORD_DC, 0);
    if (g_s32(ctx, self + WARPLOBBY_MODE) < 0) g_w32(ctx, self + WARPLOBBY_MODE, 0);
    if (g_s32(ctx, self + WARPLOBBY_MODE) > 1) g_w32(ctx, self + WARPLOBBY_MODE, 1);
    g_w32(ctx, self + WARPLOBBY_FLAG_CC, g_s32(ctx, self + WARPLOBBY_MODE) == 1 ? 0 : 1);
    ctx->gpr[3] = self;
}

/* PSO3_TObjWarpLobby_Create - original 0x800C62DC, 19 instructions.
 * (r3 = parameter). Allocates 0xE0 bytes (0x80134514) and, if that worked, constructs the warp object
 * there with the allocation, the id at r13-0x5054 and the parameter. Returns the object or 0. */
void port_TObjWarpLobby_Create(CPUState* ctx) {
    const u32 param = ctx->gpr[3];
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0xE0);
    if (obj != 0) obj = guest_call(ctx, PSO3_TObjWarpLobby_Ctor, obj, g_u32(ctx, G_WEIGHT_OWNER_PTR), param);
    ctx->gpr[3] = obj;
}

/* PSO3_Scene_ReloadLobbyBlocking - original 0x800C77FC, 79 instructions (frame 0x30).
 * Re-runs the lobby scene set-up and teardown in one go (used by the loading transitions): clears and
 * rebuilds the scene lists, lets every one of the 12 lobby player objects take part in the update
 * (once with a scratch record at sp+8, once with the record at r13-0x5064 and a vtable call at +0x20),
 * runs the frame steps and finally releases the scratch record. */
void port_Scene_ReloadLobbyBlocking(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* L = the object layer list used by every scene step below */
    const u32 L = 0x804B0000u - 0x5D6Cu;
    guest_call(ctx, PSO3_TLobby_BeginPendingAction, 0);
    guest_call(ctx, PSO3_TObjPlayer_SendSub22_Local);
    guest_call(ctx, PSO3_Adx_StopAll);
    guest_call(ctx, PSO3_Adx_Stop_Thunk2);
    /* scratch parent object on the stack that lobby players are parked on during the reload */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, sp + 8, 0);
    guest_call(ctx, PSO3_Frame_RunForeverAndFlagTasks);
    guest_call(ctx, PSO3_PadState_ResetAll);
    guest_call(ctx, PSO3_Frame_End_800FC81C);
    guest_call(ctx, PSO3_Frame_End_800FC81C);
    for (u32 i = 0; i < 12; i++) {
        const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, i);
        if (p != 0) guest_call(ctx, PSO3_TObject_SetParent, p, sp + 8);
    }
    /* drop all scene objects and rebuild the scene */
    guest_call(ctx, PSO3_ObjLayers_DeleteAllChildren, L);
    guest_call(ctx, PSO3_NullStub_e8d4);
    guest_call(ctx, PSO3_TMapCsnCtrl_Create);
    guest_call(ctx, PSO3_QuadSprites_Init);
    guest_call(ctx, PSO3_Scene_InitCameraAndLoader_Thunk);
    guest_call(ctx, PSO3_SysInit_TextTable_InitTerm);
    guest_call(ctx, PSO3_Stage_LoadSceneMotion_Thunk);
    guest_call(ctx, PSO3_Stage_LoadMapGvm);
    guest_call(ctx, PSO3_Light_ApplySceneEntry);
    guest_call(ctx, PSO3_SetData_StoreStateAndFree);
    guest_call(ctx, PSO3_SetData_ResetAll);
    guest_call(ctx, PSO3_Area_ApplyStateEntry, 0xF);
    guest_call(ctx, PSO3_SetData_LoadAreaSets);
    guest_call(ctx, PSO3_Scene_CreateSceneObjects);
    guest_call(ctx, PSO3_Field_Teardown);
    guest_call(ctx, PSO3_ObjList_PreUpdate_Stub_80133498, L);
    guest_call(ctx, PSO3_Task_UpdateWithLayerMask_80133E70, L);
    guest_call(ctx, PSO3_ObjList_Present_80133440, L);
    for (u32 i = 0; i < 12; i++) {
        const u32 p = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, i);
        if (p != 0) {
            guest_call(ctx, PSO3_TObject_SetParent, p, g_u32(ctx, SMALL_DATA(LOBBY_SCENE_ROOT)));
            const u32 vt = g_u32(ctx, p + OBJ_VTABLE);
            const u32 fn = g_u32(ctx, vt + 0x20);
            guest_call(ctx, fn, p);
        }
    }
    /* reattach the players and finish up */
    guest_call(ctx, PSO3_TLobby_ResolvePendingAction);
    guest_call(ctx, PSO3_TObjPlayer_SendSub23_Local);
    guest_call(ctx, PSO3_TObjBgmColCtrl_CreateAll);
    guest_call(ctx, PSO3_TObject_Dtor, sp + 8, 0xFFFFFFFFu);
    port_frame_leave(ctx, 0x30);
}

/* PSO3_Scene15_Online_Exit - original 0x800C7D24, 51 instructions.
 * Leaves the online lobby scene: shuts the object/UI lists down (0x801335FC, 0x80133548 on the list at
 * 0x804AA294), releases the object at r13-0x5078, runs 30 empty frames, shuts down the scene services,
 * frees the two work areas (0x804506A8 size 0x40 and 0x80450520 size 0x188), clears the lobby block
 * (r13-0x5bb8) and (r13-0x555c) and ends with one more frame. */
void port_Scene15_Online_Exit(CPUState* ctx) {
    const u32 L = 0x804B0000u - 0x5D6Cu;
    guest_call(ctx, PSO3_Adx_StopAll);
    guest_call(ctx, PSO3_Adx_Stop_Thunk2);
    guest_call(ctx, PSO3_Net_Snd05_Disconnect_Thunk);
    guest_call(ctx, PSO3_Scene_TermItemAndNpcSystems);
    guest_call(ctx, PSO3_ObjLayers_DeleteAllChildren, L);
    guest_call(ctx, PSO3_ObjLayers_UpdateAll, L);
    guest_call(ctx, PSO3_TObject_DeleteChildren_801348F0, g_u32(ctx, G_GAME_OBJ_ROOT_A));
    guest_call(ctx, SDK_PPCSync);
    for (int i = 0; i < 0x1E; i++) guest_call(ctx, PSO3_Frame_End_800FC81C);
    guest_call(ctx, PSO3_SysHeap_Free_Thunk2);
    if (g_s32(ctx, SMALL_DATA(SCENE15_NET_FAILED)) == 0) guest_call(ctx, PSO3_AreaDoor_InvokeHandler, 0x804B0000u - 0x60E0u);
    guest_call(ctx, PSO3_SysInit_ChrCrBufferB_Term);
    guest_call(ctx, PSO3_PlyMotionSet_ShutdownLobby);
    guest_call(ctx, PSO3_InitTable_RunReverse, 0x80450000u + 0x6A8u, 0x40);
    guest_call(ctx, PSO3_InitTable_RunReverse, 0x80450000u + 0x520u, 0x188);
    guest_call(ctx, PSO3_Object_ReleaseGlobal3b58);
    g_w32(ctx, G_GAME_HUD_SEAT, 0);
    g_w32(ctx, SMALL_DATA(SCENE15_WORD_555C), 0);
    guest_call(ctx, PSO3_RelFileList_DeleteAll);
    guest_call(ctx, PSO3_NullStub_e8d4);
    guest_call(ctx, PSO3_Frame_End_800FC81C);
}

/* PSO3_Scene15_Online_Tick - original 0x800C8090, 13 instructions.
 * One tick of the online scene: runs the handler 0x800C7DF0 when 0x8001FAA0 says yes, else 0x800C7F38. */
void port_Scene15_Online_Tick(CPUState* ctx) {
    if (guest_call(ctx, PSO3_GetGlobal54A8_8001FAA0) != 0) guest_call(ctx, PSO3_LobbyScene_FrameTick);
    else guest_call(ctx, PSO3_FieldScene_FrameTick);
}

/* PSO3_Scene15_Online_Enter - original 0x800C80C4, 176 instructions (frame 0x20).
 * Enters the online lobby scene: initialises the system services, loads the lobby, then runs the lobby
 * loading loop (object update, lists, frame) until the loader says it is done, and finally either builds
 * the lobby objects (the TNetSession 0x24 bytes via 0x80098C74 and the 0x20-byte object via 0x800FCD6C)
 * and starts the lobby, or - when the early check 0x8004BF9C succeeds - leaves right away. */
void port_Scene15_Online_Enter(CPUState* ctx) {
    const u32 L = 0x804B0000u - 0x5D6Cu;
    const u32 W = 0x804B0000u - 0x60E0u;
    u32 r29;
    guest_call(ctx, PSO3_CardBattle_SetOnlineFlag, 1);
    guest_call(ctx, PSO3_RuleMenu_ResetState);
    guest_call(ctx, PSO3_Identity_UpdateRatingField);
    guest_call(ctx, PSO3_AePackage_CreateWithAllocAlt);
    guest_call(ctx, PSO3_Lobby_LoadGuildCardSlots);
    g_w32(ctx, SMALL_DATA(SCENE15_ONLINE_FLAG), 1);
    guest_call(ctx, PSO3_Mem_MoveThunk2);
    guest_call(ctx, PSO3_Mem_ZeroThunkY);
    guest_call(ctx, PSO3_SyncAppearanceToPlayer, 0);
    g_w32(ctx, SMALL_DATA(SCENE15_WORD_55EC), 0);
    g_w32(ctx, SMALL_DATA(SCENE15_WORD_555C), 0);
    guest_call(ctx, PSO3_Gx_SetCopyClearRGBA, 0, 0, 0);
    guest_call(ctx, PSO3_NullStub_e8d4);
    guest_call(ctx, PSO3_Stub_Nop_BY);
    guest_call(ctx, PSO3_PadState_ResetAll);
    guest_call(ctx, PSO3_PendingReload_ClearB_8000EA70);
    guest_call(ctx, PSO3_Scene_SetReturnScene, 1);
    guest_call(ctx, PSO3_ExitReason_Set, 0xF);
    guest_call(ctx, PSO3_RelFileList_DeleteAll);
    guest_call(ctx, PSO3_TMapCsnCtrl_Create);
    guest_call(ctx, PSO3_QuadSprites_Init);
    guest_call(ctx, PSO3_Scene_InitCameraAndLoader_Thunk);
    guest_call(ctx, PSO3_SceneInit_ClearAbort);
    guest_call(ctx, PSO3_Disc_SetResumeCallbackForScene);
    guest_call(ctx, PSO3_InitTable_RunForward, 0x80450000u + 0x520u, 0x188);
    if (guest_call(ctx, PSO3_SceneInit_IsAborted) != 0) {
        guest_call(ctx, PSO3_SceneInit_ClearAbort);
        guest_call(ctx, PSO3_CallHook5c10);
        guest_call(ctx, PSO3_Scene_Reset4c0d8AndCall8fec);
        guest_call(ctx, PSO3_Field_Teardown);
        return;
    }
    guest_call(ctx, PSO3_Scene_Reset4c0d8AndCall8fec);
    guest_call(ctx, PSO3_Area_ResetToDefault_ThunkA);
    guest_call(ctx, PSO3_AreaState_SetField0, 0xF, 0xF);
    guest_call(ctx, PSO3_Area_ApplyStateEntry, 0xF);
    guest_call(ctx, PSO3_SysInit_AdTitleTex_InitPair);
    guest_call(ctx, PSO3_TAdDialingGC_Create, g_u32(ctx, SMALL_DATA(SCENE15_DIALING_ARG)));
    g_w32(ctx, SMALL_DATA(SCENE15_NET_FAILED), guest_call(ctx, PSO3_Net_StackStartup));
    guest_call(ctx, PSO3_TAdDialingGC_OnConnectionStatus);
    /* loading loop: update and present the object lists until the loader is done or the disc errors */
    guest_call(ctx, PSO3_Object_Set1cGlobal, 0);
    r29 = L;
    for (;;) {
        if (guest_call(ctx, PSO3_Global_Get4bd0) == 0) break;
        guest_call(ctx, PSO3_Nj_ApplyViewport_8038B558);
        guest_call(ctx, PSO3_Pad_Update_800C97E8);
        guest_call(ctx, PSO3_Input_UpdateFrame_800C9790);
        guest_call(ctx, PSO3_ObjList_PreUpdate_Stub_80133498, L);
        guest_call(ctx, PSO3_Task_UpdateWithLayerMask_80133E70, L);
        guest_call(ctx, PSO3_ObjList_Draw_80133834, L);
        guest_call(ctx, PSO3_ObjList_Present_80133440, L);
        guest_call(ctx, PSO3_FileServer_AsyncReadUpdate_8004DBB0);
        guest_call(ctx, PSO3_Sound_FrameUpdate_80130860);
        guest_call(ctx, PSO3_MemCard_OpStateMachine_8011A13C);
        if ((int8_t)guest_call(ctx, PSO3_Disc_PollError_800C96DC) != 0) break;
        guest_call(ctx, PSO3_Frame_End_800FC81C);
    }
    guest_call(ctx, PSO3_Object_Set1cGlobal, 1);
    guest_call(ctx, PSO3_SysInit_AdTitleTex_TermPair);
    /* network start-up failed: save and go to scene 0x12 */
    if (g_s32(ctx, SMALL_DATA(SCENE15_NET_FAILED)) != 0) {
        guest_call(ctx, PSO3_Save_WriteAll);
        guest_call(ctx, PSO3_ExitReason_Set, 2);
        guest_call(ctx, PSO3_Scene_Request_8000EA98, 0x12);
        guest_call(ctx, PSO3_Field_Teardown);
    } else {
        /* connected: build the 0x24-byte net session and the 0x20-byte game protocol object, then enter the lobby area */
        r29 = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x24);
        if (r29 != 0) r29 = guest_call(ctx, PSO3_NetSession_Ctor, r29, g_u32(ctx, G_GAME_OBJ_ROOT_A));
        {
            const u32 o = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
            if (o != 0) guest_call(ctx, PSO3_TGameProtocol_Ctor, o, g_u32(ctx, G_GAME_OBJ_ROOT_A));
        }
        guest_call(ctx, PSO3_Stub_Nop_DX);
        guest_call(ctx, PSO3_TLobby_BeginPendingAction, 0);
        if (guest_call(ctx, PSO3_Global_Return0G) != 0) {
            guest_call(ctx, PSO3_SysInit_SetDataLoad_Init);
            guest_call(ctx, PSO3_Record_InitForIndex, W, 0);
        } else {
            guest_call(ctx, PSO3_RingBuffer_Init, W, 0xF, 0xF);
            guest_call(ctx, PSO3_AreaRef_SetArea, W, 0, 0);
            guest_call(ctx, PSO3_Scene_SetCurrent, 0xF);
            guest_call(ctx, PSO3_Global_Set5398, 0xF);
            guest_call(ctx, PSO3_AreaState_SetField0, 0xF, 0xF);
        }
        guest_call(ctx, PSO3_AreaRef_EnterArea, W);
        guest_call(ctx, PSO3_Field_Teardown);
        guest_call(ctx, PSO3_TLobby_ResolvePendingAction);
        guest_call(ctx, PSO3_ObjList_PreUpdate_Stub_80133498, L);
        guest_call(ctx, PSO3_Task_UpdateWithLayerMask_80133E70, L);
        guest_call(ctx, PSO3_ObjList_Present_80133440, L);
        if (guest_call(ctx, PSO3_Global_Return0G) != 0) guest_call(ctx, PSO3_Net_UdpSendTest);
        else guest_call(ctx, PSO3_Net_StartConnectFlow, r29);
    }
    g_w32(ctx, G_GAME_FIGURE_TICK, 0);
    g_w16(ctx, SMALL_DATA(SCENE15_HALF_55F0), 0);
    g_w32(ctx, SMALL_DATA(SCENE15_WORD_55E4), 0);
    guest_call(ctx, PSO3_Frame_End_800FC81C);
}

/* PSO3_TObjPlayer_UpdateLobbyFlag20000 - original 0x800DA738, 18 instructions.
 * (this = r3). Asks 0x8011BAF4 whether the lobby flag should be on, and calls 0x800D3BC0 (yes) or
 * 0x800D3BE4 (no) with this. */
void port_TObjPlayer_UpdateLobbyFlag20000(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Scene_IsBattleOrSubOutsideList, self) != 0) guest_call(ctx, PSO3_TObjPlayer_ClearFlag334_20000, self);
    else guest_call(ctx, PSO3_TObjPlayer_SetFlag334_20000, self);
}

/* PSO3_LobbyRec_ByteSwapAll - original 0x800F0434, 25 instructions.
 * (rec = r3). Byte-swaps the lobby record in place: the 30 player entries of 0x1c bytes starting at +4
 * (0x80092FFC), then the parts at +0x370 (0x80093034), +0x34c (0x8001ACD4) and +0x3c0 (0x800F0498). */
void port_LobbyRec_ByteSwapAll(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    for (u32 i = 0, off = 0; i < 0x1E; i++, off += 0x1C)
        guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkL, rec + off + 4);
    guest_call(ctx, PSO3_LobbyRec_ByteSwapSub, rec + PKEDITOR_STRUCT50);
    guest_call(ctx, PSO3_BattleParam_SwapAttack, rec + PKEDITOR_RECORD24);
    guest_call(ctx, PSO3_TPlyPKEditor_ActionPalette_ByteSwap_Thunk, rec + PKEDITOR_PALETTES);
}

/* LobbyRec fields (named in readability round 3). */
enum {
    LOBBYREC_PLAYERS = 0x10,   /* start of the array of 0x43C-byte player records */
};

/* PSO3_LobbyRec_CopyToSlotA - original 0x800F531C, 47 instructions.
 * (dst = r3, src = r4). Copies the lobby record header (word at +0 and the bytes +4..+0xf, byte by byte)
 * and then each 0x43c-byte player record from +0x10 up to +0x32e0 with 0x80093C24 (dst, src). Returns dst. */
void port_LobbyRec_CopyToSlotA(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    u32 d = dst + LOBBYREC_PLAYERS, s = src + LOBBYREC_PLAYERS;
    const u32 end = dst + LOBBYREC_PLAYERS_END;
    g_w32(ctx, dst, g_u32(ctx, src));
    for (u32 i = 4; i <= 0xF; i++) g_w8(ctx, dst + i, g_u8(ctx, src + i));
    do {
        guest_call(ctx, PSO3_LobbyRec_Copy, d, s);
        d += JOINREC_SIZE;
        s += JOINREC_SIZE;
    } while (d < end);
    ctx->gpr[3] = dst;
}

/* PSO3_Net_LoadSettingsFromCard - original 0x800A33F0, 205 instructions (frame 0x2C0).
 * Reads the network settings from the memory card (Dolphin SDK card/NAND-style calls 0x803A....). It
 * initialises the card layer, picks the one or two slots to look at from the setting at r13-0x5d02
 * (slot list at sp+0x14), and for each slot runs a small state machine (r25 = phase, r24 = step) that
 * mounts/opens the card (0x803A3FC4 / 0x803A44B0 + 0x8038CF94 / 0x803A3878), polls it (0x803A4054 /
 * 0x803A3938, 200 = still busy), runs one frame (0x800FC81C) per poll and ends in "found" (r31 = 1, bit 0
 * of r13-0x5814 set) or "failed". Afterwards, if something was found and the profiles are not already loaded
 * (0x800A3AFC), it reads the card's name and key text into locals and returns 1 when both are non-empty.
 * Returns r31 (0 or 1). */
void port_Net_LoadSettingsFromCard(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x2C0);
    u32 r31 = 0, r30 = 0, r25, r24, r26;
    g_w16(ctx, SMALL_DATA(NET_CARD_FOUND_FLAGS), 0);
    {
        const u32 t = 0x803F0000u - 0x4BB0u;
        const u32 a = g_u32(ctx, t), b = g_u32(ctx, t + 4);
        g_w32(ctx, sp + 0x14, a);
        g_w32(ctx, sp + 0x18, b);
    }
    guest_call(ctx, 0x803E0B58u, sp + 8);
    if (g_u32(ctx, sp + 8) == 5) g_w32(ctx, sp + 8, 4);
    if (g_u16(ctx, SMALL_DATA(NET_CARD_INITIALISED)) != 0) {
        guest_call(ctx, 0x803A3804u);
        g_w16(ctx, SMALL_DATA(NET_CARD_INITIALISED), 0);
    }
    guest_call(ctx, 0x803A3058u, 0, g_u32(ctx, SMALL_DATA(NET_CARD_WORKAREA)), g_u32(ctx, sp + 8));
    guest_call(ctx, 0x803A3148u, 0);
    g_w16(ctx, SMALL_DATA(NET_CARD_INITIALISED), 1);
    guest_call(ctx, 0x803A3148u, 0);
    guest_call(ctx, PSO3_Global_Get4fd8);
    guest_call(ctx, 0x803A25F8u);
    guest_call(ctx, PSO3_DiscError_ConfigureLanguage);
    const s32 mode = g_s16(ctx, SMALL_DATA(NET_CARD_SLOT_MODE));
    s32 r22 = 0, r23 = 2;
    if (mode == 1) { r22 = 0; r23 = 1; }
    else if (mode == 2) { r22 = 1; r23 = 2; }
    for (; r22 < r23; r22++) {
        const u32 r27 = g_u32(ctx, sp + 0x14 + (u32)r22 * 4);
        r26 = 1; r25 = 1; r24 = 1;
        while (r26 != 0) {
            guest_call(ctx, 0x803A233Cu);
            guest_call(ctx, 0x803A3798u);
            if ((s32)r25 == 1) {
                int do_poll = 0;
                if ((s32)r24 == 2) do_poll = 1;
                else if ((s32)r24 == 1) {
                    if ((s32)guest_call(ctx, 0x803A3FC4u, r27) < 0) { r25 = 0; r24 = 0; }
                    else { r24 = 2; do_poll = 1; }
                }
                if (do_poll) {
                    const s32 r = (s32)guest_call(ctx, 0x803A4054u, sp + 0x10, sp + 0xC);
                    if (r == 0xC8) { /* still busy */ }
                    else if (r > 0xC8) { r25 = 0; r24 = 0; }
                    else if (r == 0) {
                        if (g_s32(ctx, sp + 0x10) == 0) { r25 = 2; r24 = 1; }
                        else { r25 = 0; r24 = 0; }
                    } else { r25 = 0; r24 = 0; }
                }
            } else if ((s32)r25 == 0) {
                r26 = 0;
            } else if ((s32)r25 == 2) {
                int do_poll = 0;
                if ((s32)r24 == 2) do_poll = 1;
                else if ((s32)r24 == 1) {
                    guest_call(ctx, 0x803A44B0u);
                    r30 = guest_call(ctx, PSO3_SysHeap_Alloc_8038CF94);
                    if (r30 == 0) { r25 = 0; r24 = 0; }
                    else if ((s32)guest_call(ctx, 0x803A3878u, r27, r30) < 0) {
                        guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, r30);
                        r25 = 0; r24 = 0;
                    } else { r24 = 2; do_poll = 1; }
                }
                if (do_poll) {
                    const s32 r = (s32)guest_call(ctx, 0x803A3938u, sp + 0x10, sp + 0xC);
                    if (r == 0xC8) { /* still busy */ }
                    else if (r > 0xC8) {
                        guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, r30);
                        r25 = 0; r24 = 0;
                    } else if (r == 0) {
                        guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, r30);
                        const u32 f = g_u16(ctx, SMALL_DATA(NET_CARD_FOUND_FLAGS));
                        r25 = 0; r24 = 0; r31 = 1;
                        g_w16(ctx, SMALL_DATA(NET_CARD_FOUND_FLAGS), f | 1);
                    } else {
                        guest_call(ctx, PSO3_SysHeap_Free_8038CFEC, r30);
                        r25 = 0; r24 = 0;
                    }
                }
            }
            guest_call(ctx, PSO3_Frame_End_800FC81C);
        }
        if (r31 != 0) break;
    }
    guest_call(ctx, 0x803A25DCu);
    guest_call(ctx, PSO3_MemCard_MountSlotWithCardInit_Thunk);
    u32 ret;
    if (r31 == 0) {
        ret = 0;
    } else if (guest_call(ctx, PSO3_Exi_IsDeviceKind) != 0) {
        ret = 1;
    } else {
        guest_call(ctx, K_memset, sp + 0x1C, 0, 0x270);
        guest_call(ctx, 0x803A4738u, sp + 0x20, 0x80);
        guest_call(ctx, 0x803A4D54u, 0, sp + 0xC0, 0x40);
        if ((int8_t)g_u8(ctx, sp + 0x20) == 0) ret = 0;
        else if ((int8_t)g_u8(ctx, sp + 0xC0) != 0) ret = r31;
        else ret = 0;
    }
    ctx->gpr[3] = ret;
    port_frame_leave(ctx, 0x2C0);
}

/* CardLogin fields (named in readability round 3). */
enum {
    LOGIN_WORD_C = 0xC,   /* u32 word of the card login record */
    LOGIN_WORD_10 = 0x10,   /* u32 word of the card login record */
    LOGIN_WORD_14 = 0x14,   /* u32 word of the card login record */
};

/* PSO3_NetConfig_LoadConnectionProfiles - original 0x800A474C, 248 instructions (frame 0x4F0).
 * Loads the three connection profiles (stored as profile 1, 2 and 0 by 0x800A39B8 into a scratch record at
 * sp+0x274...) into the profile slots at 0x804A0848+0x7DC (0x1cc bytes each): the text fields are
 * strncpy'd from the scratch record (sizes 0x7f, 0x1f x4, 0x3f x3, offsets +0 +0x80 +0xa0 +0xc0 +0xe0 +0x100
 * +0x140 +0x180 of the slot), the two numbers at +0x1c0 / +0x1c4 are filled by 0x800A4B2C and the "valid"
 * word at +0x1c8 is set to 1 (or 0 if the profile could not be read). It also sets the flag at
 * 0x804A0848+0xE68 from 0x800A37B0 and - when r13-0x57dc is 1 and 0x800A38B0 reads the card record - copies
 * the card login record (address, 6 words, 4 text fields and a 16-bit port) into 0x804A0848+0xD40..0xE60. */
void port_NetConfig_LoadConnectionProfiles(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x4F0);
    const u32 base = G_ISP_NAME_BUF;
    const u32 prof = base + SETTINGS_PROFILES;
    static const u32 doff[8] = { 0x00, 0x80, 0xA0, 0xC0, 0xE0, 0x100, 0x140, 0x180 };
    static const u32 soff[8] = { 0x278, 0x2F8, 0x318, 0x358, 0x398, 0x3E0, 0x400, 0x440 };
    static const u32 slen[8] = { 0x7F, 0x1F, 0x1F, 0x1F, 0x1F, 0x3F, 0x3F, 0x3F };
    static const u32 which[3] = { 1, 2, 0 };
    static const u32 slot[3] = { 0x000, 0x1CC, 0x398 };
    if (guest_call(ctx, PSO3_Global_Get5814Bit0) == 1) g_w32(ctx, base + SETTINGS_ONLINE_FLAG, 1);
    else g_w32(ctx, base + SETTINGS_ONLINE_FLAG, 0);
    for (int k = 0; k < 3; k++) {
        const u32 b = prof + slot[k];
        if (guest_call(ctx, PSO3_Record_ClearBlock, which[k], sp + 0x274) == 0) {
            for (int i = 0; i < 8; i++) guest_call(ctx, K_strncpy, b + doff[i], sp + soff[i], slen[i]);
            guest_call(ctx, PSO3_Struct_CopyWordC, b + PROFILE_NUM_A, sp + 0x3D8);
            guest_call(ctx, PSO3_Struct_CopyWordC, b + PROFILE_NUM_B, sp + 0x3DC);
            g_w32(ctx, b + PROFILE_USE_0, 1);
        } else {
            g_w32(ctx, b + PROFILE_USE_0, 0);
        }
    }
    {
        const u32 flag = g_u32(ctx, SMALL_DATA(NETCFG_DEVICE_FLAG));
        const u32 c = base + SETTINGS_CARD_LOGIN;
        g_w32(ctx, c + LOGIN_VALID, 0);
        if (flag == 1) {
            if (guest_call(ctx, PSO3_Record_ClearBlockAlt, sp + 8) == 0) {
                const u32 r11 = g_u32(ctx, sp + 0xC);
                const u32 r10 = g_u32(ctx, sp + 0xB0), r9 = g_u32(ctx, sp + 0xB4), r8 = g_u32(ctx, sp + 0xB8);
                const u32 r7 = g_u32(ctx, sp + 0xBC), r6 = g_u32(ctx, sp + 0xC0), r0 = g_u32(ctx, sp + 0xC4);
                g_w32(ctx, base + SETTINGS_CARD_LOGIN, r11);
                g_w32(ctx, c + 4, r10);
                g_w32(ctx, c + 8, r9);
                g_w32(ctx, c + LOGIN_WORD_C, r8);
                g_w32(ctx, c + LOGIN_WORD_10, r7);
                g_w32(ctx, c + LOGIN_WORD_14, r6);
                g_w32(ctx, c + LOGIN_WORD_18, r0);
                guest_call(ctx, K_strncpy, c + LOGIN_TEXT_7C, sp + 0x10, 0x7F);
                guest_call(ctx, K_strncpy, c + LOGIN_TEXT_FC, sp + 0x90, 0x1F);
                guest_call(ctx, K_strncpy, c + LOGIN_TEXT_1C, sp + 0xCC, 0x1F);
                guest_call(ctx, K_strncpy, c + LOGIN_TEXT_3C, sp + 0x10C, 0x3F);
                const u32 port = g_u16(ctx, sp + 0x24C);
                g_w32(ctx, c + LOGIN_VALID, 1);
                g_w16(ctx, c + LOGIN_PORT, port);
            }
        }
    }
    port_frame_leave(ctx, 0x4F0);
}

/* PSO3_TTcpSocket_Ctor - original 0x800F93A4, 21 instructions.
 * (this = r3). Runs the base constructor 0x800272F4, sets the vtable (0x80435004), initialises the two
 * 0x838-byte ring buffers at +0x2884 and +0x30bc (0x8002A3B0) and copies the id word from r13-0x7fb0 to
 * this+0. Returns this. */
void port_TTcpSocket_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TSocketBase_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, 0x80430000u + 0x5004u);
    guest_call(ctx, PSO3_Object_ResetAndUpdate, self + TCP_BUFFER_2884);
    guest_call(ctx, PSO3_Object_ResetAndUpdate, self + TCP_BUFFER_30BC);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(TCPSOCKET_OBJ_ID)));
    ctx->gpr[3] = self;
}

/* PSO3_TGameProtocol_Update - original 0x800FCC58, 45 instructions (frame 0x20).
 * (this = r3). Per frame: walks the linked list of connections (head = word at +0x14 of the object at
 * r13-0x5538, next at +0xc). For each it prints a debug line (0x8002C5E0), and unless the byte at +0x2b is
 * non-zero it runs 0x800FCB64 and the connection's vtable slot 0x20. When the connection's 16-bit id (+6)
 * equals this+0x1c it runs 0x800C8E6C and 0x800C8F48 on it. Finally this+0x1c = (this+0x1c + 1) & 3. */
void port_TGameProtocol_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 fmt = 0x803F0000u - 0x4D4u;
    u32 c = g_u32(ctx, g_u32(ctx, SMALL_DATA(GAMEPROTO_CONN_LIST)) + CONNLIST_FIRST);
    while (c != 0) {
        guest_call(ctx, PSO3_DebugPrintf_Stripped_8002C5E0, fmt, g_u32(ctx, c), c);
        if ((int8_t)g_u8(ctx, c + CONN_RX_BUSY) == 0) {
            guest_call(ctx, PSO3_TGameProtocol_DispatchRecvBuffer, c);
            const u32 vt = g_u32(ctx, c + OBJ_VTABLE);
            const u32 fn = g_u32(ctx, vt + 0x20);
            guest_call(ctx, fn, c);
        }
        if (g_u16(ctx, c + CONN_ID) == g_u32(ctx, self + GAMEPROTO_SLOT)) {
            guest_call(ctx, PSO3_Net_FlushSendBuf, c);
            guest_call(ctx, PSO3_Object_Clear28b8, c);
        }
        c = g_u32(ctx, c + CONN_NEXT);
    }
    g_w32(ctx, self + GAMEPROTO_SLOT, (g_u32(ctx, self + GAMEPROTO_SLOT) + 1) & 3);
}

/* PSO3_TGameProtocol_Dtor - original 0x800FCD0C, 24 instructions.
 * (this = r3, flags = r4). If this is non-null: sets the vtable (0x80452434), clears the connection list
 * pointer r13-0x5538, runs 0x80134944 (this, 0) and, when the (signed 16-bit) flags are positive, frees
 * the object (0x801344EC). Returns this. */
void port_TGameProtocol_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 flags = (s16)ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, 0x80450000u + 0x2434u);
        g_w32(ctx, SMALL_DATA(GAMEPROTO_CONN_LIST), 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if (flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TGameProtocol_Ctor - original 0x800FCD6C, 28 instructions.
 * (this = r3). Runs 0x80134A60 on this (its second argument is whatever the caller had in r4), sets the
 * vtable (0x80452434), copies the id from r13-0x7a48 to this+0, registers this at r13-0x5534, clears
 * this+0x1c, allocates a 0x1c-byte list head (0x80134514) and, when that worked, initialises it with
 * 0x80134A60 (head, this); the head (or 0) is stored at r13-0x5538. Returns this. */
void port_TGameProtocol_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, ctx->gpr[4]);
    g_w32(ctx, self + OBJ_VTABLE, 0x80450000u + 0x2434u);
    g_w32(ctx, self, g_u32(ctx, SMALL_DATA(GAMEPROTO_OBJ_ID)));
    g_w32(ctx, SMALL_DATA(GAMEPROTO_INSTANCE), self);
    g_w32(ctx, self + GAMEPROTO_SLOT, 0);
    u32 head = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x1C);
    if (head != 0) head = guest_call(ctx, PSO3_TObject_Ctor_80134A60, head, self);
    g_w32(ctx, SMALL_DATA(GAMEPROTO_CONN_LIST), head);
    ctx->gpr[3] = self;
}

/* PSO3_QuestDl_StartVmServer - original 0x8010E2DC, 16 instructions.
 * Starts the quest-download VM server once: if r13-0x5454 (the server) is still null it allocates 0x2A8 bytes
 * (0x80134514) and constructs the server there with 0x8010FB78 (object, r13-0x5074). */
void port_QuestDl_StartVmServer(CPUState* ctx) {
    if (g_u32(ctx, SMALL_DATA(QUESTDL_SERVER)) != 0) return;
    const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x2A8);
    if (obj != 0) guest_call(ctx, PSO3_TQuestVmDownLoadServer_Ctor, obj, g_u32(ctx, SMALL_DATA(QUESTDL_SERVER_ARG)));
}

/* PSO3_TQuestVmDownLoadServer_StateErrorAck - original 0x8010E31C, 26 instructions.
 * (this = r3). If the network object's entry (0x804A2938) answers yes to test 4 or test 2
 * (0x800CA65C), it calls 0x800967BC and sets the server state at this+0x2a0 to 0x15. */
void port_TQuestVmDownLoadServer_StateErrorAck(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 e = G_BATTLE_CARD_TABLE + 0x20;
    if (guest_call(ctx, PSO3_Pad_IsPressed, e, 4) == 0) {
        if (guest_call(ctx, PSO3_Pad_IsPressed, e, 2) == 0) return;
    }
    guest_call(ctx, PSO3_Lobby_ShipListRequestAndShowMenu);
    g_w32(ctx, self + QUESTDL_STATE, 0x15);
}

