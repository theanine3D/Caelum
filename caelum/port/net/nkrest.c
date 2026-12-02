/* nkrest.c - network: the remaining server-command handlers (Net_Cmd*, NetRcv_*), the TProtocol
 * (game-side TCP protocol object) methods, the "V2Crypt" seed/zero helpers and the battle / card-trade
 * packet hooks.
 *
 * Protocol background (pso_ep3_network.md): the wire is {u8 cmd, u8 flag, u16 size} packets over TCP.
 * TProtocol_ReceivePackets reassembles them from the socket ring buffer and hands each complete packet to
 * TProtocol_DispatchServerCmd, which calls one of the command handlers below (a handler gets the
 * packet or its decoded fields in r3..r5). Handlers for lobby/battle-burst commands update the player
 * tables and UI windows; the login/registration handlers drive the login state machine (the
 * TLobby_ResetToState0D states) and send the next login packet.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All
 * callees go through guest_call (ported or not). Host-side effects are listed per function: ones that
 * send network packets, draw a frame, play sounds or write save data cannot be rewound by the fuzzer. */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

/* ---- callees ---- */
static const u32 K_memset                  = SDK_memset;
static const u32 K_memmove                 = SDK_memmove;
static const u32 K_strncpy                 = SDK_strncpy;
static const u32 K_strncmp                 = SDK_strncmp;
static const u32 K_sprintf                 = SDK_sprintf;
static const u32 K_rand                    = SDK_rand;
static const u32 K_cvt_fp2unsigned         = SDK___cvt_fp2unsigned;
static const u32 K_construct_array         = SDK___construct_array;
static const u32 K_Nop2                    = PSO3_Nop2;   /* debug print, does nothing but spill its arguments */
static const u32 K_UIObject_MarkForDelete  = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_Scene_GetCurrentSub     = PSO3_Scene_GetCurrentSub_8011BAB0;
static const u32 K_Scene_IsInBattleStage   = PSO3_Scene_IsInBattleStage_8022CDD4;
static const u32 K_Battle_TeardownAllObjects = PSO3_Battle_TeardownAllObjects;
static const u32 K_AllocAndGetWidgetPos    = PSO3_AllocAndGetWidgetPos;
static const u32 K_TWindowBase_GetEntry_Thunk2 = PSO3_TWindowBase_GetEntry_Thunk2;
static const u32 K_TWindow_UpdateHelper88  = PSO3_TWindow_UpdateHelper88;
static const u32 K_TWindow_SetOwnedStrFromEntry = PSO3_TWindow_SetOwnedStrFromEntry;
static const u32 K_TWindow_ResetLines      = PSO3_TWindow_ResetLines;
static const u32 K_TWindow_AddLine         = PSO3_TWindow_AddLine;
static const u32 K_TWindowMessage_New      = PSO3_TWindowMessage_New;
static const u32 K_TWindowBase_SetPriorityAndReinsert = PSO3_TWindowBase_SetPriorityAndReinsert;
static const u32 K_TWindow_SetXY64         = PSO3_TWindow_SetXY64;
static const u32 K_Window_Close            = PSO3_Window_Close;
static const u32 K_UIObject_ParentToMainCtrl = PSO3_UIObject_ParentToMainCtrl;
static const u32 K_Window_BuildMessageWithLayout = PSO3_Window_BuildMessageWithLayout;
static const u32 K_Window_ApplyPreset_ThunkB = PSO3_Window_ApplyPreset_ThunkB;
static const u32 K_QuestWindow_New_Thunk   = PSO3_QuestWindow_New_Thunk;
static const u32 K_UiLayout_GetWidgetPos   = PSO3_UiLayout_GetWidgetPos;
static const u32 K_Text_GetGroup6_Thunk    = PSO3_Text_GetGroup6_Thunk;
static const u32 K_Text_IsLongString       = PSO3_Text_IsLongString;
static const u32 K_SE_Play_Thunk           = PSO3_SE_Play_Thunk;
static const u32 K_Lobby_ShowMenuWidget_Thunk3 = PSO3_Lobby_ShowMenuWidget_0xcf_Thunk3;
static const u32 K_Lobby_ShowMenuWidget_Thunk4 = PSO3_Lobby_ShowMenuWidget_0xcf_Thunk4;
static const u32 K_Lobby_BuildMessageAndRefresh = PSO3_Lobby_BuildMessageAndRefresh;
static const u32 K_TLobby_ResetToState0D   = PSO3_TLobby_ResetToState0D;
static const u32 K_TLobby_ShowEnterBanner  = PSO3_TLobby_ShowEnterBanner;
static const u32 K_ShortCut_GetEntry_Thunk4 = PSO3_ShortCut_GetEntry_Thunk4;
static const u32 K_ObjLayers_UpdateAll     = PSO3_ObjLayers_UpdateAll;
static const u32 K_ObjList_PreUpdate_Stub  = PSO3_ObjList_PreUpdate_Stub_80133498;
static const u32 K_ObjLayer5070_UpdateLocked = PSO3_ObjLayer5070_UpdateLocked;
static const u32 K_ObjList_Draw            = PSO3_ObjList_Draw_80133834;
static const u32 K_ObjList_Present         = PSO3_ObjList_Present_80133440;
static const u32 K_Flags4_Toggle8_Thunk    = PSO3_Flags4_Toggle8_Thunk;
static const u32 K_Frame_End               = PSO3_Frame_End_800FC81C;
static const u32 K_TObjPlayer_GetBySlot    = PSO3_TObjPlayer_GetBySlot_800D7910;
static const u32 K_TObjPlayer_Create       = PSO3_TObjPlayer_Create;
static const u32 K_TObjPlayer_BuildLobbyRec = PSO3_TObjPlayer_BuildLobbyRec;
static const u32 K_TObjPlayer_Get3DCAndDist = PSO3_TObjPlayer_Get3DCAndDist;
static const u32 K_LobbyRec_Copy           = PSO3_LobbyRec_Copy;
static const u32 K_LobbyRec_Free           = PSO3_SysFree_Thunk11;   /* PSO3_SysFree_Thunk11(rec, flags) */
static const u32 K_LobbyPlayerRec_ConstructFromPlayer = PSO3_LobbyPlayerRec_ConstructFromPlayer;
static const u32 K_LobbyPlayerRec_ByteSwap = PSO3_LobbyPlayerRec_ByteSwap;
static const u32 K_PlayerRoster_CopyEntry  = PSO3_PlayerRoster_CopyEntry;
static const u32 K_PlayerRoster_CopyEntry_Tail = PSO3_PlayerRoster_CopyEntry_Tail;
static const u32 K_Stub_Nop_EO             = PSO3_Stub_Nop_EO;
static const u32 K_Rec8_Copy               = PSO3_Rec8_Copy;
static const u32 K_Str_CopyN4              = PSO3_Str_CopyN4;
static const u32 K_Str_CopyN10             = PSO3_Str_CopyN10;
static const u32 K_PlayerBattleCtx_Create  = PSO3_PlayerBattleCtx_Create;
static const u32 K_PlayerBattleCtx_FillFromIdentity = PSO3_PlayerBattleCtx_FillFromIdentity;
static const u32 K_PlayerBattleCtx_Destroy = PSO3_PlayerBattleCtx_Destroy;
static const u32 K_Struct_InitStatus       = PSO3_Struct_InitStatus;
static const u32 K_AreaRef_SetArea         = PSO3_AreaRef_SetArea;
static const u32 K_CardBattle_SetActive    = PSO3_CardBattle_SetActive;
static const u32 K_Object_TrySetGlobal     = PSO3_Object_TrySetGlobal;
static const u32 K_Packet_Init_Thunk13_Thunk = PSO3_Packet_Init_Thunk13_Thunk;
static const u32 K_GetGlobalByte6CC8_ThunkK = PSO3_GetGlobalByte6CC8_ThunkK;
static const u32 K_GetGlobalByte6CC8ViaThunk = PSO3_GetGlobalByte6CC8ViaThunk;
static const u32 K_Net_SendPacketTraced_Thunk4 = PSO3_Net_SendPacketTraced_Thunk4;
static const u32 K_Net_PrepareAndSend      = PSO3_Net_PrepareAndSend;
static const u32 K_Net_SendToPlayerOrLoopbackWithSwap = PSO3_Net_SendToPlayerOrLoopbackWithSwap;
static const u32 K_Net_SendViaDispatch_Thunk13 = PSO3_Net_SendViaDispatch_Thunk13;
static const u32 K_Record_InitKind72       = PSO3_Record_InitKind72;
static const u32 K_Net_Send                = PSO3_Net_Send;
static const u32 K_GetCurrentIdentity      = PSO3_GetCurrentIdentity_8011B56C;
static const u32 K_Battle_SetPlayerName    = PSO3_Battle_SetPlayerName;
static const u32 K_Battle_SendLocalRating  = PSO3_Battle_SendLocalRating;
static const u32 K_Net_NotifyRecordReceived = PSO3_Net_NotifyRecordReceived;
static const u32 K_GetGlobal5DA4           = PSO3_GetGlobal5DA4_8001E1CC;
static const u32 K_MemCard_SaveCharacter   = PSO3_MemCard_SaveCharacter;
static const u32 K_CharSave_ClearHandsAndStats = PSO3_CharSave_ClearHandsAndStats;
static const u32 K_Global_Return0H         = PSO3_Global_Return0H;
static const u32 K_Object_IncGlobalCount   = PSO3_Object_IncGlobalCount;
static const u32 K_Global_Get4OrNull       = PSO3_Global_Get4OrNull;
static const u32 K_Net_IsConnectionConfigured = PSO3_Net_IsConnectionConfigured;
static const u32 K_TAdEnterBaseGC_SaveLoginFields = PSO3_TAdEnterBaseGC_SaveLoginFields;
static const u32 K_Net_Snd96_CharSaveInfo  = PSO3_Net_Snd96_CharSaveInfo;
static const u32 K_Net_SndB1_ServerTimeRequest = PSO3_Net_SndB1_ServerTimeRequest;
static const u32 K_Net_Snd9E_LoginWithName = PSO3_Net_Snd9E_LoginWithName;
static const u32 K_Net_Snd9C_Register      = PSO3_Net_Snd9C_Register;
static const u32 K_Net_Snd04_LoginShort    = PSO3_Net_Snd04_LoginShort;
static const u32 K_Net_Snd03_LoginLegacy   = PSO3_Net_Snd03_LoginLegacy;

/* ---- globals (r13-relative) ---- */
enum {
    G_MENU_STATE      = -0x5998,   /* s32 lobby/menu state number (0x0F = in the lobby, 0x10 = in a room) */
    G_MY_SLOT         = -0x5bb8,   /* s32 this player's slot */
    G_OTHER_SLOT      = -0x5bac,   /* s32 a second slot value several commands store (the "event" player) */
    G_CMD_ARG_5994    = -0x5994,   /* s32 a third value several commands store */
    G_NET_HANDLE      = -0x59b0,   /* the session object (TProtocol, 0xDD38 bytes) used by the Snd* senders */
    G_GAME_READY      = -0x55f0,   /* u16: 1 once the game-ready command arrived */
    G_WINDOW_5950     = -0x5950,   /* the current message window, or 0 */
    G_UI_LIST_WIN     = -0x5958,   /* the current list window (ship / block / team list), or 0 */
    G_UI_SESSION_WIN  = -0x5918,   /* the session window Cmd "close session UI" deletes */
    G_PLAYER_OBJ_LIST = -0x5538,   /* the list of lobby player objects (head pointer is at +0x14) */
    G_LAYERS_BUSY     = -0x51cc,   /* s32: 0 when ObjLayers may be refreshed */
    G_DEAD_FLAG       = -0x43e4,   /* u8[4] per-side "present" flags (cleared by GameStart) */
    G_SIDE_FLAGS      = -0x4400    /* u8[] per-slot byte sent with the lobby "ready" packet */
};

/* guest tables */
#define PLAYER_NAMES    LISADDI(-0x7fb6, -0xd78)         /* 12 slots x 16 bytes: the names of the players in the room */
#define EMPTY_STRING    (GUEST_R2 + (u32)(s32)(-0x6e70)) /* "" */
#define TEAM_NAME_BUF   LISADDI(-0x7fb6, -0xd8c)         /* 0x11-byte name of the selected ship/team */
#define BLOCK_NAME_BUF  LISADDI(-0x7fb6, -0xdb4)         /* 0x11-byte name of the selected block */
#define SIDE_RECS       LISADDI(-0x7fb2, 0x2d6c)         /* 4 side records of 0x48C bytes; the halfword at +0 is the player id (0xFFFF = none) */
#define ROSTER_B        LISADDI(-0x7fb2, 0x1c7c)         /* roster entries of 0x43C bytes, indexed by slot */
#define ROSTER_A        LISADDI(-0x7fb6, -0x4e00 + 0xc)  /* roster entries of 0x43C bytes, indexed by slot (second copy) */
#define LOBBY_BASE      LISADDI(-0x7fb6, -0x4e00)        /* base of the lobby tables used by the burst-overwrite command */
#define LOBBY_SLOTREC   (LOBBY_BASE + 0x4158u)           /* 32-byte per-slot records: +0 the lobby rec head, +8 id, +0xC slot, +0x10 name */
#define LOBBY_PRESENT   (LOBBY_BASE + 0x4148u)           /* u32 per slot: 1 = roster entry present */
#define LOBBY_MSGBUF    (LOBBY_BASE + 0x42D8u)           /* sprintf buffer for the "player joined" message */
#define OBJ_LAYERS      LISADDI(-0x7fb5, -0x5d6c)        /* the UI object layer list refreshed after a roster change */

enum { PLAYER_NAME_LEN = 16, SIDE_REC_SIZE = 0x48C, ROSTER_ENTRY_SIZE = 0x43C };
enum { SLOTREC_SIZE = 0x20 };
/* fields of a LOBBY_SLOTREC entry (see above), and of a SIDE_RECS entry */
enum { SLOTREC_ID = 0x8, SLOTREC_SLOT = 0xC, SLOTREC_NAME = 0x10, SIDEREC_EXTRA = 0xC8,
       NET_OWN_ID_RECORD = 0x3900 /* session object: our 8-byte id record (TP_KEY below) */ };

/* Object header: every game object has its vtable pointer at +0x18; the vtable slots used here. */
enum {
    OBJ_VTABLE            = 0x18,   /* -> vtable */
    VT_DELETING_DTOR      = 0x08,   /* (obj, 1): destroy and free */
    VT_ACTIVATE           = 0x20    /* (obj): TObjPlayer "activate" */
};
/* TObjPlayer field */
enum { TOBJPLAYER_LOBBYREC_HEAD = 0xDAC };   /* 8-byte head of the LobbyRec the player was created from */

/* LobbyRec: the lobby player record a "player join" packet carries (see Cmd_BurstPlayerJoin) */
enum {
    LOBBYREC_ID       = 0x04,   /* u32 identity id */
    LOBBYREC_SLOT     = 0x0C,   /* u32 player slot */
    LOBBYREC_NAME     = 0x10,   /* char[16] player name */
    LOBBYREC_IDENTITY = 0x20    /* the identity record (the character data) */
};
enum { IDENT_NAME = 0x370 };    /* the character name inside an identity record */

/* menu states (G_MENU_STATE) */
enum { MENU_IN_LOBBY = 0x0F, MENU_IN_ROOM = 0x10 };

/* per-player list node (PlayerObjList): next / slot / debug tag */
enum { PLNODE_SLOT = 0x06, PLNODE_NEXT = 0x0C, PLNODE_TAG = 0x1C, PLOBJLIST_HEAD = 0x14 };

/* the player object (TObjPlayer) has its vtable at +0x18; slot +8 is the deleting destructor (obj, 1),
 * slot +0x20 is "activate" */
static void obj_delete(CPUState* ctx, u32 obj)
{
    guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_DELETING_DTOR), obj, 1u);
}

/* PlayerObjList walk: the lobby keeps a singly linked list of per-player records (head at
 * *(G_PLAYER_OBJ_LIST)+0x14, next at +0xC, slot id u16 at +6, a 4-byte tag at +0x1C..+0x1F). Finds the
 * record for `slot`; the original prints its tag (debug no-op) and deletes it. Returns 0 if not found. */
static u32 lobby_list_find(CPUState* ctx, u32 slot)
{
    u32 node = g_u32(ctx, g_u32(ctx, SMALL_DATA(G_PLAYER_OBJ_LIST)) + PLOBJLIST_HEAD);
    while (node != 0) {
        if (g_u16(ctx, node + PLNODE_SLOT) == slot) return node;
        node = g_u32(ctx, node + PLNODE_NEXT);
    }
    return 0;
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
 * 0x80093944  PSO3_Net_Cmd_BurstPlayerJoin  (77 instructions)
 * Lobby command "burst player join": a player is already in the room and its record arrives.
 * r3 = packet (a lobby player record), r4 = value stored in G_OTHER_SLOT.
 * Packet (copied to a local LobbyRec by LobbyRec_Copy):
 *   +0x04 u32 identity id      +0x0C u32 player slot      +0x10 char[16] player name
 *   +0x20     identity record (the character data, name at +0x370)
 * If the record is for our own slot nothing else happens. Otherwise any existing object of that
 * slot is deleted, the battle context of the slot is created and filled from the identity, the
 * name is stored into the player-name table, and a new TObjPlayer is created and activated.
 * Frame 0x450 (the local copy of the record lives at sp+8).
 * ===================================================================================== */
enum { BPJ_FRAME = 0x450 };

void port_Net_Cmd_BurstPlayerJoin(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    const u32 arg2 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, BPJ_FRAME);
    const u32 rec = sp + 8;

    /* decode the packet into a local LobbyRec */
    guest_call(ctx, K_LobbyRec_Copy, rec, pkt);
    const u32 slot = g_u32(ctx, rec + LOBBYREC_SLOT);
    g_w32(ctx, SMALL_DATA(G_OTHER_SLOT), arg2);

    /* our own record: nothing to build, just free the copy */
    if ((s32)slot == (s32)g_u32(ctx, SMALL_DATA(G_MY_SLOT))) {
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4f18), slot);
        guest_call(ctx, K_LobbyRec_Free, rec, 0xFFFFFFFFu);
    } else {
        /* another player's record: replace any old object of that slot */
        u32 old = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
        if (old != 0) {
            obj_delete(ctx, old);
            guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4fe8), slot);
        }
        /* battle context of the slot, filled from the identity; then the name table entry */
        u32 bctx = guest_call(ctx, K_PlayerBattleCtx_Create, slot);
        if (bctx != 0)
            guest_call(ctx, K_PlayerBattleCtx_FillFromIdentity, bctx, rec + LOBBYREC_IDENTITY, g_u32(ctx, rec + LOBBYREC_ID));
        guest_call(ctx, K_strncpy, PLAYER_NAMES + (slot << 4), rec + LOBBYREC_NAME, PLAYER_NAME_LEN);
        u32 obj = guest_call(ctx, K_TObjPlayer_Create, slot, 4u, rec + LOBBYREC_IDENTITY);
        guest_call(ctx, K_Rec8_Copy, obj + TOBJPLAYER_LOBBYREC_HEAD, rec);
        guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_ACTIVATE), obj);   /* virtual: activate the player object */
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4fd4), slot);
        guest_call(ctx, K_LobbyRec_Free, rec, 0xFFFFFFFFu);
    }
    port_frame_leave(ctx, BPJ_FRAME);
}

/* =====================================================================================
 * 0x80093EA4  PSO3_Net_Cmd_PlayerExitKick  (90 instructions)
 * Lobby command: a player left (or was kicked). r3 = slot (s16 for the packet helper),
 * r4 -> G_OTHER_SLOT, r5 -> G_CMD_ARG_5994.
 * Marks the side record of the slot empty (halfword 0xFFFF) and clears its present flag, and
 * outside battle stages deletes the player object and clears the name. Always destroys the slot's
 * battle context, flags the game ready if we are in the lobby, closes the pending message window
 * and refreshes the object layers.
 * ===================================================================================== */
void port_Net_Cmd_PlayerExitKick(CPUState* ctx)
{
    const u32 slot = ctx->gpr[3];
    g_w32(ctx, SMALL_DATA(G_OTHER_SLOT), ctx->gpr[4]);
    g_w32(ctx, SMALL_DATA(G_CMD_ARG_5994), ctx->gpr[5]);

    /* mark the slot's side record empty and its present flag clear */
    guest_call(ctx, K_Packet_Init_Thunk13_Thunk, (u32)(s32)(s16)slot);
    g_w16(ctx, SIDE_RECS + slot * SIDE_REC_SIZE, 0xFFFFu);
    g_w8(ctx, SMALL_DATA(G_DEAD_FLAG) + slot, 0);

    /* outside battle stages: delete the player object (and its list node) and clear the name */
    if (guest_call(ctx, K_Scene_IsInBattleStage) == 0) {
        u32 pobj = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
        if (pobj != 0) {
            u32 rec = lobby_list_find(ctx, slot);
            if (rec != 0) {
                guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4ef4),
                           g_u8(ctx, rec + PLNODE_TAG), g_u8(ctx, rec + PLNODE_TAG + 1), g_u8(ctx, rec + PLNODE_TAG + 2), g_u8(ctx, rec + PLNODE_TAG + 3));
                obj_delete(ctx, rec);
            }
            obj_delete(ctx, pobj);
        }
        guest_call(ctx, K_strncpy, PLAYER_NAMES + (slot << 4), EMPTY_STRING, PLAYER_NAME_LEN);
    }
    guest_call(ctx, K_PlayerBattleCtx_Destroy, slot);

    /* in the lobby: flag the game ready; close any pending message window; refresh the object layers */
    if ((s32)g_u32(ctx, SMALL_DATA(G_MENU_STATE)) == MENU_IN_LOBBY)
        g_w16(ctx, SMALL_DATA(G_GAME_READY), 1);

    u32 win = g_u32(ctx, SMALL_DATA(G_WINDOW_5950));
    if (win != 0) {
        guest_call(ctx, K_Window_Close, win);
        g_w32(ctx, SMALL_DATA(G_WINDOW_5950), 0);
    }
    if ((s32)g_u32(ctx, SMALL_DATA(G_LAYERS_BUSY)) == 0)
        guest_call(ctx, K_ObjLayers_UpdateAll, OBJ_LAYERS);
}

/* =====================================================================================
 * 0x8009404C  PSO3_Net_Cmd_BurstOverwritePlayer  (269 instructions)
 * Lobby command: a player joins an already running lobby / room (state 0x0F or 0x10 only),
 * overwriting that slot. r3 = packet (a LobbyRec, layout as in Cmd_BurstPlayerJoin), r4 -> G_OTHER_SLOT,
 * r5 -> G_CMD_ARG_5994. Does nothing in any other menu state, or if the record is for our own slot.
 * Otherwise: creates the slot's battle context, stores the record into the slot tables, builds the
 * "player joined" message and shows it, runs three redraw frames (host effect: draws), recreates
 * the player object, and - if we are the "event" player - answers with a ready packet and the local
 * rating, then sends a type-0x72 record.
 * Frame 0x480: the local LobbyRec copy is at sp+0x2C (slot at sp+0x38, name at sp+0x3C, identity at
 * sp+0x4C), the answer packets are built at sp+0x18 / sp+0xC / sp+8.
 * ===================================================================================== */
enum { BOP_FRAME = 0x480 };
/* stack slots of the frame (the local LobbyRec copy sits at sp + 0x2C, so these are LOBBYREC_* + 0x2C) */
enum {
    STK_ANSWER_A      = 0x08,   /* 8-byte type-0x72 record sent at the end */
    STK_ANSWER_B      = 0x0C,   /* ready packet (side flag byte at +8 of it) */
    STK_ANSWER_B_FLAG = 0x14,
    STK_ANSWER_C      = 0x18,   /* second answer packet (record copy at +8, our slot byte at +0x10) */
    STK_ANSWER_C_REC  = 0x20,
    STK_ANSWER_C_SLOT = 0x28,
    STK_REC           = 0x2C,   /* the local LobbyRec */
    STK_REC_ID        = STK_REC + 4,
    STK_REC_ID2       = STK_REC + 8,
    STK_REC_SLOT      = STK_REC + 0xC,
    STK_REC_NAME      = STK_REC + 0x10,
    STK_REC_IDENTITY  = STK_REC + 0x20,
    STK_REC_SIDEEXTRA = 0x3BC   /* 0x50 bytes copied into the side record (+0xC8) */
};

void port_Net_Cmd_BurstOverwritePlayer_nkrest(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    const u32 other = ctx->gpr[4];
    const u32 arg5 = ctx->gpr[5];
    const u32 state = g_u32(ctx, SMALL_DATA(G_MENU_STATE));
    if (state != MENU_IN_LOBBY && state != MENU_IN_ROOM) return;

    const u32 sp = port_frame_enter(ctx, BOP_FRAME);
    const u32 rec = sp + STK_REC;
    guest_call(ctx, K_LobbyRec_Copy, rec, pkt);
    const u32 slot = g_u32(ctx, sp + STK_REC_SLOT);

    if ((s32)slot == (s32)g_u32(ctx, SMALL_DATA(G_MY_SLOT))) {
        guest_call(ctx, K_LobbyRec_Free, rec, 0xFFFFFFFFu);
        port_frame_leave(ctx, BOP_FRAME);
        return;
    }

    u32 bctx = guest_call(ctx, K_PlayerBattleCtx_Create, slot);
    if (bctx != 0)
        guest_call(ctx, K_PlayerBattleCtx_FillFromIdentity, bctx, sp + STK_REC_IDENTITY, g_u32(ctx, sp + STK_REC_ID));

    /* store the record head, id and slot, and the name, into the per-slot record */
    const u32 srec = LOBBY_SLOTREC + slot * SLOTREC_SIZE;
    guest_call(ctx, PSO3_Copy8Bytes /* Copy8Bytes */, srec, rec);
    g_w32(ctx, srec + SLOTREC_ID, g_u32(ctx, sp + STK_REC_ID2));
    g_w32(ctx, srec + SLOTREC_SLOT, slot);
    guest_call(ctx, K_strncpy, srec + SLOTREC_NAME, sp + STK_REC_NAME, PLAYER_NAME_LEN);

    /* show "<name> joined" */
    g_w32(ctx, SMALL_DATA(G_CMD_ARG_5994), arg5);
    u32 fmt = guest_call(ctx, K_Text_GetGroup6_Thunk, 0x10u);
    guest_call(ctx, K_sprintf, LOBBY_MSGBUF, fmt, sp + STK_REC_NAME);
    guest_call(ctx, K_Window_BuildMessageWithLayout, LOBBY_MSGBUF);
    guest_call(ctx, K_TWindow_ResetLines, g_u32(ctx, SMALL_DATA(G_WINDOW_5950)));
    guest_call(ctx, K_UIObject_ParentToMainCtrl, g_u32(ctx, SMALL_DATA(G_WINDOW_5950)));
    for (int frame = 0; frame < 3; frame++) {                           /* three redraw frames (host effect: draws) */
        guest_call(ctx, K_ObjList_PreUpdate_Stub, OBJ_LAYERS);
        guest_call(ctx, K_ObjLayer5070_UpdateLocked, OBJ_LAYERS);
        guest_call(ctx, K_ObjList_Draw, OBJ_LAYERS);
        guest_call(ctx, K_ObjList_Present, OBJ_LAYERS);
        guest_call(ctx, K_Frame_End);
    }
    guest_call(ctx, K_Flags4_Toggle8_Thunk, OBJ_LAYERS);

    g_w32(ctx, SMALL_DATA(G_OTHER_SLOT), other);

    /* delete the old object of the slot */
    u32 old = guest_call(ctx, K_TObjPlayer_GetBySlot, slot);
    if (old != 0) {
        u32 node = lobby_list_find(ctx, slot);
        if (node != 0) {
            guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4edc), slot,
                       g_u8(ctx, node + PLNODE_TAG), g_u8(ctx, node + PLNODE_TAG + 1), g_u8(ctx, node + PLNODE_TAG + 2), g_u8(ctx, node + PLNODE_TAG + 3));
            obj_delete(ctx, node);
        }
        obj_delete(ctx, old);
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4fe8), slot);
    }

    /* if we are the event player: tell the server the slot is handled (host effect: sends packets) */
    if ((s32)g_u32(ctx, SMALL_DATA(G_MY_SLOT)) == (s32)g_u32(ctx, SMALL_DATA(G_OTHER_SLOT)))
        guest_call(ctx, K_Net_SendToPlayerOrLoopbackWithSwap, slot);
    /* answer packets: slot-handled packet, then the ready packet with our side flag */
    guest_call(ctx, K_Str_CopyN4, rec, (u32)(s32)(s16)slot);
    guest_call(ctx, K_GetGlobalByte6CC8_ThunkK, sp + STK_ANSWER_C);
    guest_call(ctx, K_Rec8_Copy, sp + STK_ANSWER_C_REC, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)) + NET_OWN_ID_RECORD);
    g_w8(ctx, sp + STK_ANSWER_C_SLOT, g_u32(ctx, SMALL_DATA(G_MY_SLOT)));
    guest_call(ctx, K_Net_SendPacketTraced_Thunk4, sp + STK_ANSWER_C);

    u32 ident = guest_call(ctx, K_GetCurrentIdentity, 0xFFFFu);
    if (ident != 0)
        guest_call(ctx, K_Battle_SetPlayerName, ident + IDENT_NAME, (u32)(s32)(s16)g_u32(ctx, SMALL_DATA(G_MY_SLOT)));

    guest_call(ctx, K_GetGlobalByte6CC8ViaThunk, sp + STK_ANSWER_B);
    g_w8(ctx, sp + STK_ANSWER_B_FLAG, g_u8(ctx, SMALL_DATA(G_SIDE_FLAGS) + g_u32(ctx, SMALL_DATA(G_MY_SLOT))));
    guest_call(ctx, K_Net_PrepareAndSend, sp + STK_ANSWER_B);
    guest_call(ctx, K_Battle_SendLocalRating);

    /* rebuild the roster entry / player object of the slot */
    if (guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, SMALL_DATA(G_MY_SLOT))) != 0) {
        /* our own player object exists: create the other slot's object and fill its side record */
        guest_call(ctx, K_LobbyPlayerRec_ConstructFromPlayer, slot);
        if (guest_call(ctx, K_TObjPlayer_GetBySlot, slot) == 0) {
            u32 obj = guest_call(ctx, K_TObjPlayer_Create, slot, 4u, sp + STK_REC_IDENTITY);
            guest_call(ctx, K_Rec8_Copy, obj + TOBJPLAYER_LOBBYREC_HEAD, rec);
            guest_call(ctx, g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_ACTIVATE), obj);   /* virtual: activate */
            guest_call(ctx, K_Stub_Nop_EO, slot);
            guest_call(ctx, K_PlayerRoster_CopyEntry, ROSTER_B + slot * ROSTER_ENTRY_SIZE, rec);
            g_w8(ctx, SMALL_DATA(G_DEAD_FLAG) + slot, 1);
            const u32 side = SIDE_RECS + slot * SIDE_REC_SIZE;
            guest_call(ctx, K_TObjPlayer_BuildLobbyRec, obj, side);
            guest_call(ctx, K_LobbyPlayerRec_ByteSwap, side);
            guest_call(ctx, K_memmove, side + SIDEREC_EXTRA, sp + STK_REC_SIDEEXTRA, 0x50u);
            guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4fd4), slot);
        }
    } else {
        /* no own object yet: only mark the roster entry present and copy it */
        g_w32(ctx, LOBBY_PRESENT + slot * 4, 1);
        guest_call(ctx, K_PlayerRoster_CopyEntry, ROSTER_A + slot * ROSTER_ENTRY_SIZE, rec);
    }

    if ((s32)g_u32(ctx, SMALL_DATA(G_MY_SLOT)) == (s32)g_u32(ctx, SMALL_DATA(G_OTHER_SLOT))) {
        guest_call(ctx, K_Record_InitKind72, sp + STK_ANSWER_A);
        guest_call(ctx, K_Net_SendViaDispatch_Thunk13, sp + STK_ANSWER_A);
    }
    guest_call(ctx, K_LobbyRec_Free, rec, 0xFFFFFFFFu);
    port_frame_leave(ctx, BOP_FRAME);
}

/* =====================================================================================
 * 0x80094C34  PSO3_Net_Cmd_GameStart  (158 instructions)
 * Command "game start" (the battle / game setup block arrives). r3 = packet:
 *   +0x084 0x80 bytes of setup data copied to the setup block
 *   +0x104 s8 our slot   +0x105 s8 other slot   +0x106 s8 arg   +0x107 s8   +0x108 s8
 *   +0x109 s8   +0x10A s8   +0x10C u32 session value   +0x110 u8 (2 = special mode)
 *   +0x084 + i*0x20 (i<4)  per-side header: +8 u32 non-zero = side present
 *   +0x114 + i*0x41C        per-side identity record
 * Resets the side flags, tears down the old UI objects, stores the slot/mode globals, deletes all
 * player objects, and rebuilds the four side battle contexts from the packet.
 * Frame 0x30 (an 8-byte local cleared at sp+8).
 * ===================================================================================== */
enum { GS_FRAME = 0x30 };
/* packet offsets (see the doc comment above) */
enum {
    GSPKT_SETUP      = 0x084,
    GSPKT_SIDE_HDR   = 0x084,   /* per-side header (0x20 bytes each): +4 / +8 -> player present, see below */
    GSPKT_MY_SLOT    = 0x104,
    GSPKT_OTHER_SLOT = 0x105,
    GSPKT_ARG        = 0x106,
    GSPKT_BYTE_107   = 0x107,
    GSPKT_BYTE_108   = 0x108,
    GSPKT_BYTE_109   = 0x109,
    GSPKT_BYTE_10A   = 0x10A,
    GSPKT_SESSION    = 0x10C,
    GSPKT_MODE       = 0x110,   /* u8: 2 = special mode */
    GSPKT_IDENTITIES = 0x114,
    GSPKT_IDENT_SIZE = 0x41C,
    GSPKT_SIDE_HDR_SIZE = 0x20,
    GS_STATUS_REC_SIZE  = 0x14,
    /* header fields addressed from pkt + i * 0x20 (they include the header base 0x84) */
    GS_HDR_NAME_ABS     = GSPKT_SIDE_HDR,       /* string given to Str_CopyN10 */
    GS_HDR_ID_ABS       = GSPKT_SIDE_HDR + 4,   /* id passed on to the identity fill */
    GS_HDR_PRESENT_ABS  = GSPKT_SIDE_HDR + 8    /* u32 non-zero = side present */
};
#define GS_SETUP_BLOCK  LISADDI(-0x7fb6, -0xca8)    /* 0x80-byte block */
#define GS_ZERO_WORDS   LISADDI(-0x7fb6, -0xcb8)    /* 4 words cleared */
#define GS_STATUS_TAB   LISADDI(-0x7fb3, 0x71a0)    /* 4 records of 0x14 bytes */
#define GS_OBJ_79B0     LISADDI(-0x7fb7, 0x7980)    /* an object whose +4 word is set to a packet byte */

void port_Net_Cmd_GameStart(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, GS_FRAME);

    /* the 8-byte local record cleared by PSO3_Struct_Clear8Bytes3(sp + 8), inlined */
    g_w8(ctx, sp + 8, 0);
    g_w8(ctx, sp + 9, 0);
    g_w16(ctx, sp + 0xA, 0);
    g_w32(ctx, sp + 0xC, 0);

    /* copy the setup block; reset the per-side flags and records; tear down the old battle objects */
    guest_call(ctx, K_memmove, GS_SETUP_BLOCK, pkt + GSPKT_SETUP, 0x80u);
    for (u32 i = 0; i < 4; i++) {
        g_w8(ctx, SMALL_DATA(G_DEAD_FLAG) + i, 0);
        g_w16(ctx, SIDE_RECS + i * SIDE_REC_SIZE, 0xFFFFu);
    }
    guest_call(ctx, K_Battle_TeardownAllObjects);

    /* store the slot / mode globals from the packet */
    g_w32(ctx, SMALL_DATA(G_MENU_STATE), MENU_IN_LOBBY);
    guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4e5c), (u32)g_s8(ctx, pkt + GSPKT_MY_SLOT));
    g_w32(ctx, SMALL_DATA(G_MY_SLOT), (u32)g_s8(ctx, pkt + GSPKT_MY_SLOT));
    g_w32(ctx, SMALL_DATA(G_OTHER_SLOT), (u32)g_s8(ctx, pkt + GSPKT_OTHER_SLOT));
    g_w32(ctx, SMALL_DATA(G_CMD_ARG_5994), (u32)g_s8(ctx, pkt + GSPKT_ARG));
    g_w32(ctx, G_MULTI_RESTORE_FLAG, (u32)g_s8(ctx, pkt + GSPKT_BYTE_108));            /* PSO3_Global_Set55c4 */
    g_w32(ctx, G_NPC_DIFFICULTY, (u32)g_s8(ctx, pkt + GSPKT_BYTE_107));
    g_w32(ctx, SMALL_DATA(-0x598c), (u32)g_s8(ctx, pkt + GSPKT_BYTE_109));
    g_w32(ctx, G_GAME_SESSION_SEED, g_u32(ctx, pkt + GSPKT_SESSION));                /* PSO3_Global_Set5c38 */
    g_w32(ctx, GS_OBJ_79B0 + 4, (u32)g_s8(ctx, pkt + GSPKT_BYTE_10A));        /* PSO3_Object_Set4I */
    if (g_u8(ctx, pkt + GSPKT_MODE) == 2)
        guest_call(ctx, K_Object_TrySetGlobal, 1u);
    else
        guest_call(ctx, K_Object_TrySetGlobal, 0u);
    g_w32(ctx, G_RNG_SEED_8057CC90, g_u32(ctx, pkt + GSPKT_SESSION));                /* PSO3_Global_Set5290 */

    for (u32 s = 0; s < 12; s++) {                                   /* delete the player objects of all 12 slots */
        u32 obj = guest_call(ctx, K_TObjPlayer_GetBySlot, s);
        if (obj != 0) {
            obj_delete(ctx, obj);
            guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4fe8), s);
        }
    }
    for (u32 i = 0; i < 4; i++) g_w32(ctx, GS_ZERO_WORDS + i * 4, 0);
    g_w32(ctx, G_SD_AREA_FLAGS_SRC, 0);                                      /* PSO3_Global_Clear5678 */
    for (u32 s = 0; s < 12; s++)
        guest_call(ctx, K_PlayerBattleCtx_Destroy, s);

    /* rebuild the four sides: a side whose header says present gets a battle context from its identity */
    for (u32 i = 0; i < 4; i++) {
        guest_call(ctx, K_Struct_InitStatus, GS_STATUS_TAB + i * GS_STATUS_REC_SIZE);
        const u32 hdr = pkt + i * GSPKT_SIDE_HDR_SIZE;
        if (g_u32(ctx, hdr + GS_HDR_PRESENT_ABS) != 0) {
            guest_call(ctx, K_Str_CopyN10, hdr + GS_HDR_NAME_ABS, (u32)(s32)(s16)i);
            u32 bctx = guest_call(ctx, K_PlayerBattleCtx_Create, i);
            if (bctx != 0)
                guest_call(ctx, K_PlayerBattleCtx_FillFromIdentity, bctx, pkt + GSPKT_IDENTITIES + i * GSPKT_IDENT_SIZE, g_u32(ctx, hdr + GS_HDR_ID_ABS));
        } else {
            guest_call(ctx, K_PlayerBattleCtx_Destroy, i);
        }
    }

    g_w32(ctx, SMALL_DATA(-0x599c), 4);
    g_w32(ctx, G_PENDING_RELOAD_FLAG, 0);                                      /* PSO3_PendingReload_ClearC */
    guest_call(ctx, K_AreaRef_SetArea, LISADDI(-0x7fb5, -0x60e0), 0u, 0u);
    guest_call(ctx, K_CardBattle_SetActive);
    g_w32(ctx, G_BATTLE_START_FLAG, 1);                                      /* PSO3_Global_Set5ec8One */
    g_w32(ctx, G_NET_GAME_SESSION_ID, g_u32(ctx, pkt + GSPKT_SESSION));                /* PSO3_Global_Set3b98 */
    g_w32(ctx, G_PLYMOTIONSET_MODE, 2);                                      /* PSO3_PlyMotionSet_SetModeBattle */
    port_frame_leave(ctx, GS_FRAME);
}

/* ---- ship / block / team list commands ---- */
enum {
    G_SBA_INIT = -0x58ec,   /* s8 lazy-init done flag (ShipBlockSelect_Alt) */
    G_SBA_STR  = -0x58f0,   /* title string pointer (ShipBlockSelect_Alt) */
    G_SB_INIT_A = -0x58fc,  /* s8 lazy-init done flags (ShipBlockSelect) */
    G_SB_STR_A  = -0x5900,
    G_SB_INIT_B = -0x58f4,
    G_SB_STR_B  = -0x58f8
};
enum { LISTENTRY_SIZE = 0x1C };
/* list entry fields */
enum { LISTENTRY_BYTE8 = 0x08, LISTENTRY_BYTE9 = 0x09, LISTENTRY_NAME = 0x0A, LISTENTRY_FLAGS = 0x1B };
/* flag bits of LISTENTRY_FLAGS */
enum { LEF_PLAIN_A = 0x02, LEF_PLAIN_B = 0x04, LEF_ICON2 = 0x10, LEF_ICON1 = 0x20, LEF_COLOUR1 = 0x40, LEF_COLOUR2 = 0x80 };
/* packet: the selected name */
enum { LISTPKT_NAME = 0x0A };
/* TWindow field: halfword of flag bits */
enum { TWINDOW_FLAGS74 = 0x74, TWF_200 = 0x200 };

/* =====================================================================================
 * 0x80094EB8  PSO3_Net_Cmd_ShipBlockSelect_Alt  (85 instructions)
 * Server command: the list of ships/blocks to choose from (variant with per-entry colour/icon flags).
 * r3 = number of entries, r4 = entry array (0x1C bytes each), r5 = packet.
 * Entry: +8 u8, +9 u8, +0x0A name string, +0x1B flags: 0x02/0x04 plain flags, 0x10 -> icon 2, 0x20 -> icon 1,
 *        0x40 -> colour 1, 0x80 -> colour 2 (the later test wins).
 * In scene 0x0F the old list window is deleted and a new one built, one line per entry. The packet
 * name (+0x0A, 0x11 bytes) is copied into the selected-name buffer.
 * Frame 0x30: the 9th/10th arguments of the line-add call live at sp+8 / sp+0xC.
 * ===================================================================================== */
enum { SBA_FRAME = 0x30 };

void port_Net_Cmd_ShipBlockSelect_Alt(CPUState* ctx)
{
    const s32 count = (s32)ctx->gpr[3];
    const u32 entries = ctx->gpr[4];
    const u32 pkt = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, SBA_FRAME);

    if ((s32)(s8)g_u8(ctx, SMALL_DATA(G_SBA_INIT)) == 0) {
        g_w8(ctx, SMALL_DATA(G_SBA_INIT), 1);
        g_w32(ctx, SMALL_DATA(G_SBA_STR), LISADDI(-0x7fc1, -0x501c));
    }
    /* in scene 0x0F: replace the list window with a new one, one line per entry */
    ui_delete_global(ctx, G_UI_LIST_WIN);
    if (guest_call(ctx, K_Scene_GetCurrentSub) == MENU_IN_LOBBY) {
        u32 win = guest_call(ctx, K_AllocAndGetWidgetPos, g_u32(ctx, SMALL_DATA(G_SBA_STR)));
        for (s32 i = 0; i < count; i++) {
            const u32 e = entries + (u32)i * LISTENTRY_SIZE;
            const u32 fl = (u32)g_s8(ctx, e + LISTENTRY_FLAGS);
            s32 icon = 0, colour = 0;
            if (fl & LEF_ICON2) icon = 2;
            if (fl & LEF_ICON1) icon = 1;
            if (fl & LEF_COLOUR1) colour = 1;
            if (fl & LEF_COLOUR2) colour = 2;
            g_w32(ctx, sp + 8, (u32)colour);                             /* 9th argument */
            g_w32(ctx, sp + 0xC, (u32)i);                                /* 10th argument */
            guest_call(ctx, K_TWindowBase_GetEntry_Thunk2, win,
                       fl & LEF_PLAIN_A, fl & LEF_PLAIN_B, e + LISTENTRY_NAME,
                       (u32)g_s8(ctx, e + LISTENTRY_BYTE9), 4u,
                       (u32)(s32)(s8)(u8)(g_u8(ctx, e + LISTENTRY_BYTE8) - 0x22u), (u32)(s32)(s8)icon);
        }
        guest_call(ctx, K_TWindow_UpdateHelper88, win);
        g_w16(ctx, win + TWINDOW_FLAGS74, g_u16(ctx, win + TWINDOW_FLAGS74) | TWF_200);         /* PSO3_Object_Set74Bit200B */
        g_w32(ctx, SMALL_DATA(G_UI_LIST_WIN), win);
    }
    /* remember the packet's name as the selected ship/team */
    guest_call(ctx, K_memset, TEAM_NAME_BUF, 0u, 0x11u);
    guest_call(ctx, K_strncpy, TEAM_NAME_BUF, pkt + LISTPKT_NAME, 0x11u);
    port_frame_leave(ctx, SBA_FRAME);
}

/* =====================================================================================
 * 0x800950A8  PSO3_Net_Cmd_ShipBlockSelect  (83 instructions)
 * Server command: the ship / block list. r3 = number of entries, r4 = entry array (0x1C bytes each, name
 * at +0x0A), r5 = packet (selected name at +0x0A). The list window title depends on whether the
 * first entry is the 5-character tag at 0x803EB1DC (strncmp of the entry's name == 0).
 * Builds a new quest-style window with one line per entry, shows the matching lobby menu widget and,
 * if the packet's name does not begin with the tag, stores it as the selected block name.
 * ===================================================================================== */
void port_Net_Cmd_ShipBlockSelect(CPUState* ctx)
{
    const s32 count = (s32)ctx->gpr[3];
    const u32 entries = ctx->gpr[4];
    const u32 pkt = ctx->gpr[5];
    const u32 tag = LISADDI(-0x7fc1, -0x4e24);

    if ((s32)(s8)g_u8(ctx, SMALL_DATA(G_SB_INIT_A)) == 0) {
        g_w8(ctx, SMALL_DATA(G_SB_INIT_A), 1);
        g_w32(ctx, SMALL_DATA(G_SB_STR_A), LISADDI(-0x7fc1, -0x4e40));
    }
    if ((s32)(s8)g_u8(ctx, SMALL_DATA(G_SB_INIT_B)) == 0) {
        g_w8(ctx, SMALL_DATA(G_SB_INIT_B), 1);
        g_w32(ctx, SMALL_DATA(G_SB_STR_B), LISADDI(-0x7fc1, -0x4e34));
    }
    /* pick the title: the block-tag variant when the first entry begins with the 5-char tag */
    const u32 cmp = guest_call(ctx, K_strncmp, entries + LISTENTRY_NAME, tag, 5u);
    const u32 title = (cmp == 0) ? g_u32(ctx, SMALL_DATA(G_SB_STR_B)) : g_u32(ctx, SMALL_DATA(G_SB_STR_A));
    /* replace the list window with a quest-style window, one line per entry */
    ui_delete_global(ctx, G_UI_LIST_WIN);
    g_w32(ctx, SMALL_DATA(G_UI_LIST_WIN), guest_call(ctx, K_QuestWindow_New_Thunk, title));
    for (s32 i = 0; i < count; i++)
        guest_call(ctx, K_TWindow_SetOwnedStrFromEntry, g_u32(ctx, SMALL_DATA(G_UI_LIST_WIN)),
                   entries + (u32)i * LISTENTRY_SIZE + LISTENTRY_NAME, (u32)i);
    guest_call(ctx, K_TWindow_UpdateHelper88, g_u32(ctx, SMALL_DATA(G_UI_LIST_WIN)));
    if (cmp == 0)
        guest_call(ctx, K_Lobby_ShowMenuWidget_Thunk3);
    else
        guest_call(ctx, K_Lobby_ShowMenuWidget_Thunk4);
    /* a name without the tag becomes the selected block name */
    if (guest_call(ctx, K_strncmp, pkt + LISTPKT_NAME, tag, 5u) != 0) {
        guest_call(ctx, K_memset, BLOCK_NAME_BUF, 0u, 0x11u);
        guest_call(ctx, K_strncpy, BLOCK_NAME_BUF, pkt + LISTPKT_NAME, 0x10u);
    }
}

/* =====================================================================================
 * 0x800951F4  PSO3_Net_Cmd2b_RoomMessage  (10 instructions)
 * Command 0x2B: a room / shortcut message. r3 = message packet; looks the entry up for our own slot.
 * ===================================================================================== */
void port_Net_Cmd2b_RoomMessage(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_ShortCut_GetEntry_Thunk4, g_u32(ctx, SMALL_DATA(G_MY_SLOT)), ctx->gpr[3]);
}

/* =====================================================================================
 * 0x80095304  PSO3_Net_Cmd_CharSelectFlow  (33 instructions)
 * Character select result. r3 = non-zero: the character was accepted: save it, then (by the status
 * the helper returns; it always returns 0 in this build) request the server time (0), or show lobby
 * message 0x13 (1) / 0x14 (2). r3 = 0: reset the lobby to state 0x20, clear the character's hands
 * and stats and save the character. Host effect: memory-card save.
 * ===================================================================================== */
void port_Net_Cmd_CharSelectFlow(CPUState* ctx)
{
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, K_MemCard_SaveCharacter);
        s32 st = (s32)guest_call(ctx, K_Global_Return0H);
        if (st == 1)
            guest_call(ctx, K_Lobby_BuildMessageAndRefresh, 0x13u);
        else if (st >= 0 && st < 1)
            guest_call(ctx, K_Net_SndB1_ServerTimeRequest, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)));
        else if (st > 1 && st < 3)
            guest_call(ctx, K_Lobby_BuildMessageAndRefresh, 0x14u);
    } else {
        guest_call(ctx, K_TLobby_ResetToState0D, 0x20u);
        guest_call(ctx, K_CharSave_ClearHandsAndStats);
        guest_call(ctx, K_MemCard_SaveCharacter);
    }
}

/* =====================================================================================
 * 0x80095388  PSO3_Net_Cmd_SyncCameraPos  (17 instructions)
 * Sends the character-save info packet (command 0x96): bumps the global save counter and sends it
 * together with the global record pointer (host effect: sends a packet).
 * ===================================================================================== */
void port_Net_Cmd_SyncCameraPos(CPUState* ctx)
{
    u32 count = guest_call(ctx, K_Object_IncGlobalCount);
    u32 info = guest_call(ctx, K_Global_Get4OrNull);
    guest_call(ctx, K_Net_Snd96_CharSaveInfo, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)), info, count);
}

/* =====================================================================================
 * 0x800953CC  PSO3_Net_Cmd_CloseSessionUI  (9 instructions)
 * Marks the session window (global G_UI_SESSION_WIN) for deletion; the original does not check for 0.
 * ===================================================================================== */
void port_Net_Cmd_CloseSessionUI(CPUState* ctx)
{
    guest_call(ctx, K_UIObject_MarkForDelete, g_u32(ctx, SMALL_DATA(G_UI_SESSION_WIN)));
}

/* =====================================================================================
 * The TProtocol object (the session object at r13-0x59B0, 0xDD38 bytes, derived from TTcpSocket)
 *   +0x000 u32   copy of the global at r13-0x7A60          +0x018 vtable (0x80451FAC)
 *   +0x02A s8    "connection error / close requested"     +0x02B s8 "receive paused"
 *   +0x30BC      the stream cipher context (used when +0x38F4 != 0)
 *   +0x38F4 u32  cipher enabled                            +0x3900 8-byte key record (see Key_Equals)
 *   +0x3908 u16  port        +0x3910 u32 "character data sent / connected"   +0x3914 u32 "join answered"
 *   +0x391C u32  filter mode (1 = only command 0x1D is dispatched)           +0x3934 u32 ctor argument
 *   +0x3988      the local character record (SlotData)     +0x3DA8/+0x44A8/+0x4BA8/+0x4CA4 object arrays
 *   +0x5F16/+0x5F46/+0x5F76 three strings (0x30 bytes) given to the ctor     +0x6008 u32 bytes received
 *   +0x600C u32  length of the packet being received         +0x6010 receive buffer (the packet starts here)
 *   +0xDC10..+0xDD38  application callback slots (zeroed by the ctor)
 * ===================================================================================== */
enum {
    TP_VTABLE = 0x18, TP_VT_CLOSE = 0x1C, TP_VT_POST_RECEIVE = 0x20, TP_VT_SEND = 0x28,
    TP_ERROR = 0x2A, TP_PAUSED = 0x2B, TP_CIPHER_CTX = 0x30BC, TP_CIPHER_ON = 0x38F4, TP_KEY = 0x3900,
    TP_CONNECTED = 0x3910, TP_JOINED = 0x3914, TP_FILTER = 0x391C, TP_CHARREC = 0x3988,
    TP_5FC6 = 0x5FC6, TP_5FD7 = 0x5FD7,   /* two login fields SaveLoginFields reads from the object */
    TP_REC_38F8 = 0x38F8,                  /* 8-byte record: two zero bytes, then 6 bytes copied from a zeroed temp */
    TP_390C = 0x390C, TP_3918 = 0x3918, TP_3920 = 0x3920, TP_3924 = 0x3924, TP_3928 = 0x3928,
    TP_392C = 0x392C, TP_3930 = 0x3930, TP_CTOR_ARG = 0x3934, TP_5E74 = 0x5E74, TP_5FE8 = 0x5FE8,
    TP_RX_COUNT = 0x6008, TP_RX_LEN = 0x600C, TP_RX_BUF = 0x6010, TP_ARRAY_3DA8 = 0x3DA8, TP_ARRAY_44A8 = 0x44A8, TP_ARRAY_4BA8 = 0x4BA8, TP_ARRAY_4CA4 = 0x4CA4, TP_STR1 = 0x5F16, TP_STR2 = 0x5F46, TP_STR3 = 0x5F76, TP_PORT = 0x3908, TP_RX_LEN_FIELD = TP_RX_BUF + 2   /* the u16 length inside the packet header */
};
/* application callback slots, addressed as `this + 0x10000 + signed offset` by the original */
enum {
    TP_CB_JOINGAME = 0x10000 - 0x23C0,   /* called by NetRcv_64 with the join record */
    TP_CB_CMD0E    = 0x10000 - 0x23C8,   /* called by NetRcv_0E with (keys, count, index) */
    TP_CB_D3       = 0x10000 - 0x22D8,   /* called by HandleSubtypeD1D3D4 */
    TP_CB_D4       = 0x10000 - 0x22D4,
    TP_CB_D1       = 0x10000 - 0x22D0
};

/* guest globals (r13-relative) used by the functions below */
#define G_LOGIN_SAVE_PENDING SMALL_DATA(-0x5970)   /* != 0: a character save is pending (send the 0x96 packet after login) */
#define G_LOGIN_FLAG_5968    SMALL_DATA(-0x5968)   /* set to 1 by login status 6 */
#define G_TP_INIT_VALUE      SMALL_DATA(-0x7A60)   /* word copied to TProtocol+0 by the ctor */
#define G_RECORD124_BUF      SMALL_DATA(-0x51E4)   /* receiving buffer of the 0x124-byte record (0 = none) */
#define G_RECORD124_WIN      SMALL_DATA(-0x51D4)   /* the info window showing that record (0 = none) */
#define G_RECORD11D4_BUF     SMALL_DATA(-0x51E8)   /* receiving buffer of the 0x11D4-byte record (0 = none) */
#define G_LEVEL_LOAD_ARG     SMALL_DATA(-0x54A0)   /* the value kept while a level/area load runs */
#define G_LEVEL_LOAD_DONE    G_LEVEL_LOAD_DONE_8057CCF4   /* halfword: 1 = level load finished */
#define G_RNG_SEED           G_RNG_SEED_8057CC90   /* seed of the level loader's random generator */
#define G_RNG_STATE          SMALL_DATA(-0x52C0)   /* the generator state (0xE8 bytes) */
#define G_RNG_HOLDER         SMALL_DATA(-0x52BC)   /* the generator holder (0x14 bytes) */
/* float constants from the constant pool (GUEST_R2 - x) */
#define F32_2P_NEG15_A       (GUEST_R2 + (u32)(s32)(-0x65fc))   /* f32 3.0517578125e-05 = 2^-15 */
#define F32_2P32_A           (GUEST_R2 + (u32)(s32)(-0x6600))   /* f32 4294967296.0 = 2^32 */
#define F32_2P_NEG15_B       (GUEST_R2 + (u32)(s32)(-0x367c))   /* f32 2^-15 */
#define F32_2P32_B           (GUEST_R2 + (u32)(s32)(-0x3680))   /* f32 2^32 */
#define F32_65536_B          (GUEST_R2 + (u32)(s32)(-0x3678))   /* f32 65536.0 */
#define F32_2P_NEG15_C       (GUEST_R2 + (u32)(s32)(-0x2c44))   /* f32 2^-15 */
#define F32_2P32_C           (GUEST_R2 + (u32)(s32)(-0x2c48))   /* f32 2^32 */
#define F32_65536_C          (GUEST_R2 + (u32)(s32)(-0x2c40))   /* f32 65536.0 */
#define F32_640              (GUEST_R2 + (u32)(s32)(-0x3660))   /* f32 640.0: screen width */
#define F32_480              (GUEST_R2 + (u32)(s32)(-0x365c))   /* f32 480.0: screen height */
#define F32_0_5              (GUEST_R2 + (u32)(s32)(-0x3670))   /* f32 0.5 */
#define F32_50000            (GUEST_R2 + (u32)(s32)(-0x65cc))   /* f32 50000.0: window priority */
#define F32_0_75             (GUEST_R2 + (u32)(s32)(-0x65b8))   /* f32 0.75: window x/y position */

/* =====================================================================================
 * 0x8009555C  PSO3_Net_Cmd_LoginStatus  (71 instructions)
 * Login command: r3 = status code from the server (jump table 0x80446A08, 7 entries; > 6 = default).
 *   0 login ok: save the login fields into the title object; if a character-save is pending
 *     (r13-0x5970 != 0) send the char-save-info packet (0x96) and clear the flag
 *   1 -> state 0x0A      2 -> banner 0, state 0x0B      3 -> banner 2, state 0x0D
 *   4 -> banner 0, state 0x0E      5 -> banner 0, state 0x0F
 *   6 -> set r13-0x5968 = 1, banner 2, state 0x50      default -> state 8
 * "state" = TLobby_ResetToState0D(n), "banner" = TLobby_ShowEnterBanner(n). Host effect: may send 0x96.
 * ===================================================================================== */
void port_Net_Cmd_LoginStatus(CPUState* ctx)
{
    const u32 status = ctx->gpr[3];
    switch (status > 6 ? 7u : status) {
    case 0: {
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4e1c));
        /* login ok: copy the login fields from the session object into the title object */
        u32 net = g_u32(ctx, SMALL_DATA(G_NET_HANDLE));
        guest_call(ctx, K_TAdEnterBaseGC_SaveLoginFields, net + TP_5FC6, net + TP_5FD7, net + TP_STR3);
        /* a character save is pending: tell the server (packet 0x96) and clear the flag */
        if ((s32)g_u32(ctx, G_LOGIN_SAVE_PENDING) != 0) {
            u32 count = guest_call(ctx, K_Object_IncGlobalCount);
            u32 info = guest_call(ctx, K_Global_Get4OrNull);
            guest_call(ctx, K_Net_Snd96_CharSaveInfo, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)), info, count);
            g_w32(ctx, G_LOGIN_SAVE_PENDING, 0);
        }
        break;
    }
    case 1:
        guest_call(ctx, K_TLobby_ResetToState0D, 0xAu);
        break;
    case 2:
        guest_call(ctx, K_TLobby_ShowEnterBanner, 0u);
        guest_call(ctx, K_TLobby_ResetToState0D, 0xBu);
        break;
    case 3:
        guest_call(ctx, K_TLobby_ShowEnterBanner, 2u);
        guest_call(ctx, K_TLobby_ResetToState0D, 0xDu);
        break;
    case 4:
        guest_call(ctx, K_TLobby_ShowEnterBanner, 0u);
        guest_call(ctx, K_TLobby_ResetToState0D, 0xEu);
        break;
    case 5:
        guest_call(ctx, K_TLobby_ShowEnterBanner, 0u);
        guest_call(ctx, K_TLobby_ResetToState0D, 0xFu);
        break;
    case 6:
        g_w32(ctx, G_LOGIN_FLAG_5968, 1);
        guest_call(ctx, K_TLobby_ShowEnterBanner, 2u);
        guest_call(ctx, K_TLobby_ResetToState0D, 0x50u);
        break;
    default:
        guest_call(ctx, K_TLobby_ResetToState0D, 8u);
        break;
    }
}

/* =====================================================================================
 * 0x80095678  PSO3_Net_Cmd_NameCheckResult2  (38 instructions)
 * Login command: result of the name check (variant that continues with the named login).
 * r3 != 0: name accepted -> send the "login with name" packet (0x9E) built from our identity name
 * (+0x370) and the connection flag, then show banner 1. r3 == 0: banner 2 and state 0x50.
 * Host effect: sends packet 0x9E.
 * ===================================================================================== */
void port_Net_Cmd_NameCheckResult2(CPUState* ctx)
{
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4e0c));
        guest_call(ctx, K_TObjPlayer_GetBySlot, g_u32(ctx, SMALL_DATA(G_MY_SLOT)));
        u32 cfg = guest_call(ctx, K_Net_IsConnectionConfigured);
        u32 ident = guest_call(ctx, K_GetCurrentIdentity, 0xFFFFu);
        guest_call(ctx, K_Net_Snd9E_LoginWithName, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)), ident + IDENT_NAME, cfg);
        guest_call(ctx, K_TLobby_ShowEnterBanner, 1u);
    } else {
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4e00));
        guest_call(ctx, K_TLobby_ShowEnterBanner, 2u);
        guest_call(ctx, K_TLobby_ResetToState0D, 0x50u);
    }
}

/* =====================================================================================
 * 0x80095710  PSO3_Net_Cmd_NameCheckResult  (26 instructions)
 * Login command: result of the name check. r3 != 0: send the short login packet (0x04) with the
 * connection flag. r3 == 0: banner 2 and state 0x0D. Host effect: sends packet 0x04.
 * ===================================================================================== */
void port_Net_Cmd_NameCheckResult(CPUState* ctx)
{
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4e0c));
        u32 cfg = guest_call(ctx, K_Net_IsConnectionConfigured);
        guest_call(ctx, K_Net_Snd04_LoginShort, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)), cfg);
    } else {
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4e00));
        guest_call(ctx, K_TLobby_ShowEnterBanner, 2u);
        guest_call(ctx, K_TLobby_ResetToState0D, 0xDu);
    }
}

/* =====================================================================================
 * 0x80095778  PSO3_Net_Cmd_RegistrationResult  (85 instructions)
 * Login command: result of the registration. r3 = code (jump table 0x80446A24, 28 entries; > 0x1B = default):
 *   0, 2   registration ok: banner 1, then send "login with name" (0x9E)
 *   1      send the register packet (0x9C)
 *   3 -> banner 0, state 0x4E     4 -> banner 0, state 0x4F
 *   other codes only set the error state: 7 -> 0x1B, 8 -> 0x1A, 11 -> 0x16, 12 -> 0x17, 13 -> 0x18,
 *   14 -> 0x19, 15/16 -> 0x15, 17 -> 0x1A, 18 -> 0x1B, 19 -> 0x1C, 26 -> 0x1D, 27 -> 0x1E,
 *   5, 6, 9, 10, 20..25 and anything above 0x1B -> 0x1D.
 * Host effect: may send 0x9E / 0x9C.
 * ===================================================================================== */
void port_Net_Cmd_RegistrationResult(CPUState* ctx)
{
    static const u8 k_state[28] = {
        /* 0..4 handled separately; entries below are the error states for the others */
        0, 0, 0, 0, 0, 0x1D, 0x1D, 0x1B, 0x1A, 0x1D, 0x1D, 0x16, 0x17, 0x18, 0x19, 0x15,
        0x15, 0x1A, 0x1B, 0x1C, 0x1D, 0x1D, 0x1D, 0x1D, 0x1D, 0x1D, 0x1D, 0x1E
    };
    const u32 code = ctx->gpr[3];
    /* unknown code: generic error state */
    if (code > 0x1B) {
        guest_call(ctx, K_TLobby_ResetToState0D, 0x1Du);
        return;
    }
    /* registered: show banner 1, then log in with our character name (packet 0x9E) */
    if (code == 0 || code == 2) {
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4de8));
        guest_call(ctx, K_TLobby_ShowEnterBanner, 1u);
        u32 cfg = guest_call(ctx, K_Net_IsConnectionConfigured);
        u32 ident = guest_call(ctx, K_GetCurrentIdentity, 0xFFFFu);
        guest_call(ctx, K_Net_Snd9E_LoginWithName, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)), ident + IDENT_NAME, cfg);
    } else if (code == 1) {
        /* not registered yet: send the register packet (0x9C) */
        guest_call(ctx, K_Net_Snd9C_Register, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)));
    } else if (code == 3) {
        guest_call(ctx, K_TLobby_ShowEnterBanner, 0u);
        guest_call(ctx, K_TLobby_ResetToState0D, 0x4Eu);
    } else if (code == 4) {
        guest_call(ctx, K_TLobby_ShowEnterBanner, 0u);
        guest_call(ctx, K_TLobby_ResetToState0D, 0x4Fu);
    } else {
        /* every other code only sets its error state */
        guest_call(ctx, K_TLobby_ResetToState0D, (u32)k_state[code]);
    }
}

/* =====================================================================================
 * 0x800958CC  PSO3_Net_Cmd_LoginResult  (20 instructions)
 * Login command: r3 != 0 -> send the short login packet (0x04) with the connection flag; r3 == 0 ->
 * send the legacy login packet (0x03). Host effect: sends a packet.
 * ===================================================================================== */
void port_Net_Cmd_LoginResult(CPUState* ctx)
{
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, K_Nop2, LISADDI(-0x7fc1, -0x4de8));
        u32 cfg = guest_call(ctx, K_Net_IsConnectionConfigured);
        guest_call(ctx, K_Net_Snd04_LoginShort, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)), cfg);
    } else {
        guest_call(ctx, K_Net_Snd03_LoginLegacy, g_u32(ctx, SMALL_DATA(G_NET_HANDLE)));
    }
}

static const u32 K_ByteSwap16At2And32Alt26 = PSO3_ByteSwap16At2And32Alt26;
static const u32 K_ByteSwap16At2And16Alt8  = PSO3_ByteSwap16At2And16Alt8;

/* =====================================================================================
 * 0x800EFFE4  PSO3_Net_Snd98_LeaveGameCharData  (90 instructions)
 * Sends command 0x98 (leave game, with all our character data), a 0x2A78-byte packet.
 *   r3 = TProtocol, r4 = our identity record, r5 = block (0x11C bytes), r6 = a 0x1C-byte struct,
 *   r7 = list (count u8 at +1, words from +4), r8 = struct (count at +1, string at +4),
 *   r9 = string (0xAC bytes), r10 = 0x21FC-byte block.
 * Packet layout (offsets from the packet start): +0 u8 0x98, +1 u8 4, +2 u16 size 0x2A78,
 *   +4 character record (copy of TProtocol+0x3988), +0x420 r5 block, +0x53C r6 struct, +0x554 r9 string,
 *   +0x600 r7 words, +0x678 word (r8 count), +0x67C r8 string (0x1FF), +0x87C r10 block.
 * Does nothing unless TProtocol+0x3910 is set. Host effect: sends a packet through the vtable (+0x28).
 * Frame 0x2AA0 (the packet is built on the stack).
 * ===================================================================================== */
enum { SND98_FRAME = 0x2AA0, SND98_SIZE = 0x2A78 };
/* packet layout (offsets from the packet start) */
enum {
    SND98_CHARREC = 0x004, SND98_BLOCK11C = 0x420, SND98_STRUCT1C = 0x53C, SND98_STR_AC = 0x554,
    SND98_LIST_WORDS = 0x600, SND98_STRCT_COUNT = 0x678, SND98_STRCT_STR = 0x67C, SND98_BIG = 0x87C
};

void port_Net_Snd98_LeaveGameCharData_nkrest(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], ident = ctx->gpr[4], blk11c = ctx->gpr[5], st1c = ctx->gpr[6];
    const u32 list = ctx->gpr[7], strct = ctx->gpr[8], str_ac = ctx->gpr[9], big = ctx->gpr[10];
    const u32 sp = port_frame_enter(ctx, SND98_FRAME);
    const u32 pk = sp + 8;

    if (g_u32(ctx, self + TP_CONNECTED) != 0) {
        guest_call(ctx, PSO3_CharAppearance_ValidateAndFix /* CharAppearance_ValidateAndFix */, ident + IDENT_NAME);
        guest_call(ctx, K_PlayerRoster_CopyEntry_Tail, self + TP_CHARREC, ident);
        guest_call(ctx, PSO3_SlotData_Init_Thunk2 /* SlotData_Init_Thunk2 */, pk);
        guest_call(ctx, K_memset, pk, 0u, SND98_SIZE);
        g_w8(ctx, pk + 0, 0x98);
        g_w8(ctx, pk + 1, 4);
        g_w16(ctx, pk + 2, SND98_SIZE);
        guest_call(ctx, K_PlayerRoster_CopyEntry_Tail, pk + SND98_CHARREC, self + TP_CHARREC);
        guest_call(ctx, PSO3_Net_CopyBlock11c /* Net_CopyBlock11c */, pk + SND98_BLOCK11C, blk11c);
        guest_call(ctx, PSO3_Struct1c_CopyWords2 /* Struct1c_CopyWords2 */, pk + SND98_STRUCT1C, st1c);
        guest_call(ctx, K_strncpy, pk + SND98_STR_AC, str_ac, 0xACu);
        for (s32 i = 0; i < (s32)g_u8(ctx, list + 1); i++)
            g_w32(ctx, pk + SND98_LIST_WORDS + 4u * (u32)i, g_u32(ctx, list + 4 + 4u * (u32)i));
        g_w32(ctx, pk + SND98_STRCT_COUNT, g_u8(ctx, strct + 1));
        guest_call(ctx, K_strncpy, pk + SND98_STRCT_STR, strct + 4, 0x1FFu);
        g_w16(ctx, pk + 2, SND98_SIZE);
        guest_call(ctx, PSO3_TItem_Nop_d /* TItem_Nop_d */, pk + 4);
        guest_call(ctx, K_memmove, pk + SND98_BIG, big, 0x21FCu);
        guest_call(ctx, PSO3_ByteSwap32And16Alt2 /* ByteSwap32And16Alt2 */, pk);
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TP_VTABLE) + TP_VT_SEND), self, pk, SND98_SIZE);   /* send */
        guest_call(ctx, PSO3_SysFreeAndFree6 /* SysFreeAndFree6 */, pk, 0xFFFFFFFFu);
    }
    port_frame_leave(ctx, SND98_FRAME);
}

/* =====================================================================================
 * 0x800F0ECC  PSO3_Net_HandleSubtypeD1D3D4  (66 instructions)
 * Dispatches the sub-command byte (packet +1) of a server packet to an application callback of the
 * TProtocol: 0xD1 -> TP_CB_D1(word at +4), 0xD4 -> TP_CB_D4(word at +4), 0xD3 -> TP_CB_D3(local copy
 * of the 40-byte packet). The packet is copied to the stack and byte-swapped first. Other subtypes
 * (0xD2, ...) do nothing. r3 = TProtocol, r4 = packet. Frame 0x50.
 * ===================================================================================== */
enum { D1D3D4_FRAME = 0x50 };

void port_Net_HandleSubtypeD1D3D4(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, D1D3D4_FRAME);
    const u32 sub = g_u8(ctx, pkt + 1);

    if (sub == 0xD1) {
        g_w32(ctx, sp + 0x10, g_u32(ctx, pkt));
        g_w32(ctx, sp + 0x14, g_u32(ctx, pkt + 4));
        guest_call(ctx, K_ByteSwap16At2And32Alt26, sp + 0x10);
        u32 fn = g_u32(ctx, self + TP_CB_D1);
        if (fn != 0) guest_call(ctx, fn, g_u32(ctx, sp + 0x14));
    } else if (sub == 0xD4) {
        g_w32(ctx, sp + 8, g_u32(ctx, pkt));
        g_w32(ctx, sp + 0xC, g_u32(ctx, pkt + 4));
        guest_call(ctx, K_ByteSwap16At2And32Alt26, sp + 8);
        u32 fn = g_u32(ctx, self + TP_CB_D4);
        if (fn != 0) guest_call(ctx, fn, g_u32(ctx, sp + 0xC));
    } else if (sub == 0xD3) {
        for (u32 i = 0; i < 10; i++)                                 /* 40 bytes */
            g_w32(ctx, sp + 0x18 + 4 * i, g_u32(ctx, pkt + 4 * i));
        guest_call(ctx, K_ByteSwap16At2And16Alt8, sp + 0x18);
        u32 fn = g_u32(ctx, self + TP_CB_D3);
        if (fn != 0) guest_call(ctx, fn, sp + 0x18);
    }
    port_frame_leave(ctx, D1D3D4_FRAME);
}

/* =====================================================================================
 * 0x800F78A4  PSO3_NetRcv_64_JoinGame  (31 instructions)
 * Command 0x64 (join game): r3 = TProtocol, r4 = packet. Copies the packet (guild-card records, 0x114
 * stride) to a local, byte-swaps it, stores 0x80 bytes of it (record +4) into the join-data block
 * at 0x804A605C, marks the join as answered (TProtocol+0x3914 = 1) and calls the application
 * callback TP_CB_JOINGAME with the local record. Frame 0x11A0 (the record lives at sp+8).
 * ===================================================================================== */
enum { RCV64_FRAME = 0x11A0 };
#define JOIN_DATA_BLOCK G_JOIN_DATA_BLOCK   /* 0x80 bytes of the last join record */

void port_NetRcv_64_JoinGame(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, RCV64_FRAME);

    /* copy the packet into the local record and byte-swap it */
    guest_call(ctx, PSO3_GuildCardRec_Copy_Thunk /* GuildCardRec_Copy_Thunk */, sp + 8, pkt);
    guest_call(ctx, PSO3_ByteSwap16And32_Alt8 /* ByteSwap16And32_Alt8 */, sp + 8);
    /* keep 0x80 bytes of it in the join-data block (0x804A605C), mark the join answered, tell the application */
    guest_call(ctx, K_memmove, JOIN_DATA_BLOCK, sp + 0xC, 0x80u);
    g_w32(ctx, self + TP_JOINED, 1);
    u32 fn = g_u32(ctx, self + TP_CB_JOINGAME);
    if (fn != 0) guest_call(ctx, fn, sp + 8);
    /* destroy the local record */
    guest_call(ctx, PSO3_Array_DestroyAndFreeE /* Array_DestroyAndFreeE */, sp + 8, 0xFFFFFFFFu);
    port_frame_leave(ctx, RCV64_FRAME);
}

/* =====================================================================================
 * 0x800F79D4  PSO3_NetRcv_0E_Cmd0E  (51 instructions)  *** MAY SPIN FOREVER ***
 * Command 0x0E (server list / key list): r3 = TProtocol, r4 = packet. The packet (copied to the
 * local record at sp+8: +1 u8 count, up to 4 key records of 0x20 bytes at +4) is byte-swapped and
 * the network configuration (record +0x84, 0x4C bytes) is copied to 0x804A5FF8. The game then
 * looks for OUR key (TProtocol+0x3900) among the record keys (Key_Equals compares u8 +1, u16 +2 and
 * u32 +4 of the 8-byte key); the LAST matching index wins. If none matches the original
 * executes `b .` (an infinite loop at 0x800F7A5C) - this port spins the same way. Otherwise
 * TProtocol+0x3914 = 1 and the callback TP_CB_CMD0E(&records[0], count, index) is called.
 * Frame 0x110.
 * ===================================================================================== */
enum { RCV0E_FRAME = 0x110 };
enum { STK_KEYLIST = 0x08, STK_KEYLIST_KEYS = 0x0C, STK_KEYLIST_NETCFG = 0x8C };   /* the local record: count at +1, keys from +4, network config at +0x84 */
#define NETCONFIG_DEST G_NETCONFIG_DEST   /* the network configuration copied out of the packet */
enum { KEYLIST_COUNT = 0x01, KEYLIST_KEYS = 0x04, KEY_RECORD_SIZE = 0x20, KEYLIST_MAX = 4 };

void port_NetRcv_0E_Cmd0E(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], pkt = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, RCV0E_FRAME);
    const u32 rec = sp + STK_KEYLIST;

    /* copy the packet into the local record, byte-swap it and keep the network configuration */
    guest_call(ctx, PSO3_Rec8_Copy_b_Thunk16 /* Rec8_Copy_b_Thunk16 */, rec, pkt);
    guest_call(ctx, PSO3_ByteSwapU16At2U32At4Mixed /* ByteSwapU16At2U32At4Mixed */, rec);
    guest_call(ctx, PSO3_NetConfig_Copy /* NetConfig_Copy */, NETCONFIG_DEST, sp + STK_KEYLIST_NETCFG);

    /* find our own key in the list (the last match wins) */
    s32 found = -1;
    for (s32 i = 0; i < (s32)g_u8(ctx, rec + KEYLIST_COUNT) && i < KEYLIST_MAX; i++) {
        if (guest_call(ctx, PSO3_Key_Equals /* Key_Equals */, rec + KEYLIST_KEYS + (u32)i * KEY_RECORD_SIZE, self + TP_KEY) == 1)
            found = i;
    }
    if (found == -1) {
        for (;;) { }                                                /* the original: `b .` (hangs the game) */
    }
    /* join answered: tell the application (keys, count, our index) */
    g_w32(ctx, self + TP_JOINED, 1);
    u32 fn = g_u32(ctx, self + TP_CB_CMD0E);
    if (fn != 0) guest_call(ctx, fn, sp + STK_KEYLIST_KEYS, g_u8(ctx, rec + KEYLIST_COUNT), (u32)found);
    port_frame_leave(ctx, RCV0E_FRAME);
}

/* =====================================================================================
 * 0x800F8DA4  PSO3_TProtocol_ReceivePackets  (82 instructions)
 * Pulls bytes from the socket ring buffer into the receive buffer (TProtocol+0x6010) until the buffer
 * is drained (TObject_IsAliveChainViaThunk != 0) or a dispatch asks to stop. r3 = TProtocol.
 * Wire format: header {u8 cmd, u8 flag, u16 length (little endian, including the 4-byte header)}.
 * When 4 bytes are in, the header is decrypted (if TProtocol+0x38F4) and the length checked: 0 or
 * more than 0x7C00 sets the error byte TP_ERROR=1, resets the buffer and returns. When `length`
 * bytes have arrived, the rest of the packet is decrypted (length-4 bytes after the header) and
 * the packet is dispatched (r4 = the packet): with filter mode (+0x391C != 0) only cmd 0x1D goes to
 * TProtocol_DispatchServerCmd, every other command goes to the "Mem_MoveThunk" instead; without it
 * everything is dispatched. A non-zero dispatch result ends the function.
 * Host effect: consumes the socket ring buffer, runs the command handlers (which may do anything).
 * ===================================================================================== */
void port_TProtocol_ReceivePackets(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 buf = self + TP_RX_BUF;

    while (guest_call(ctx, PSO3_TObject_IsAliveChainViaThunk /* TObject_IsAliveChainViaThunk */, self) == 0) {
        u32 byte = guest_call(ctx, PSO3_RingBuffer_PopByte74 /* RingBuffer_PopByte74 */, self);
        u32 n = g_u32(ctx, self + TP_RX_COUNT);
        g_w32(ctx, self + TP_RX_COUNT, n + 1);
        g_w8(ctx, buf + n, byte);

        if (g_u32(ctx, self + TP_RX_COUNT) == 4) {                   /* the header is complete */
            if (g_u32(ctx, self + TP_CIPHER_ON) != 0)
                guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkY /* ByteSwap32InPlace_ThunkY (cipher) */, self + TP_CIPHER_CTX, buf, 4u);
            u32 len16 = guest_call(ctx, PSO3_ByteSwap16 /* ByteSwap16 */, g_u16(ctx, self + TP_RX_LEN_FIELD)) & 0xFFFFu;
            g_w32(ctx, self + TP_RX_LEN, len16);
            s32 hl = (s32)g_u32(ctx, self + TP_RX_LEN);
            if (hl > 0x7C00 || hl == 0) {                            /* bad length: flag the error, reset */
                g_w32(ctx, self + TP_RX_LEN, 0);
                g_w32(ctx, self + TP_RX_COUNT, 0);
                g_w8(ctx, self + TP_ERROR, 1);
                return;
            }
        }
        s32 len = (s32)g_u32(ctx, self + TP_RX_LEN);
        if (len <= 0) continue;
        if ((s32)g_u32(ctx, self + TP_RX_COUNT) < len) continue;     /* packet not complete yet */

        if (g_u32(ctx, self + TP_CIPHER_ON) != 0)
            guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkY, self + TP_CIPHER_CTX, buf + 4, (u32)(len - 4));
        g_w32(ctx, self + TP_RX_COUNT, 0);
        g_w32(ctx, self + TP_RX_LEN, 0);
        if (g_u32(ctx, self + TP_FILTER) != 0) {
            if (g_u8(ctx, buf) == 0x1D) {
                if (guest_call(ctx, PSO3_TProtocol_DispatchServerCmd /* TProtocol_DispatchServerCmd (this, packet) */, self, buf) != 0) return;
            } else {
                guest_call(ctx, PSO3_Mem_MoveThunk /* Mem_MoveThunk */, buf);
            }
        } else {
            if (guest_call(ctx, PSO3_TProtocol_DispatchServerCmd, self, buf) != 0) return;
        }
    }
}

/* =====================================================================================
 * 0x800F8EEC  PSO3_TProtocol_Send  (9 instructions)
 * TProtocol::Send: forwards all its arguments to PSO3_Net_Send and returns the result sign-extended
 * from 16 bits. Host effect: sends a packet.
 * ===================================================================================== */
void port_TProtocol_Send(CPUState* ctx)
{
    u32 r = guest_call(ctx, K_Net_Send, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6],
                       ctx->gpr[7], ctx->gpr[8], ctx->gpr[9], ctx->gpr[10]);
    ctx->gpr[3] = (u32)(s32)(s16)r;
}

/* =====================================================================================
 * 0x800F8F10  PSO3_TProtocol_Update  (39 instructions)
 * Per-frame update of the TProtocol. r3 = TProtocol. If the error byte (+0x2A) is set the virtual
 * method +0x1C (close) runs and the connection state is reset (cipher off, not connected, empty
 * receive buffer). Otherwise, unless receiving is paused (+0x2B), it publishes the receive buffer
 * address in r13-0x5568, runs ReceivePackets and the virtual method +0x20 (post-receive).
 * Host effect: network receive, handlers.
 * ===================================================================================== */
void port_TProtocol_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_Stub_Nop_FU /* Stub_Nop_FU */, self);
    guest_call(ctx, PSO3_TProtocol_EmptyStub /* TProtocol_EmptyStub */, self);
    if ((s32)(s8)g_u8(ctx, self + TP_ERROR) != 0) {
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TP_VTABLE) + TP_VT_CLOSE), self);
        g_w32(ctx, self + TP_CIPHER_ON, 0);
        g_w32(ctx, self + TP_CONNECTED, 0);
        g_w32(ctx, self + TP_RX_COUNT, 0);
        g_w32(ctx, self + TP_RX_LEN, 0);
    } else if ((s32)(s8)g_u8(ctx, self + TP_PAUSED) == 0) {
        g_w32(ctx, G_TPROTOCOL_RX_BUF_PTR, self + TP_RX_BUF);
        guest_call(ctx, PSO3_TProtocol_ReceivePackets /* ReceivePackets */, self);
        guest_call(ctx, g_u32(ctx, g_u32(ctx, self + TP_VTABLE) + TP_VT_POST_RECEIVE), self);
    }
}

/* =====================================================================================
 * 0x800F8FB0  PSO3_TProtocol_Dtor  (26 instructions)
 * Destructor. r3 = TProtocol (may be 0), r4 = flags (> 0: also free the object). Resets the vtable
 * to the TProtocol one, destroys the character record, runs the TTcpSocket destructor and frees the
 * object when requested. Returns r3 = the object.
 * ===================================================================================== */
void port_TProtocol_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + TP_VTABLE, LISADDI(-0x7fbb, 0x1fac));
        guest_call(ctx, PSO3_SysFree_Thunk10 /* SysFree_Thunk10 */, self + TP_CHARREC, 0xFFFFFFFFu);
        guest_call(ctx, PSO3_TTcpSocket_Dtor /* TTcpSocket_Dtor */, self, 0u);
        if ((s16)flags > 0)
            guest_call(ctx, PSO3_TProtocol_FreeBuffer /* TProtocol_FreeBuffer */, self);
    }
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x800F9018  PSO3_TProtocol_FreeBuffer  (10 instructions)
 * Returns the TProtocol object memory to the heap at r13-0x58B0. r3 = object.
 * ===================================================================================== */
void port_TProtocol_FreeBuffer(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_Heap_FreeTo /* Heap_FreeTo */, g_u32(ctx, G_HEAP_DEFAULT), ctx->gpr[3]);
}

/* =====================================================================================
 * 0x800F9040  PSO3_TProtocol_Ctor  (193 instructions)
 * Constructor. r3 = object, r4.. are handed unchanged to TTcpSocket_Ctor; r5 = port (u16, stored at
 * +0x3908), r6 = value stored at +0x3934, r7/r8/r9 = three strings (user, password, ... 0x30 bytes
 * each, copied to +0x5F16 / +0x5F46 / +0x5F76). Installs the TProtocol vtable, constructs the
 * member arrays, sets the key record to {flag 0xFFFF, id -1} and zeroes the receive state and every
 * application callback slot (+0xDC10..). Returns r3 = object. Frame 0x30.
 * ===================================================================================== */
enum { PCTOR_FRAME = 0x30 };
/* the application callback slots the ctor zeroes, as `0x10000 + offset` (every one a function pointer) */
static const s16 k_tp_cb_slots[] = {
    -0x23F0, -0x23EC, -0x23E8, -0x23E4, -0x23E0, -0x23D8, -0x23D4, -0x23D0, -0x23C8, -0x23C4, -0x23C0,
    -0x23BC, -0x23B8, -0x2360, -0x23B4, -0x23B0, -0x23AC, -0x23A8, -0x23A4, -0x23A0, -0x2398, -0x2394,
    -0x238C, -0x2388, -0x236C, -0x2368, -0x2364, -0x2360, -0x235C, -0x2358, -0x234C, -0x2380, -0x2344,
    -0x2348, -0x2340, -0x233C, -0x2338, -0x22F8, -0x22F4, -0x22F0, -0x2370, -0x2334, -0x2330, -0x232C,
    -0x2310, -0x230C, -0x2328, -0x2324, -0x2320, -0x231C, -0x2318, -0x22EC, -0x22E8, -0x22E4, -0x22E0,
    -0x22DC, -0x22CC, -0x22D8, -0x22D4, -0x22D0, -0x2308, -0x2304, -0x2300, -0x22FC
};

void port_TProtocol_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 a4 = ctx->gpr[4], a5 = ctx->gpr[5], a6 = ctx->gpr[6], a7 = ctx->gpr[7];
    const u32 a8 = ctx->gpr[8], a9 = ctx->gpr[9], a10 = ctx->gpr[10];
    const u32 sp = port_frame_enter(ctx, PCTOR_FRAME);

    guest_call(ctx, PSO3_TTcpSocket_Ctor /* TTcpSocket_Ctor */, self, a4, a5, a6, a7, a8, a9, a10);
    g_w32(ctx, self + TP_VTABLE, LISADDI(-0x7fbb, 0x1fac));
    guest_call(ctx, PSO3_Stub_Nop_CF /* Stub_Nop_CF */, self + TP_REC_38F8);
    guest_call(ctx, PSO3_Nop_80026208 /* Nop_80026208 */, self + TP_KEY);
    guest_call(ctx, PSO3_SlotData_Init /* SlotData_Init */, self + TP_CHARREC);
    guest_call(ctx, K_construct_array, self + TP_ARRAY_3DA8, LISADDI(-0x7ff7, 0x7be8), 0u, 0x1Cu, 0x40u);
    guest_call(ctx, K_construct_array, self + TP_ARRAY_44A8, LISADDI(-0x7ff7, 0x7be8), 0u, 0x1Cu, 0x40u);
    guest_call(ctx, K_construct_array, self + TP_ARRAY_4BA8, LISADDI(-0x7ff0, -0x6c8c), 0u, 0xCu, 0x15u);
    guest_call(ctx, K_construct_array, self + TP_ARRAY_4CA4, LISADDI(-0x7ff0, -0x6cbc), 0u, 0x98u, 0x1Eu);
    g_w32(ctx, self, g_u32(ctx, G_TP_INIT_VALUE));

    /* the 8-byte record at +0x38F8: two zero bytes, then 6 bytes from a zeroed temp */
    guest_call(ctx, K_memset, sp + 0x10, 0u, 6u);
    g_w8(ctx, self + TP_REC_38F8, 0);
    g_w8(ctx, self + TP_REC_38F8 + 1, 0);
    for (u32 i = 0; i < 6; i++)
        g_w8(ctx, self + TP_REC_38F8 + 2 + i, g_u8(ctx, sp + 0x10 + i));
    u32 key = guest_call(ctx, PSO3_Struct_InitFromArgs /* Struct_InitFromArgs */, sp + 8, 0xFFFFu, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_Copy8Bytes /* Copy8Bytes */, self + TP_KEY, key);

    /* reset the connection and receive state */
    g_w32(ctx, self + TP_390C, 0);
    g_w32(ctx, self + TP_CONNECTED, 0);
    g_w32(ctx, self + TP_JOINED, 0);
    g_w32(ctx, self + TP_3918, 0);
    g_w32(ctx, self + TP_FILTER, 0);
    g_w32(ctx, self + TP_3920, 0);
    g_w32(ctx, self + TP_3924, 0);
    g_w32(ctx, self + TP_3928, 0);
    g_w8(ctx, self + TP_5E74, 0);
    g_w32(ctx, self + TP_392C, 0);
    g_w32(ctx, self + TP_3930, 0);
    g_w32(ctx, self + TP_RX_COUNT, 0);
    g_w32(ctx, self + TP_RX_LEN, 0);
    g_w16(ctx, self + TP_PORT, a5);
    g_w32(ctx, self + TP_CTOR_ARG, a6);
    /* clear and fill the three strings given to the ctor */
    guest_call(ctx, K_memset, self + TP_STR1, 0u, 0x30u);
    guest_call(ctx, K_memset, self + TP_STR2, 0u, 0x30u);
    guest_call(ctx, K_memset, self + TP_STR3, 0u, 0x40u);
    guest_call(ctx, K_strncpy, self + TP_STR1, a7, 0x30u);
    guest_call(ctx, K_strncpy, self + TP_STR2, a8, 0x30u);
    guest_call(ctx, K_strncpy, self + TP_STR3, a9, 0x30u);
    guest_call(ctx, K_memset, self + TP_5FE8, 0u, 0x20u);
    /* zero every application callback slot */
    for (u32 i = 0; i < sizeof k_tp_cb_slots / sizeof k_tp_cb_slots[0]; i++)
        g_w32(ctx, self + 0x10000u + (u32)(s32)k_tp_cb_slots[i], 0);
    ctx->gpr[3] = self;
    port_frame_leave(ctx, PCTOR_FRAME);
}

/* =====================================================================================
 * 0x800FCA54  PSO3_Net_RcvPsoDataBuf  (68 instructions)  *** MAY SPIN FOREVER ***
 * Walks a buffer of in-game sub-commands (the payload of top-level commands 0x60/0x62/0x6C/0x6D) and
 * runs the handler of each. r3 = buffer, r4 = remaining length. Sub-command header:
 *   +0 u8 id   +1 u8 size/4 (0 = extended: u32 size at +4)   +2 u16 entity (byte-swapped around the call)
 * For each sub-command the table at 0x8045202C ({u16 id, u16 phase mask, u32 handler}, id 0 ends it) is
 * searched for the id; the handler runs (with r3 = the sub-command) when phase_mask & phase_bits[
 * Scene_GetCurrentSub()] != 0 (byte table 0x80452008). Only the first table match is used.
 * A sub-command with size 0 (extended size field 0, or negative) never advances: garbage input spins.
 * Frame 0xA0 (a debug sprintf buffer at sp+8).
 * ===================================================================================== */
enum { PSODATA_FRAME = 0xA0 };
enum { STK_DEBUG_TEXT = 0x08 };   /* the debug sprintf buffer */
enum { SUBCMD_ID = 0x00, SUBCMD_SIZE4 = 0x01, SUBCMD_EXT_SIZE = 0x04 };   /* sub-command header */
enum { HANDLER_ID = 0x00, HANDLER_PHASES = 0x02, HANDLER_FN = 0x04, HANDLER_ENTRY_SIZE = 8 };   /* handler table entry */
#define SUBCMD_HANDLERS   LISADDI(-0x7fbb, 0x202c)   /* handler table at 0x8045202C */
#define SUBCMD_PHASE_BITS LISADDI(-0x7fbb, 0x2008)   /* byte table at 0x80452008, indexed by the current sub-scene */
#define FMT_SUBCMD_DEBUG  LISADDI(-0x7fc1, -0x4fc)   /* the debug format string */

void port_Net_RcvPsoDataBuf(CPUState* ctx)
{
    u32 buf = ctx->gpr[3];
    s32 remaining = (s32)ctx->gpr[4];
    const u32 table = SUBCMD_HANDLERS;
    const u32 sp = port_frame_enter(ctx, PSODATA_FRAME);

    while (remaining > 0) {
        /* swap the header, step past the sub-command (normal or extended size), swap it back */
        const u32 cur = buf;
        guest_call(ctx, PSO3_ByteSwap16At2_Thunk29 /* ByteSwap16At2_Thunk29 */, buf);
        u32 b1 = g_u8(ctx, buf + SUBCMD_SIZE4);
        if (b1 != 0) {
            u32 size = (b1 << 2) & 0x3FCu;
            buf += size;
            remaining -= (s32)size;
            guest_call(ctx, PSO3_ByteSwap16At2_Thunk29, cur);
        } else {                                                     /* extended header */
            guest_call(ctx, PSO3_ByteSwap16At2_Thunk29, buf);
            guest_call(ctx, PSO3_ByteSwap16And32_Alt13 /* ByteSwap16And32_Alt13 */, buf);
            u32 size = g_u32(ctx, buf + SUBCMD_EXT_SIZE);
            buf += size;
            remaining -= (s32)size;
            guest_call(ctx, PSO3_ByteSwap16And32_Alt13, cur);
        }

        /* find the handler of this id; run it if the current phase allows it */
        for (u32 ent = table; g_u16(ctx, ent + HANDLER_ID) != 0; ent += HANDLER_ENTRY_SIZE) {
            if (g_u8(ctx, cur + SUBCMD_ID) == g_u16(ctx, ent + HANDLER_ID)) {
                guest_call(ctx, K_sprintf, sp + STK_DEBUG_TEXT, FMT_SUBCMD_DEBUG, g_u8(ctx, cur + SUBCMD_ID), g_u8(ctx, cur + SUBCMD_SIZE4));
                guest_call(ctx, PSO3_Stub_Nop_FL /* Stub_Nop_FL */, sp + STK_DEBUG_TEXT);
                u32 sub = guest_call(ctx, K_Scene_GetCurrentSub);
                u32 phase = g_u8(ctx, SUBCMD_PHASE_BITS + sub);
                if ((g_u16(ctx, ent + HANDLER_PHASES) & phase) != 0)
                    guest_call(ctx, g_u32(ctx, ent + HANDLER_FN), cur);
                break;
            }
        }
    }
    port_frame_leave(ctx, PSODATA_FRAME);
}

/* =====================================================================================
 * "V2Crypt" helpers. V2Crypt is the 0xE8-byte state of the game's PRNG/stream-cipher
 * (V2Crypt_Init(state, seed)); these functions create states and seed them.
 * ===================================================================================== */
static const u32 K_V2Crypt_Init       = PSO3_V2Crypt_Init;
static const u32 K_V2Crypt_Init_Thunk = PSO3_V2Crypt_Init_Thunk;   /* Init, returns its first argument */
static const u32 K_V2Crypt_InitZero   = PSO3_V2Crypt_InitZero;   /* Init with seed 0, returns its first argument */
static const u32 K_SysAlloc           = PSO3_SysAlloc_8002C654;
static const u32 K_OperatorNew        = PSO3_OperatorNew_800A5494;
/* generator holder (0x14 bytes): state pointer, word array, and three counters (+8 = 0, +0xC and +0x10 = count) */
enum { HOLDER_STATE = 0x00, HOLDER_WORDS = 0x04, HOLDER_USED = 0x08, HOLDER_CAPACITY = 0x0C, HOLDER_COUNT = 0x10 };

/* a 64-bit double read from guest memory (two big-endian words) */
static f64 g_f64_at(CPUState* ctx, u32 a)
{
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}

static void g_wf32_at(CPUState* ctx, u32 a, f32 v)
{
    union { u32 u; f32 f; } x;
    x.f = v;
    g_w32(ctx, a, x.u);
}

/* The compiler's `(unsigned)(rand() * c1 * c0)` idiom: rand() is converted to float through the usual
 * double-bias trick (hi word 0x43300000 and the sign-flipped value are written to the 8 bytes at `tmp`,
 * which are stack leftovers others may read), multiplied by the two single-precision constants at
 * guest addresses c1 and c0 (each product rounded to single), and converted by __cvt_fp2unsigned.
 * `bias` is the guest address of the double 2^52 + 2^31. Returns the unsigned result (also in f1). */
static u32 rand_scaled(CPUState* ctx, u32 tmp, u32 bias, u32 c1, u32 c0)
{
    u32 r = guest_call(ctx, K_rand);
    g_w32(ctx, tmp + 4, r ^ 0x80000000u);
    g_w32(ctx, tmp, 0x43300000u);
    const f64 f3 = g_f64_at(ctx, bias);
    const f64 f2d = g_f64_at(ctx, tmp);
    const f32 x = (f32)(f2d - f3);                                  /* fsubs: (float)rand() */
    f32 f1 = g_f32(ctx, c1);
    f1 = (f32)(f1 * x);                                             /* fmuls */
    f1 = (f32)(g_f32(ctx, c0) * f1);                                /* fmuls */
    ctx->fpr[1] = (f64)f1;
    ctx->ps1[1] = (f64)f1;
    return guest_call(ctx, K_cvt_fp2unsigned);
}

/* =====================================================================================
 * 0x8010AB34  PSO3_V2Crypt_CreateWithRand_Thunk  (19 instructions)
 * Level/area data (re)load step. r3 = value kept in r13-0x54A0 while the load runs. Order: load the
 * object sets, reset the two index tables, create the random generator states (CreateWithRand),
 * load and spawn the enemy sets for the area, free the generator states, reset the tables again and
 * fill the index table; then marks the load done (halfword r13-0x522C = 1) and clears r13-0x54A0.
 * ===================================================================================== */
void port_V2Crypt_CreateWithRand_Thunk(CPUState* ctx)
{
    /* step 1: remember the argument, load the object sets, reset the tables, create the generators */
    g_w32(ctx, G_LEVEL_LOAD_ARG, ctx->gpr[3]);
    guest_call(ctx, PSO3_SetData_LoadObjectSets_Thunk /* SetData_LoadObjectSets_Thunk */);
    guest_call(ctx, PSO3_Table_ResetTwoArraysAlt_Thunk /* Table_ResetTwoArraysAlt_Thunk */);
    guest_call(ctx, PSO3_V2Crypt_CreateWithRand /* V2Crypt_CreateWithRand */);
    /* step 2: spawn the enemy sets, free the generators, refill the tables */
    guest_call(ctx, PSO3_EnemySet_LoadAndSpawnForArea /* EnemySet_LoadAndSpawnForArea */);
    guest_call(ctx, PSO3_Object_DeleteAndFreeAlt /* Object_DeleteAndFreeAlt */);
    guest_call(ctx, PSO3_Table_ResetTwoArrays_Thunk /* Table_ResetTwoArrays_Thunk */);
    guest_call(ctx, PSO3_Table_FillIndexed /* Table_FillIndexed */);
    /* step 3: mark the load done */
    g_w16(ctx, G_LEVEL_LOAD_DONE, 1);
    g_w32(ctx, G_LEVEL_LOAD_ARG, 0);
}

/* =====================================================================================
 * 0x8011083C  PSO3_V2Crypt_InitZero_Thunk3  (14 instructions)
 * Initialises the generator state at 0x804A7030 with seed 0. Returns the state.
 * ===================================================================================== */
void port_V2Crypt_InitZero_Thunk3(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_V2Crypt_InitZero, LISADDI(-0x7fb6, 0x7030));   /* state at 0x804A7030, seed 0 */
}

/* =====================================================================================
 * 0x8011B5C4  PSO3_V2Crypt_InitZero_Thunk2  (10 instructions)
 * Initialises the generator state at 0x804A7C34 with seed 0. Returns the state.
 * ===================================================================================== */
void port_V2Crypt_InitZero_Thunk2(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_V2Crypt_InitZero, LISADDI(-0x7fb6, 0x7c34));   /* state at 0x804A7C34, seed 0 */
}

/* =====================================================================================
 * 0x80121B64  PSO3_V2Crypt_InitWithNewAndZero  (26 instructions)
 * Constructs a generator holder. r3 = holder (0x14 bytes), r4 = count. Allocates a 0xE8-byte state
 * and initialises it with seed 0 (+0, 0 if the allocation failed), allocates count words (+4),
 * sets +8 = 0, +0xC = count, +0x10 = count. Returns the holder.
 * ===================================================================================== */
void port_V2Crypt_InitWithNewAndZero(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], count = ctx->gpr[4];
    /* allocate and seed the 0xE8-byte state (0 if the allocation failed) */
    u32 st = guest_call(ctx, K_SysAlloc, 0xE8u);
    if (st != 0)
        st = guest_call(ctx, K_V2Crypt_InitZero, st);
    g_w32(ctx, self + HOLDER_STATE, st);
    /* the word array and the counters */
    g_w32(ctx, self + HOLDER_WORDS, guest_call(ctx, K_OperatorNew, count << 2));
    g_w32(ctx, self + HOLDER_USED, 0);
    g_w32(ctx, self + HOLDER_CAPACITY, count);
    g_w32(ctx, self + HOLDER_COUNT, count);
    ctx->gpr[3] = self;
}

/* =====================================================================================
 * 0x80122BEC  PSO3_V2Crypt_CreateWithRand  (41 instructions)
 * Creates the two global generator objects of the level loader. If the mode flag is 1 the seed in
 * r13-0x5290 is first set to a new random number (rand() * 2^-15 * 2^32, i.e. rand() << 17). Then a
 * 0xE8-byte state is allocated and seeded with it (stored in r13-0x52C0, 0 if allocation failed) and a
 * 0x14-byte holder (InitWithNewAndZero, 0x20 entries) is stored in r13-0x52BC. Frame 0x10 (the
 * int-to-float bias words at sp+8/sp+0xC). Returns r3 = the holder.
 * ===================================================================================== */
void port_V2Crypt_CreateWithRand(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* mode flag 1: pick a new random seed */
    if (guest_call(ctx, PSO3_Mode_StubbedModeFlag /* Mode_StubbedModeFlag */) == 1) {
        u32 seed = rand_scaled(ctx, sp + 8, LISADDI(-0x7fc1, 0xb48), F32_2P_NEG15_A, F32_2P32_A);
        g_w32(ctx, G_RNG_SEED, seed);
    }
    /* the generator state, seeded */
    u32 st = guest_call(ctx, K_SysAlloc, 0xE8u);
    if (st != 0)
        st = guest_call(ctx, K_V2Crypt_Init_Thunk, st, g_u32(ctx, G_RNG_SEED));
    g_w32(ctx, G_RNG_STATE, st);
    /* the holder with 0x20 entries */
    u32 holder = guest_call(ctx, K_SysAlloc, 0x14u);
    if (holder != 0)
        holder = guest_call(ctx, PSO3_V2Crypt_InitWithNewAndZero /* V2Crypt_InitWithNewAndZero */, holder, 0x20u);
    g_w32(ctx, G_RNG_HOLDER, holder);
    ctx->gpr[3] = holder;
    port_frame_leave(ctx, 0x10);
}

/* =====================================================================================
 * 0x802C1390  PSO3_V2Crypt_InitWithRand  (43 instructions)
 * Seeds the generator state at 0x804F2DC0 with two random numbers combined: seed = a | b where
 * a = rand-scaled with (c1 = r2-0x367C, c0 = r2-0x3680) and b with (c1, c0 = r2-0x3678). Frame 0x20
 * (bias words at sp+8 and sp+0x10). Returns r3 = result of V2Crypt_Init.
 * ===================================================================================== */
void port_V2Crypt_InitWithRand(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 bias = LISADDI(-0x7fbe, 0x16e0);
    /* two random numbers, seed = a | b */
    u32 a = rand_scaled(ctx, sp + 8, bias, F32_2P_NEG15_B, F32_2P32_B);
    u32 b = rand_scaled(ctx, sp + 0x10, bias, F32_2P_NEG15_B, F32_65536_B);
    ctx->gpr[3] = guest_call(ctx, K_V2Crypt_Init, LISADDI(-0x7fb1, 0x2dc0), a | b);
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x802C2F5C  PSO3_V2Crypt_InitZero_Thunk  (24 instructions)
 * Stores two scaled float values (a pair at 0x80421308 subtracted from two constants and multiplied by
 * the factor at r2-0x3670) into 0x80480D10 / 0x80480D14, then initialises the generator state at
 * 0x804F2DC0 with seed 0. Returns the state.
 * ===================================================================================== */
void port_V2Crypt_InitZero_Thunk(CPUState* ctx)
{
    const u32 pair = LISADDI(-0x7fbe, 0x1308);
    /* (640 - pair[0]) * 0.5 and (480 - pair[1]) * 0.5: a centring offset */
    f32 f3 = g_f32(ctx, F32_640);
    f32 f1 = g_f32(ctx, F32_480);
    f32 f2 = g_f32(ctx, pair);
    f32 f0 = g_f32(ctx, pair + 4);
    f3 = (f32)(f3 - f2);
    f2 = g_f32(ctx, F32_0_5);
    f0 = (f32)(f1 - f0);
    f1 = (f32)(f3 * f2);
    f0 = (f32)(f0 * f2);
    g_wf32_at(ctx, LISADDI(-0x7fb8, 0xd10), f1);
    g_wf32_at(ctx, LISADDI(-0x7fb8, 0xd10) + 4, f0);
    ctx->fpr[0] = (f64)f0; ctx->fpr[1] = (f64)f1; ctx->fpr[2] = (f64)f2; ctx->fpr[3] = (f64)f3;
    ctx->ps1[0] = (f64)f0; ctx->ps1[1] = (f64)f1; ctx->ps1[2] = (f64)f2; ctx->ps1[3] = (f64)f3;
    ctx->gpr[3] = guest_call(ctx, K_V2Crypt_InitZero, LISADDI(-0x7fb1, 0x2dc0));
}

/* =====================================================================================
 * 0x8030CF90  PSO3_V2Crypt_InitWithRand2  (43 instructions)
 * Like InitWithRand but for the generator state at 0x804F7068 and the constants (bias 0x8042D608,
 * c1 = r2-0x2C44, c0 = r2-0x2C48 for the first number, r2-0x2C40 for the second). Frame 0x20.
 * Returns r3 = result of V2Crypt_Init.
 * ===================================================================================== */
void port_V2Crypt_InitWithRand2(CPUState* ctx)
{
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 bias = LISADDI(-0x7fbd, -0x29f8);
    /* two random numbers, seed = a | b */
    u32 a = rand_scaled(ctx, sp + 8, bias, F32_2P_NEG15_C, F32_2P32_C);
    u32 b = rand_scaled(ctx, sp + 0x10, bias, F32_2P_NEG15_C, F32_65536_C);
    ctx->gpr[3] = guest_call(ctx, K_V2Crypt_Init, LISADDI(-0x7fb1, 0x7068), a | b);
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x8030DC2C  PSO3_V2Crypt_InitZeroViaThunk  (10 instructions)
 * Initialises the generator state at 0x804F7068 with seed 0. Returns the state.
 * ===================================================================================== */
void port_V2Crypt_InitZeroViaThunk(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, K_V2Crypt_InitZero, LISADDI(-0x7fb1, 0x7068));
}

/* =====================================================================================
 * 0x8012A048  PSO3_Net_Cmd_RecvRecord124  (54 instructions)
 * Command: a 0x124-byte record (a player/card info record) arrives. r3 = packet. If the receiving
 * buffer (r13-0x51E4) exists it is overwritten with the record, the "record received" notification
 * kind 2 is raised and - if TObjPlayer_Get3DCAndDist() is non-zero - the player's window preset is
 * applied, any old info window (r13-0x51D4) is closed and a new message window (widget 0x2E) is
 * opened showing the record's text (record +4, 0x80 chars), with priority/position tweaks.
 * Frame 0x10 (an 8-byte position copy at sp+8). Host effect: UI windows.
 * ===================================================================================== */
void port_Net_Cmd_RecvRecord124(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    const u32 dest = g_u32(ctx, G_RECORD124_BUF);
    if (dest == 0) return;
    const u32 sp = port_frame_enter(ctx, 0x10);

    /* store the record and raise the notification */
    guest_call(ctx, K_memmove, dest, pkt, 0x124u);
    guest_call(ctx, K_Net_NotifyRecordReceived, 2u);
    if (guest_call(ctx, K_TObjPlayer_Get3DCAndDist) != 0) {
        guest_call(ctx, K_Window_ApplyPreset_ThunkB, g_u32(ctx, SMALL_DATA(G_MY_SLOT)));
        /* close the old info window, open a new message window with the record's text */
        u32 old = g_u32(ctx, G_RECORD124_WIN);
        if (old != 0) {
            guest_call(ctx, K_Window_Close, old);
            g_w32(ctx, G_RECORD124_WIN, 0);
        }
        const u32 posrec = LISADDI(-0x7fc1, 0xc08);
        g_w32(ctx, sp + 8, g_u32(ctx, posrec));
        g_w32(ctx, sp + 0xC, g_u32(ctx, posrec + 4));
        u32 widget = guest_call(ctx, K_UiLayout_GetWidgetPos, 0x2Eu);
        u32 win = guest_call(ctx, K_TWindowMessage_New, widget, sp + 8, 1u, g_u32(ctx, SMALL_DATA(G_MY_SLOT)));
        g_w32(ctx, G_RECORD124_WIN, win);
        {
            f32 prio = g_f32(ctx, F32_50000);
            ctx->fpr[1] = (f64)prio; ctx->ps1[1] = (f64)prio;
            guest_call(ctx, K_TWindowBase_SetPriorityAndReinsert, win);
        }
        guest_call(ctx, K_TWindow_AddLine, g_u32(ctx, G_RECORD124_WIN), g_u32(ctx, G_RECORD124_BUF) + 4, 0x80u);
        if ((s32)guest_call(ctx, K_GetGlobal5DA4) >= 2) {
            f32 pos = g_f32(ctx, F32_0_75);
            ctx->fpr[1] = (f64)pos; ctx->ps1[1] = (f64)pos;
            ctx->fpr[2] = (f64)pos; ctx->ps1[2] = (f64)pos;
            guest_call(ctx, K_TWindow_SetXY64, g_u32(ctx, G_RECORD124_WIN));
        }
    }
    port_frame_leave(ctx, 0x10);
}

/* =====================================================================================
 * 0x8012A120  PSO3_Net_Cmd_RecvRecord11d4  (16 instructions)
 * Command: a 0x11D4-byte record arrives. r3 = packet. If the receiving buffer (r13-0x51E8) exists
 * it is overwritten with the record and the "record received" notification kind 1 is raised.
 * ===================================================================================== */
void port_Net_Cmd_RecvRecord11d4(CPUState* ctx)
{
    const u32 pkt = ctx->gpr[3];
    const u32 dest = g_u32(ctx, G_RECORD11D4_BUF);
    if (dest != 0) {
        guest_call(ctx, K_memmove, dest, pkt, 0x11D4u);
        guest_call(ctx, K_Net_NotifyRecordReceived, 1u);
    }
}

/* =====================================================================================
 * 0x8012F6B0  PSO3_Net_Cmd_TransferStep  (15 instructions)
 * Command "transfer step": r3 = a sound/step id. Unless Text_IsLongString(r3) says the current text
 * is a long string, plays the step's sound effect (host effect: sound).
 * ===================================================================================== */
void port_Net_Cmd_TransferStep(CPUState* ctx)
{
    const u32 id = ctx->gpr[3];
    if (guest_call(ctx, K_Text_IsLongString, id) == 0)
        guest_call(ctx, K_SE_Play_Thunk, id);
}

/* =====================================================================================
 * 0x802589EC / 0x80258A18 / 0x80258A44  PSO3_Net_OnBattlePacket_B6 / _B5 / _B4  (11 instructions each)
 * Battle event packet classes 0xB6, 0xB5, 0xB4 (r3 = packet): each hands the packet to the event
 * dispatcher with its own 8-byte {s16 kind, s16 pad, handler} table: B6 -> DispatchBySubKind with
 * table 0x8047D7C0, B5 -> DispatchByKind with 0x8047D7D8, B4 -> DispatchByKind with 0x8047D6B8
 * (pso_ep3_network.md section 3, layer 3). Returns what the dispatcher returns.
 * ===================================================================================== */
void port_Net_OnBattlePacket_B6(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_BattleEvent_DispatchBySubKind /* BattleEvent_DispatchBySubKind */, LISADDI(-0x7fb8, -0x2840), ctx->gpr[3]);
}

void port_Net_OnBattlePacket_B5(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_BattleEvent_DispatchByKind /* BattleEvent_DispatchByKind */, LISADDI(-0x7fb8, -0x2828), ctx->gpr[3]);
}

void port_Net_OnBattlePacket_B4(CPUState* ctx)
{
    ctx->gpr[3] = guest_call(ctx, PSO3_BattleEvent_DispatchByKind /* BattleEvent_DispatchByKind */, LISADDI(-0x7fb8, -0x2948), ctx->gpr[3]);
}

/* =====================================================================================
 * Card-trade hooks. r3 = the packet. If a trade is in progress (the trade object at r13-0x4208) the
 * packet is passed on to it: TradeMsgB -> CardTrade_CommitGiveAndSave(trade, pkt),
 * Cmd47 (abort) -> CardTrade_FireResultEvent(trade, pkt), TradeMsgA -> CardTrade_ApplyReceivedCards(trade, pkt).
 * ===================================================================================== */
static void card_trade_forward(CPUState* ctx, u32 fn)
{
    const u32 pkt = ctx->gpr[3];
    const u32 trade = g_u32(ctx, G_CARD_TRADE_INSTANCE);
    if (trade != 0)
        ctx->gpr[3] = guest_call(ctx, fn, trade, pkt);
}

/* 0x8029A4D4  PSO3_Net_Cmd_CardTradeMsgB  (13 instructions) */
void port_Net_Cmd_CardTradeMsgB(CPUState* ctx) { card_trade_forward(ctx, PSO3_CardTrade_CommitGiveAndSave); }

/* 0x8029A508  PSO3_Net_Cmd47_CardTradeAbort  (13 instructions) */
void port_Net_Cmd47_CardTradeAbort(CPUState* ctx) { card_trade_forward(ctx, PSO3_CardTrade_FireResultEvent); }

/* 0x8029A53C  PSO3_Net_Cmd_CardTradeMsgA  (13 instructions) */
void port_Net_Cmd_CardTradeMsgA(CPUState* ctx) { card_trade_forward(ctx, PSO3_CardTrade_ApplyReceivedCards); }
