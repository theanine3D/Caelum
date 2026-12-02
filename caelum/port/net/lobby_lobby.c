/* online1.c - online / lobby / chat / socket ports, batch 1 (34 functions of the lobby code at 0x80025328..0x800980E4).
 * See port.h for the rules of a port. */

#include "port.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

/* the lobby record table base used by several functions: lis r,-0x7fb6 ; subi r,r,0x4df4 */
#define LOBBY_REC_TABLE LISADDI(-0x7fb6, -0x4df4)
/* byte table of 12 x 0x10 bytes: lis r,-0x7fb6 ; subi r,r,0xd78 */
#define LOBBY_KEY_TABLE LISADDI(-0x7fb6, -0xd78)
/* the global that holds the input object pointer: lis -0x7fb6 ; addi 0x2918 */
#define INPUT_GLOBAL LISADDI(-0x7fb6, 0x2918)

/* prototypes of the ports */
void port_Scene_SendChatMessage_Thunk(CPUState* ctx);
void port_Scene_SendChatMessage_Thunk2(CPUState* ctx);
void port_Sub6x07_SymbolChat(CPUState* ctx);
void port_TNetBase_Dtor(CPUState* ctx);
void port_TTcpSocket_Dtor(CPUState* ctx);
void port_TTcpSocket_Close(CPUState* ctx);
void port_TSocketBase_Ctor(CPUState* ctx);
void port_LobbyRooms_ClearAll(CPUState* ctx);
void port_SysInit_LobbyRooms_Term(CPUState* ctx);
void port_SysInit_LobbyRooms_Init(CPUState* ctx);
void port_Lobby_GetRoomSlot(CPUState* ctx);
void port_Lobby_FindValidRoomByGuildCard(CPUState* ctx);
void port_TWindowChat_NewEncodedInput(CPUState* ctx);
void port_LobbyRec_ByteSwapSub(CPUState* ctx);
void port_Lobby_DownloadStart(CPUState* ctx);
void port_LobbyRec_Copy(CPUState* ctx);
void port_TLobby_CreatePlayersFromJoinList(CPUState* ctx);
void port_Lobby_Start(CPUState* ctx);
void port_TLobby_CreateLocalPlayerOffline(CPUState* ctx);
void port_Lobby_LoadBurstPlayerList(CPUState* ctx);
void port_TLobby_ResolvePendingAction(CPUState* ctx);
void port_TLobby_BeginPendingAction(CPUState* ctx);
void port_TLobby_Dtor(CPUState* ctx);
void port_TLobby_RefreshLocalPlayerStatus(CPUState* ctx);
void port_Lobby_RefreshAndChange(CPUState* ctx);
void port_TLobby_CloseMenus(CPUState* ctx);
void port_TLobby_OpenMakeTeam(CPUState* ctx);
void port_Lobby_BuildMenuWidget_0xcf(CPUState* ctx);
void port_TLobby_CloseAllWindows(CPUState* ctx);
void port_TLobby_MessageBox_WaitClose(CPUState* ctx);
void port_TLobby_InfoText2_WaitClose(CPUState* ctx);
void port_TLobby_Menu_InfoBoardList(CPUState* ctx);
void port_TLobby_Menu_TeamNameSubmit(CPUState* ctx);
void port_TLobby_Menu_ShipJump(CPUState* ctx);

/* ---- called functions ---- */
static const u32 K_80025258 = PSO3_Scene_SendChatMessage;
static const u32 K_801CA358 = PSO3_TWindowDD_SendSentence;
static const u32 K_800256F0 = PSO3_GameData_GetEntry58_Thunk;
static const u32 K_8030C17C = PSO3_Net_SendKansenAndDispatch_Thunk2;
static const u32 K_80154988 = PSO3_Object_GetFlag22;
static const u32 K_80154924 = PSO3_Object_Set22Default;
static const u32 K_SendChatMessage_Thunk = PSO3_Scene_SendChatMessage_Thunk;
static const u32 K_80025664 = PSO3_ByteSwap16At2And32Alt42;
static const u32 K_802EA3A4 = PSO3_PlayerBattleCtx_GetIfNotInBattle;
static const u32 K_801D9B30 = PSO3_Table_InitEntryTimedIfValid;
static const u32 K_802EA900 = PSO3_Object_GetLow16Of4;
static const u32 K_80155ED0 = PSO3_Window_CloseIfAlive_Thunk;
static const u32 K_8002565C = PSO3_Object_GetAt1cB;
static const u32 K_8002561C = PSO3_Struct34_CopyB;
static const u32 K_80134944 = PSO3_TObject_Dtor;
static const u32 K_801344EC = PSO3_Heap_Free;
static const u32 K_TNetBase_Dtor = PSO3_TNetBase_Dtor;
static const u32 K_8002A364 = PSO3_TV3Crypt_DtorAndFree;
static const u32 K_803D3278 = 0x803D3278u;
static const u32 K_803D320C = 0x803D320Cu;
static const u32 K_80134A60 = PSO3_TObject_Ctor_80134A60;
static const u32 K_8015482C = PSO3_UIObject_MarkForDelete_ThunkA;
static const u32 K_800296D0 = PSO3_LobbyRoom_ClearValid;
static const u32 K_LobbyRooms_ClearAll = PSO3_LobbyRooms_ClearAll;
static const u32 K_80028C5C = PSO3_Lobby_GetObject;
static const u32 K_Lobby_GetRoomSlot = PSO3_Lobby_GetRoomSlot;
static const u32 K_80028EFC = PSO3_LobbySlot_IsValid;
static const u32 K_80028C00 = PSO3_RoomSlot_GetGuildCard;
static const u32 K_80163A54 = PSO3_TextBox_AdvanceGlyph_Thunk2;
static const u32 K_800A5494 = PSO3_OperatorNew_800A5494;
static const u32 K_80163958 = PSO3_TWindowChat_EncodeInput;
static const u32 K_800FC90C = PSO3_ByteSwap32InPlace;
static const u32 K_800FC900 = PSO3_ByteSwap16InPlace;
static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_QuestWindow_New_Thunk = PSO3_QuestWindow_New_Thunk;
static const u32 K_801737BC = PSO3_TWindow_AddItemEx;
static const u32 K_TWindow_UpdateHelper88 = PSO3_TWindow_UpdateHelper88;
static const u32 K_UiLayout_GetWidgetPos = PSO3_UiLayout_GetWidgetPos;
static const u32 K_80170234 = PSO3_TWindowMessage_New_b;
static const u32 K_TWindow_AddLine = PSO3_TWindow_AddLine;
static const u32 K_80093E80 = PSO3_Rec8_Copy_b;
static const u32 K_80093C94 = PSO3_GuildCardRec_Copy;
static const u32 K_80092900 = PSO3_PlayerRoster_CopyEntry;
static const u32 K_8009455C = PSO3_TLobby_CreatePlayersFromJoinList;
static const u32 K_800949E8 = PSO3_TLobby_CreateLocalPlayerOffline;
static const u32 K_80096BCC = PSO3_TLobby_OnBattleEnd_WinRefund;
static const u32 K_80091360 = PSO3_TLobby_CreateLocalPlayerOnline;
static const u32 K_800C8CD4 = PSO3_TProtocol_DispatchServerCmd_Thunk;
static const u32 K_800C8DBC = PSO3_Mem_ZeroThunkW;
static const u32 K_80095AAC = PSO3_Battle_TeardownAllObjects;
static const u32 K_800D7910 = PSO3_TObjPlayer_GetBySlot_800D7910;
static const u32 K_800D44C4 = PSO3_TObjPlayer_SetMotionWeaponFields;
static const u32 K_801556BC = PSO3_Window_ApplyPreset_ThunkB;
static const u32 K_800F55E0 = PSO3_Net_Snd84_ChangeLobby;
static const u32 K_80097064 = PSO3_UI_TeardownAllMenuObjects;
static const u32 K_80095DFC = PSO3_TLobby_RefreshLocalPlayerStatus;
static const u32 K_8009882C = PSO3_Battle_ClearPendingTransition;
static const u32 K_8014EA58 = PSO3_Window_Close;
static const u32 K_80134514 = PSO3_Heap_Alloc_80134514;
static const u32 K_8016B4BC = PSO3_TWindowMakeTeam_Ctor;
static const u32 K_800993DC = PSO3_Nop2;
static const u32 K_8011B56C = PSO3_GetCurrentIdentity_8011B56C;
static const u32 K_800DBEF4 = PSO3_TObjPlayer_Create;
static const u32 K_80091528 = PSO3_Rec8_Copy;
static const u32 K_803444D0 = SDK_sprintf;
static const u32 K_80173394 = PSO3_TWindowRoom_Ctor;
static const u32 K_80091848 = PSO3_Global_Set55c4;
static const u32 K_8034791C = SDK_strncpy;
static const u32 K_8009591C = PSO3_Lobby_LoadBurstPlayerList;
static const u32 K_8001080C = PSO3_Scene_GetCurrentSceneObj;
static const u32 K_8011FDB4 = PSO3_AreaState_SetField0;
static const u32 K_802EA2F4 = PSO3_PlayerBattleCtx_Destroy;
static const u32 K_802EA340 = PSO3_PlayerBattleCtx_Create;
static const u32 K_802EA540 = PSO3_PlayerBattleCtx_FillFromIdentity;
static const u32 K_8000EA44 = PSO3_Global_Set5ec4One;
static const u32 K_800C75A8 = PSO3_Global_Return0G;
static const u32 K_800F49B4 = PSO3_Net_Snd6F_DoneLoading;
static const u32 K_800D1C00 = PSO3_TObjPlayer_ConstructArrays;
static const u32 K_800D1714 = PSO3_TObjPlayer_BuildLobbyRec;
static const u32 K_80092EA4 = PSO3_LobbyPlayerRec_ByteSwap;
static const u32 K_800DBE08 = PSO3_TObjPlayer_CreateFromSyncRecordWithAlloc;
static const u32 K_80029964 = PSO3_Copy8Bytes;
static const u32 K_8009154C = PSO3_GetGlobalByte6CC8_ThunkK;
static const u32 K_80091488 = PSO3_Net_SendPacketTraced_Thunk4;
static const u32 K_800988D8 = PSO3_Lobby_ShowMenuWidget_0xcf;
static const u32 K_8016C7E0 = PSO3_TWindowMenu_Create4;
static const u32 K_80099390 = PSO3_Text_GetGroup6_Thunk;
static const u32 K_8016C62C = PSO3_TWindow_AddItem;
static const u32 K_8016C090 = PSO3_TWindowMenu_FitToEntries;
static const u32 K_8016BD60 = PSO3_TWindow_LayoutEntriesScroll;
static const u32 K_800960F4 = PSO3_TWindow_SetFlag74Bit0;
static const u32 K_LobbyCloseAllWindows = PSO3_TLobby_CloseAllWindows;
static const u32 K_800CA65C = PSO3_Pad_IsPressed;
static const u32 K_801B3140 = PSO3_TAdScrollWinGC_CloseAndFinish;
static const u32 K_800C9EF4 = PSO3_PadState_ResetAll;
static const u32 K_800F2EA8 = PSO3_Net_SndD6_MessageBoxClosed;
static const u32 K_8016F8D4 = PSO3_TWindowText_AllEntriesFinished;
static const u32 K_8016F978 = PSO3_TWindow_ResetLines;
static const u32 K_80097478 = PSO3_Field74_Bit1;
static const u32 K_8016D1F8 = PSO3_TWindow_SelectedEntryArg;
static const u32 K_80097BE8 = PSO3_Nop_Thunk14;
static const u32 K_800F5FD8 = PSO3_Net_SndMenuSelection;
static const u32 K_800F5C1C = PSO3_Net_Snd09_MenuItemInfoRequest;
static const u32 K_800967BC = PSO3_Lobby_ShipListRequestAndShowMenu;
static const u32 K_8009752C = PSO3_Object_Get1dBit0;
static const u32 K_80097520 = PSO3_Object_Get1dBit0B;
static const u32 K_8016AAC4 = PSO3_Object_Get28OrGlobal;
static const u32 K_8016AAB0 = PSO3_Object_Get2cOrGlobal;
static const u32 K_80097F0C = PSO3_Object_GetByte1e;
static const u32 K_8016AA6C = PSO3_Object_GetByte1f;
static const u32 K_80097F04 = PSO3_Object_GetByte1eB;
static const u32 K_80097EFC = PSO3_Object_Get20G;
static const u32 K_8016AA5C = PSO3_Object_Check24Zero;
static const u32 K_800F125C = PSO3_Net_SndEC_TeamNames;
static const u32 K_800F211C = PSO3_Net_SndE7_EntryNames;
static const u32 K_800965A4 = PSO3_TLobby_CloseMenus;

/* Field offsets of the network / lobby objects handled in this file. */
enum {
    OBJ_VTABLE = 0x18,        /* every game object: pointer to its vtable */
    LNK_ADDR_IP = 0x1c,       /* TSocketBase: u32 remote IPv4 address (bytes in network order) */
    LNK_PORT_BIND = 0x20,     /* TSocketBase: u16 remote port (connect) */
    LNK_PORT_LOCAL = 0x22,    /* TSocketBase: u16 local port for bind */
    CHATWIN_CHILD_20 = 0x20,  /* TWindowChat: child object */
    PLAYER_LOBBY_REC8 = 0xdac, /* TObjPlayer: lobby record head */
    NET_OWN_ID_RECORD = 0x3900, /* network object: our 8-byte id record */
    SOCK_HANDLE = 0x28,       /* TSocketBase: s16 socket handle, -1 = closed */
    SOCK_FLAG_2A = 0x2a,      /* TSocketBase: byte, cleared by the constructor */
    SOCK_FLAG_2B = 0x2b,      /* TSocketBase: byte, 1 = idle */
    SOCK_FIELD_2C = 0x2c,     /* TSocketBase: halfword, cleared on close */
    SOCK_FIELD_2E = 0x2e,     /* TSocketBase: halfword, cleared on close */
    SOCK_WORD_2880 = 0x2880,  /* TSocketBase: word, cleared by the constructor */
    TCP_BUFFER_2884 = 0x2884, /* TTcpSocket: buffer destroyed with TV3Crypt_DtorAndFree */
    TCP_BUFFER_30BC = 0x30bc, /* TTcpSocket: second such buffer */
    TCP_WORD_38F4 = 0x38f4,   /* TTcpSocket: word, cleared on close */
    ROOMREC_SIZE = 0x90,      /* one lobby room record */
    JOINREC_SIZE = 0x43c,     /* one join-list / player record */
    LOBBYREC_SLOT = 0xc,         /* join record: player slot id */
    JOINREC_KEY = 0x10,       /* join record: 16-byte key */
    JOINREC_PLAYER = 0x20,    /* join record: player data (name) */
};

/* virtual call: slot at byte offset `off` of the vtable stored at obj+0x18, called with obj in r3 (and one more argument) */
static u32 vcall0(CPUState* ctx, u32 obj, u32 off) {
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + off);
    return guest_call(ctx, fn, obj);
}
static u32 vcall1(CPUState* ctx, u32 obj, u32 off, u32 a1) {
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + off);
    return guest_call(ctx, fn, obj, a1);
}

/* PSO3_Scene_SendChatMessage_Thunk(this) (original: 0x80025328, 30 ins): dispatch on the kind word at
 * this+0: 1, 2, 3, 4 call a different send routine with the sub-record at this+4; other kinds do nothing. */
void port_Scene_SendChatMessage_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    switch ((s32)g_u32(ctx, self)) {
        case 1: guest_call(ctx, K_80025258, self + 4); break;
        case 2: guest_call(ctx, K_801CA358, self + 4); break;
        case 3: guest_call(ctx, K_800256F0, self + 4); break;
        case 4: guest_call(ctx, K_8030C17C, self + 4); break;
        default: break;
    }
}

/* PSO3_Scene_SendChatMessage_Thunk2(this) (original: 0x800253A0, 19 ins): if 80154988(this) reports 0 return 0;
 * otherwise call 80154924 (with that result still in r3), send the chat message and return 1. */
void port_Scene_SendChatMessage_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 r = guest_call(ctx, K_80154988, self);
    if (r == 0) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, K_80154924);
    guest_call(ctx, K_SendChatMessage_Thunk, self);
    ctx->gpr[3] = 1;
}

/* PSO3_Sub6x07_SymbolChat(this) (original: 0x8002553C, 56 ins): handles a received symbol chat packet:
 * runs 80025664(this), looks up the sender (802EA3A4 of the id at this+4); if found and all 12 symbol
 * entries (4 bytes each, bytes +0xD and +0xE) are <= 0x40 it stores the symbols, notifies the sender
 * and (flag 0x200 in the first word) bumps the symbol-chat counter byte at r13-0x5D6C. */
void port_Sub6x07_SymbolChat(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_80025664, self);
    const u32 p = self + 8;
    const u32 who = guest_call(ctx, K_802EA3A4, g_u32(ctx, self + 4));
    if (who == 0) return;
    for (u32 i = 0; i < 12; i++) {
        const u32 e = p + i * 4;
        if (g_u8(ctx, e + 0xd) > 0x40) return;
        if (g_u8(ctx, e + 0xe) > 0x40) return;
    }
    guest_call(ctx, K_801D9B30, g_u32(ctx, self + 4) & 0xFFFFu, p);
    const u32 r = guest_call(ctx, K_802EA900, who);
    guest_call(ctx, K_80155ED0, r, p, 2, g_u32(ctx, G_GAME_HUD_SEAT));
    if ((g_u32(ctx, p) & 0x200u) == 0) return;
    u32 b = g_u8(ctx, SMALL_DATA(-0x5d6c));
    while ((s8)b >= 1) b--;
    g_w8(ctx, SMALL_DATA(-0x5d6c), b);
    g_w8(ctx, SMALL_DATA(-0x5d6c), (b & 0xFFu) + 1);
    const u32 r2 = guest_call(ctx, K_8002565C, LISADDI(-0x7fb7, 0x6780));
    guest_call(ctx, K_8002561C, r2, p);
}

/* PSO3_TNetBase_Dtor(this, flags) (original: 0x80026784, 22 ins): if this != 0: set the vtable (0x80434FD8),
 * call 80134944(this, 0) and, when the low 16 bits of flags are > 0, free the object (801344EC). Returns this. */
void port_TNetBase_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, LISADDI(-0x7fbd, 0x4fd8));
        guest_call(ctx, K_80134944, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_801344EC, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TTcpSocket_Dtor(this, flags) (original: 0x800267DC, 33 ins): if this != 0: set the vtable (0x80435004),
 * call virtual slot 0x1C of it (close), clear the two buffers at +0x30BC and +0x2884 (8002A364(buf, -1)),
 * run TNetBase_Dtor(this, 0) and free the object when flags > 0. Returns this. */
void port_TTcpSocket_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, LISADDI(-0x7fbd, 0x5004));
        vcall0(ctx, self, 0x1c);
        guest_call(ctx, K_8002A364, self + TCP_BUFFER_30BC, 0xFFFFFFFFu);
        guest_call(ctx, K_8002A364, self + TCP_BUFFER_2884, 0xFFFFFFFFu);
        guest_call(ctx, K_TNetBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_801344EC, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TTcpSocket_Close(this) (original: 0x80026D30, 29 ins): if the socket handle (s16 at +0x28) is not -1:
 * close it (803D3278, 803D320C), clear its slot in the socket table (0x80434F68 + handle*4), set the handle
 * to -1, clear +0x38F4 (word), +0x2C and +0x2E (halfwords) and set the byte +0x2B to 1. Returns -1. */
void port_TTcpSocket_Close(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const s32 h = g_s16(ctx, self + SOCK_HANDLE);
    if (h != -1) {
        guest_call(ctx, K_803D3278, (u32)h);
        guest_call(ctx, K_803D320C, (u32)g_s16(ctx, self + SOCK_HANDLE));
        const s32 h2 = g_s16(ctx, self + SOCK_HANDLE);
        g_w32(ctx, LISADDI(-0x7fbd, 0x4f68) + ((u32)h2 << 2), 0);
        g_w16(ctx, self + SOCK_HANDLE, 0xFFFFu);
        g_w32(ctx, self + TCP_WORD_38F4, 0);
        g_w16(ctx, self + SOCK_FIELD_2C, 0);
        g_w16(ctx, self + SOCK_FIELD_2E, 0);
        g_w8(ctx, self + SOCK_FLAG_2B, 1);
    }
    ctx->gpr[3] = 0xFFFFFFFFu;
}

/* PSO3_TSocketBase_Ctor(this) (original: 0x800272F4, 30 ins): base constructor 80134A60(this), then vtable
 * 0x80434FD8 and the socket fields: +0x1C..0x1F bytes 0, +0x20/+0x22 halfwords 0, +0x28 = -1, +0x2A byte 0,
 * +0x2C/+0x2E 0, +0x2B = 1, +0x2880 word 0. Returns this. */
void port_TSocketBase_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, LISADDI(-0x7fbd, 0x4fd8));
    g_w8(ctx, self + LNK_ADDR_IP, 0);
    g_w8(ctx, self + LNK_ADDR_IP + 1, 0);
    g_w8(ctx, self + LNK_ADDR_IP + 2, 0);
    g_w8(ctx, self + LNK_ADDR_IP + 3, 0);
    g_w16(ctx, self + LNK_PORT_BIND, 0);
    g_w16(ctx, self + LNK_PORT_LOCAL, 0);
    g_w16(ctx, self + SOCK_HANDLE, 0xFFFFu);
    g_w8(ctx, self + SOCK_FLAG_2A, 0);
    g_w16(ctx, self + SOCK_FIELD_2C, 0);
    g_w16(ctx, self + SOCK_FIELD_2E, 0);
    g_w8(ctx, self + SOCK_FLAG_2B, 1);
    g_w32(ctx, self + SOCK_WORD_2880, 0);
    ctx->gpr[3] = self;
}

/* PSO3_LobbyRooms_ClearAll() (original: 0x80029A9C, 20 ins): 8015482C(), then 800296D0 on each of the 4 room
 * records (0x90 bytes each) at 0x80496F70. */
void port_LobbyRooms_ClearAll(CPUState* ctx) {
    guest_call(ctx, K_8015482C);
    const u32 base = LISADDI(-0x7fb7, 0x6f70);
    for (u32 i = 0; (s32)i < 4; i++) guest_call(ctx, K_800296D0, base + i * ROOMREC_SIZE);
}

/* PSO3_SysInit_LobbyRooms_Term() (original: 0x80029AEC, 8 ins): runs LobbyRooms_ClearAll. */
void port_SysInit_LobbyRooms_Term(CPUState* ctx) {
    guest_call(ctx, K_LobbyRooms_ClearAll);
}

/* PSO3_SysInit_LobbyRooms_Init() (original: 0x80029B0C, 8 ins): runs LobbyRooms_ClearAll. */
void port_SysInit_LobbyRooms_Init(CPUState* ctx) {
    guest_call(ctx, K_LobbyRooms_ClearAll);
}

/* PSO3_Lobby_GetRoomSlot(index) (original: 0x80029F24, 22 ins): returns the address of room record `index`
 * (0x90 bytes each, in the table returned by 80028C5C, plus 0x10000 - 0x2D3C), or 0 for an index outside 0..0x1B. */
void port_Lobby_GetRoomSlot(CPUState* ctx) {
    const s32 idx = (s32)ctx->gpr[3];
    if (idx < 0 || idx >= 0x1c) { ctx->gpr[3] = 0; return; }
    const u32 t = guest_call(ctx, K_80028C5C, (u32)idx);
    ctx->gpr[3] = t + 0x10000u - 0x2d3cu + (u32)idx * ROOMREC_SIZE;
}

/* PSO3_Lobby_FindValidRoomByGuildCard(this) (original: 0x80029F7C, 38 ins): walks the 0x1C room records from
 * GetRoomSlot(0) while 80028EFC says the record is valid, storing 80028C00(record) into this+4+4*n; then
 * stores n at this+1 and zero-fills the words up to 0x1E entries. Returns 0. */
void port_Lobby_FindValidRoomByGuildCard(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 rec = guest_call(ctx, K_Lobby_GetRoomSlot, 0);
    u32 out = self + 4;
    s32 n = 0;
    s32 i = 0;
    do {
        if (guest_call(ctx, K_80028EFC, rec) == 0) break;
        const u32 v = guest_call(ctx, K_80028C00, rec);
        g_w32(ctx, out, v);
        i++;
        out += 4;
        n++;
        rec += ROOMREC_SIZE;
    } while (i < 0x1c);
    g_w8(ctx, self + 1, (u32)n);
    if (n < 0x1e) {
        u32 cnt = (u32)(0x1e - n);
        do { g_w32(ctx, out, 0); out += 4; } while (--cnt);
    }
    ctx->gpr[3] = 0;
}

/* PSO3_TWindowChat_NewEncodedInput(this) (original: 0x8008C860, 19 ins): 80163A54(this->+0x20), makes a new
 * object with 800A5494 and hands it to 80163958(this->+0x20, obj). Returns the object. */
void port_TWindowChat_NewEncodedInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_80163A54, g_u32(ctx, self + CHATWIN_CHILD_20));
    const u32 obj = guest_call(ctx, K_800A5494);
    guest_call(ctx, K_80163958, g_u32(ctx, self + CHATWIN_CHILD_20), obj);
    ctx->gpr[3] = obj;
}

/* PSO3_LobbyRec_ByteSwapSub(this) (original: 0x80093034, 29 ins): byte-swaps the words at +0x18, +0x2C, +0x34,
 * the 8 halfwords at +0x38..+0x46 and the words at +0x48 and +0x4C (800FC90C = swap32, 800FC900 = swap16). */
void port_LobbyRec_ByteSwapSub(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, K_800FC90C, self + 0x18);
    guest_call(ctx, K_800FC90C, self + 0x2c);
    guest_call(ctx, K_800FC90C, self + 0x34);
    for (u32 i = 0; (s32)i < 8; i++) guest_call(ctx, K_800FC900, self + 0x38 + i * 2);
    guest_call(ctx, K_800FC90C, self + 0x48);
    guest_call(ctx, K_800FC90C, self + 0x4c);
}

/* PSO3_Lobby_DownloadStart(count, records) (original: 0x80093738, 97 ins; frame 0x20, a copy of 8 bytes at sp+8):
 * opens the download list window: sets up the window class (r13-0x58E4 flag, r13-0x58E8 = 0x803EB0CC), deletes
 * the old window in r13-0x5958, creates a new one, adds one line per record (0x98 bytes each; the kind byte at
 * +5 picks the line id 0x2C / 0x17 / 0x31), then creates the title window (r13-0x595C) from the 8 bytes at
 * 0x803EAFBC and adds the text at records+0x2C; r13-0x5988 = 0, r13-0x5998 = 0x12. */
void port_Lobby_DownloadStart(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x20);
    const s32 count = (s32)ctx->gpr[3];
    const u32 recs = ctx->gpr[4];
    if ((s8)g_u8(ctx, G_LOBBY_DOWNLOAD_WINDOW_DESC_INIT) == 0) {
        g_w8(ctx, G_LOBBY_DOWNLOAD_WINDOW_DESC_INIT, 1);
        g_w32(ctx, G_LOBBY_DOWNLOAD_WINDOW_DESC, LISADDI(-0x7fc1, -0x4f34));
    }
    u32 w = g_u32(ctx, G_LOBBY_DOWNLOAD_QUEST_WINDOW);
    if (w != 0) {
        guest_call(ctx, K_UIObject_MarkForDelete, w);
        g_w32(ctx, G_LOBBY_DOWNLOAD_QUEST_WINDOW, 0);
    }
    w = guest_call(ctx, K_QuestWindow_New_Thunk, g_u32(ctx, G_LOBBY_DOWNLOAD_WINDOW_DESC));
    g_w32(ctx, G_LOBBY_DOWNLOAD_QUEST_WINDOW, w);
    for (u32 i = 0, off = 0; (s32)i < count; i++, off += 0x98) {
        const u32 r4 = recs + off;
        u32 id;
        switch (g_u8(ctx, r4 + 5)) {
            case 1: id = 0x17; break;
            case 2: id = 0x31; break;
            default: id = 0x2c; break;
        }
        guest_call(ctx, K_801737BC, g_u32(ctx, G_LOBBY_DOWNLOAD_QUEST_WINDOW), id, r4 + 0xc, i);
    }
    guest_call(ctx, K_TWindow_UpdateHelper88, g_u32(ctx, G_LOBBY_DOWNLOAD_QUEST_WINDOW));
    w = g_u32(ctx, G_LOBBY_DOWNLOAD_TITLE_WINDOW);
    if (w != 0) {
        guest_call(ctx, K_UIObject_MarkForDelete, w);
        g_w32(ctx, G_LOBBY_DOWNLOAD_TITLE_WINDOW, 0);
    }
    const u32 src = LISADDI(-0x7fc1, -0x5044);
    const u32 a = g_u32(ctx, src);
    const u32 b = g_u32(ctx, src + 4);
    g_w32(ctx, sp + 8, a);
    g_w32(ctx, sp + 0xc, b);
    const u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, 0xd5);
    const u32 win = guest_call(ctx, K_80170234, pos, sp + 8, 1);
    g_w32(ctx, G_LOBBY_DOWNLOAD_TITLE_WINDOW, win);
    guest_call(ctx, K_TWindow_AddLine, win, recs + 0x2c, 3);
    g_w32(ctx, SMALL_DATA(-0x5988), 0);
    g_w32(ctx, G_LOBBY_MENU_STATE_8057C588, 0x12);
    port_frame_leave(ctx, 0x20);
    ctx->gpr[3] = 0;
}

/* LobbyRec fields (named in readability round 3). */
enum {
    LOBBYREC_NAME = 0x10,   /* char[16] player name (first word) */
    LOBBYREC_IDENTITY = 0x20,   /* identity record (character data) */
};

/* PSO3_LobbyRec_Copy(dst, src) (original: 0x80093C24, 28 ins): 80093E80(dst), copies the words at +8, +0xC,
 * +0x10, +0x14, +0x18, +0x1C from src to dst, then 80093C94(dst+0x20, src+0x20). Returns dst. */
void port_LobbyRec_Copy(CPUState* ctx) {
    const u32 dst = ctx->gpr[3];
    const u32 src = ctx->gpr[4];
    guest_call(ctx, K_80093E80, dst);
    g_w32(ctx, dst + 8, g_u32(ctx, src + 8));
    g_w32(ctx, dst + LOBBYREC_SLOT, g_u32(ctx, src + LOBBYREC_SLOT));
    {
        const u32 a = g_u32(ctx, src + LOBBYREC_NAME);
        const u32 b = g_u32(ctx, src + 0x14);
        g_w32(ctx, dst + LOBBYREC_NAME, a);
        g_w32(ctx, dst + 0x14, b);
    }
    {
        const u32 a = g_u32(ctx, src + 0x18);
        const u32 b = g_u32(ctx, src + 0x1c);
        g_w32(ctx, dst + 0x18, a);
        g_w32(ctx, dst + 0x1c, b);
    }
    guest_call(ctx, K_80093C94, dst + LOBBYREC_IDENTITY, src + LOBBYREC_IDENTITY);
    ctx->gpr[3] = dst;
}

/* PSO3_TLobby_CreatePlayersFromJoinList(list, count, id) (original: 0x8009455C, 142 ins): for each of the `count`
 * join records (0x43C bytes each) whose id (+0xC) equals `id`: if 800D7910(id) is 0 it creates the local
 * player object (8011B56C(0xFFFF), 800DBEF4(id, 0, ...)), fills it (80091528 at obj+0xDAC), calls its virtual
 * slot 0x20 and logs; otherwise it only logs. Second pass for the records of other ids (type 4, name at +0x20).
 * Finally stores a function pointer in the lobby object ((r13-0x59B0) + 0x10000 - 0x23D4 = 0x80155134), rebuilds the
 * title window (r13-0x5954), formats a text (803444D0) and runs 80097064. */
void port_TLobby_CreatePlayersFromJoinList(CPUState* ctx) {
    const u32 list = ctx->gpr[3];
    const s32 count = (s32)ctx->gpr[4];
    const u32 id = ctx->gpr[5];
    /* pass 1: the record(s) of the local id */
    u32 off = 0;
    for (s32 i = 0; i < count; i++, off += JOINREC_SIZE) {
        const u32 rec = list + off;
        if (id != g_u32(ctx, rec + LOBBYREC_SLOT)) continue;
        if (guest_call(ctx, K_800D7910, id) == 0) {
            const u32 h = guest_call(ctx, K_8011B56C, 0xFFFFu);
            const u32 obj = guest_call(ctx, K_800DBEF4, id, 0, h);
            guest_call(ctx, K_80091528, obj + PLAYER_LOBBY_REC8, rec);
            vcall0(ctx, obj, 0x20);
            guest_call(ctx, K_800993DC, LISADDI(-0x7fc1, -0x4ec0), id);
            guest_call(ctx, K_800993DC, LISADDI(-0x7fc1, -0x4eb0), 0x41c);
        } else {
            guest_call(ctx, K_800993DC, LISADDI(-0x7fc1, -0x4ea4), (u32)i);
        }
    }
    /* pass 2: the records of all other ids */
    off = 0;
    for (s32 i = 0; i < count; i++, off += JOINREC_SIZE) {
        const u32 rec = list + off;
        const u32 rid = g_u32(ctx, rec + LOBBYREC_SLOT);
        if (id == rid) continue;
        if (guest_call(ctx, K_800D7910, rid) == 0) {
            const u32 obj = guest_call(ctx, K_800DBEF4, g_u32(ctx, rec + LOBBYREC_SLOT), 4, rec + JOINREC_PLAYER);
            guest_call(ctx, K_80091528, obj + PLAYER_LOBBY_REC8, rec);
            vcall0(ctx, obj, 0x20);
            guest_call(ctx, K_800993DC, LISADDI(-0x7fc1, -0x4fb0), g_u32(ctx, rec + LOBBYREC_SLOT));
        } else {
            guest_call(ctx, K_800993DC, LISADDI(-0x7fc1, -0x4fc4), g_u32(ctx, rec + LOBBYREC_SLOT));
        }
    }
    g_w32(ctx, g_u32(ctx, G_NET_OBJECT) + 0x10000u - 0x23d4u, LISADDI(-0x7feb, 0x5134));
    u32 w = g_u32(ctx, G_QVM_G_HUD_OBJ);
    if (w != 0) {
        guest_call(ctx, K_UIObject_MarkForDelete, w);
        g_w32(ctx, G_QVM_G_HUD_OBJ, 0);
    }
    const s32 n = g_s32(ctx, SMALL_DATA(-0x597c));
    if (n >= 0xf) {
        guest_call(ctx, K_803444D0, LISADDI(-0x7fb6, -0x1b24), LISADDI(-0x7fc1, -0x4e8c), LISADDI(-0x7fb6, -0xdb4),
                   g_u32(ctx, SMALL_DATA(-0x5980)), (u32)n - 0xe);
    } else {
        guest_call(ctx, K_803444D0, LISADDI(-0x7fb6, -0x1b24), LISADDI(-0x7fc1, -0x4e7c), LISADDI(-0x7fb6, -0xdb4),
                   g_u32(ctx, SMALL_DATA(-0x5980)), (u32)n + 1);
    }
    u32 r = guest_call(ctx, K_80134514, 0x64);
    if (r != 0) r = guest_call(ctx, K_80173394, r, LISADDI(-0x7fb6, -0x1b24));
    g_w32(ctx, G_QVM_G_HUD_OBJ, r);
    guest_call(ctx, K_80097064);
}

/* Lobby fields (named in readability round 3). */
enum {
    NETMGR_UDP_LIST = 0x14,   /* ptr to the first UDP connection object (linked list) */
    UDPCONN_IP0 = 0x1C,   /* u8 first byte of the connection's IP (udp_close %d.%d.%d.%d) */
    UDPCONN_IP1 = 0x1D,   /* u8 second byte of the connection's IP */
    UDPCONN_IP2 = 0x1E,   /* u8 third byte of the connection's IP */
    UDPCONN_IP3 = 0x1F,   /* u8 fourth byte of the connection's IP */
    UDPCONN_NEXT = 0xC,   /* ptr to the next UDP connection object */
};

/* PSO3_Lobby_Start(list, count, id, a3, a4, a5, a6, a7) (original: 0x80094794, 149 ins): starts a lobby session:
 * resets (80095AAC), logs, stores the arguments in the lobby globals (r13-0x5BB8 = id, -0x59AC = 1, -0x5994 = 1,
 * -0x597C = a4, -0x5980 = a5, -0x5974 = a6, -0x5BAC = a3, -0x598C = a7), logs and frees every object in the list at
 * (r13-0x5538)->+0x14 (virtual slot 8), clears the 12 x 0x10 key table (0x804A.. - 0xD78), copies each record's
 * 16 bytes (+0x10) into it, frees the existing player objects 0..11, runs LoadBurstPlayerList, registers the
 * players with 802EA2F4/802EA340/802EA540, and finally stores 0x8009521C at (r13-0x59B0) + 0x10000 - 0x23CC. */
void port_Lobby_Start(CPUState* ctx) {
    const u32 list = ctx->gpr[3];
    const s32 count = (s32)ctx->gpr[4];
    const u32 id = ctx->gpr[5];
    const u32 a3 = ctx->gpr[6];
    const u32 a4 = ctx->gpr[7];
    const u32 a5 = ctx->gpr[8];
    const u32 a6 = ctx->gpr[9];
    const u32 a7 = ctx->gpr[10];
    /* reset the previous session, remember the local seat and the lobby parameters */
    guest_call(ctx, K_80095AAC, list);
    guest_call(ctx, K_800993DC, LISADDI(-0x7fc1, -0x4e6c), id);
    g_w32(ctx, G_GAME_HUD_SEAT, id);
    g_w32(ctx, SMALL_DATA(-0x59ac), 1);
    g_w32(ctx, G_SD_NET_SEND_MODE, 1);
    g_w32(ctx, SMALL_DATA(-0x597c), a4);
    g_w32(ctx, SMALL_DATA(-0x5980), a5);
    g_w32(ctx, SMALL_DATA(-0x5974), a6);
    guest_call(ctx, K_80091848, 0);
    g_w32(ctx, SMALL_DATA(-0x59a8), 0);
    const u32 fmt = LISADDI(-0x7fc1, -0x4ef4);
    const u32 head = g_u32(ctx, G_SD_UDP_LIST);
    g_w32(ctx, G_HUD_SEAT_OTHER, a3);
    u32 o = g_u32(ctx, head + NETMGR_UDP_LIST);
    while (o != 0) {
        guest_call(ctx, K_800993DC, fmt, g_u8(ctx, o + UDPCONN_IP0), g_u8(ctx, o + UDPCONN_IP1), g_u8(ctx, o + UDPCONN_IP2), g_u8(ctx, o + UDPCONN_IP3));
        vcall1(ctx, o, 8, 1);
        o = g_u32(ctx, o + UDPCONN_NEXT);
    }
    /* rebuild the key table: clear all 12 entries, then copy each record's key to its slot */
    for (u32 i = 0; i < 12; i++) g_w8(ctx, LOBBY_KEY_TABLE + i * 0x10, 0);
    for (s32 i = 0, off = 0; i < count; i++, off += JOINREC_SIZE) {
        const u32 rec = list + (u32)off;
        const u32 idx = (g_u32(ctx, rec + LOBBYREC_SLOT) << 4) & 0xFFFFFFF0u;
        guest_call(ctx, K_8034791C, LOBBY_KEY_TABLE + idx, rec + JOINREC_KEY, 0x10);
    }
    for (u32 i = 0; (s32)i < 12; i++) {
        const u32 obj = guest_call(ctx, K_800D7910, i);
        if (obj != 0) {
            vcall1(ctx, obj, 8, 1);
            guest_call(ctx, K_800993DC, LISADDI(-0x7fc1, -0x4fe8), i);
        }
    }
    /* load the player records, then register the battle contexts */
    guest_call(ctx, K_8009591C, list, (u32)count, id, a3);
    const u32 r = guest_call(ctx, K_8001080C);
    guest_call(ctx, K_8011FDB4, r, a4);
    g_w32(ctx, SMALL_DATA(-0x598c), a7);
    g_w8(ctx, G_BATTLE_FLAG_4404, 0);
    g_w8(ctx, G_BATTLE_SPECIAL_MODE, 0);
    for (u32 i = 0; (s32)i < 12; i++) guest_call(ctx, K_802EA2F4, i);
    for (s32 i = 0, off = 0; i < count; i++, off += JOINREC_SIZE) {
        const u32 rec = list + (u32)off;
        if (g_u32(ctx, rec + 8) != 0) {
            const u32 p = guest_call(ctx, K_802EA340, g_u32(ctx, rec + LOBBYREC_SLOT));
            if (p != 0) guest_call(ctx, K_802EA540, p, rec + JOINREC_PLAYER, g_u32(ctx, rec + 4));
        } else {
            guest_call(ctx, K_802EA2F4, (u32)i);
        }
    }
    guest_call(ctx, K_8000EA44);
    g_w32(ctx, g_u32(ctx, G_NET_OBJECT) + 0x10000u - 0x23ccu, LISADDI(-0x7ff7, 0x521c));
}

/* PSO3_TLobby_CreateLocalPlayerOffline() (original: 0x800949E8, 147 ins; frame 0x4B0, locals at sp+8, +0x10, +0x18,
 * +0x1C, +0xC8, +0x4A4): when 800C75A8() reports non-zero: creates the local player object for slot
 * r13-0x5BB8 (8011B56C(0xFFFF), 800DBEF4), fills it from lobby+0x3900, copies its 16-byte key into the key
 * table, logs, 800F49B4 and sets state 0x10, then builds the second player of slot 1-id in a stack
 * record. When it reports 0 and the lobby slot equals r13-0x5BAC it does the same for the one slot after
 * copying the record into the record table (0x8049520C + slot*0x43C). */
void port_TLobby_CreateLocalPlayerOffline(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x4b0);
    if ((s32)guest_call(ctx, K_800C75A8) != 0) {
        u32 h = guest_call(ctx, K_8011B56C, 0xFFFFu);
        u32 obj = guest_call(ctx, K_800DBEF4, g_u32(ctx, G_GAME_HUD_SEAT), 0, h);
        guest_call(ctx, K_80091528, obj + PLAYER_LOBBY_REC8, g_u32(ctx, G_NET_OBJECT) + NET_OWN_ID_RECORD);
        vcall0(ctx, obj, 0x20);
        u32 key = vcall0(ctx, obj, 0x30);
        guest_call(ctx, K_8034791C, LOBBY_KEY_TABLE + ((g_u32(ctx, G_GAME_HUD_SEAT) << 4) & 0xFFFFFFF0u), key, 0x10);
        guest_call(ctx, K_800993DC, LISADDI(-0x7fc1, -0x5008), g_u32(ctx, G_GAME_HUD_SEAT));
        guest_call(ctx, K_800F49B4, g_u32(ctx, G_NET_OBJECT));
        g_w32(ctx, G_LOBBY_MENU_STATE_8057C588, 0x10);
        h = guest_call(ctx, K_8011B56C, 0);
        obj = guest_call(ctx, K_800DBEF4, 1u - g_u32(ctx, G_GAME_HUD_SEAT), 4, h);
        if (obj == 0) { port_frame_leave(ctx, 0x4b0); return; }
        guest_call(ctx, K_800D1C00, sp + 0x1c);
        guest_call(ctx, K_800D1714, obj, sp + 0x1c);
        guest_call(ctx, K_80092EA4, sp + 0x1c);
        g_w32(ctx, sp + 0xc8, 0);
        g_w32(ctx, sp + 0x4a4, 0);
        vcall1(ctx, obj, 8, 1);
        const u32 t = guest_call(ctx, K_800DBE08, sp + 0x1c);
        if (t != 0) vcall0(ctx, t, 0x20);
    } else {
        const u32 slot = g_u32(ctx, G_GAME_HUD_SEAT);
        if ((s32)slot == g_s32(ctx, G_HUD_SEAT_OTHER)) {
            guest_call(ctx, K_80029964, LOBBY_REC_TABLE + slot * JOINREC_SIZE, g_u32(ctx, G_NET_OBJECT) + NET_OWN_ID_RECORD);
            guest_call(ctx, K_8009154C, sp + 8);
            guest_call(ctx, K_80091528, sp + 0x10, g_u32(ctx, G_NET_OBJECT) + NET_OWN_ID_RECORD);
            g_w8(ctx, sp + 0x18, g_u32(ctx, G_GAME_HUD_SEAT));
            guest_call(ctx, K_80091488, sp + 8);
            u32 h = guest_call(ctx, K_8011B56C, 0xFFFFu);
            u32 obj = guest_call(ctx, K_800DBEF4, g_u32(ctx, G_GAME_HUD_SEAT), 0, h);
            guest_call(ctx, K_80091528, obj + PLAYER_LOBBY_REC8, g_u32(ctx, G_NET_OBJECT) + NET_OWN_ID_RECORD);
            vcall0(ctx, obj, 0x20);
            u32 key = vcall0(ctx, obj, 0x30);
            guest_call(ctx, K_8034791C, LOBBY_KEY_TABLE + ((g_u32(ctx, G_GAME_HUD_SEAT) << 4) & 0xFFFFFFF0u), key, 0x10);
            guest_call(ctx, K_800993DC, LISADDI(-0x7fc1, -0x5008), g_u32(ctx, G_GAME_HUD_SEAT));
            guest_call(ctx, K_800F49B4, g_u32(ctx, G_NET_OBJECT));
            g_w32(ctx, G_LOBBY_MENU_STATE_8057C588, 0x10);
        }
    }
    port_frame_leave(ctx, 0x4b0);
}

/* Lobby globals at r13+offset (the offset is the enum value; SMALL_DATA adds r13). */
enum {
    LG_TEAM_ARG = -0x5918,
    LG_591C = -0x591c,
    LG_PENDING = -0x5920,
    LG_WIN_MSGBOX = -0x5924,
    LG_5928 = -0x5928,
    LG_592C = -0x592c,
    LG_5930 = -0x5930,
    LG_5934 = -0x5934,
    LG_WIN_TEAMNAME = -0x5938,
    LG_593C = -0x593c,
    LG_5940 = -0x5940,
    LG_5944 = -0x5944,
    LG_WIN_MENU = -0x5948,
    LG_594C = -0x594c,
    LG_5950 = -0x5950,
    LG_5954 = -0x5954,
    LG_WIN_LIST = -0x5958,
    LG_WIN_INFOTEXT = -0x595c,
    LG_5960 = -0x5960,
    LG_596C = -0x596c,
    LG_5970 = -0x5970,
    LG_5974 = -0x5974,
    LG_5978 = -0x5978,
    LG_MENU_MODE = -0x597c,
    LG_5980 = -0x5980,
    LG_5984 = -0x5984,
    LG_LAST_SELECTION = -0x5988,
    LG_598C = -0x598c,
    LG_5990 = -0x5990,
    LG_5994 = -0x5994,
    LG_STATE = -0x5998,
    LG_ACTION = -0x599c,
    LG_59A0 = -0x59a0,
    LG_REC_COUNT = -0x59a2,
    LG_REC_ARG = -0x59a4,
    LG_REFRESHED = -0x59a8,
    LG_59AC = -0x59ac,
    LG_LOBBY = -0x59b0,
};

/* Fields of the lobby object (the pointer in r13-0x59B0) used by the functions below. */
enum {
    LOBBY_PENDING_FLAG = 0x391c,  /* word: 1 while a pending action is being started */
    LOBBY_SHIP_RECS = 0x3da8,     /* ship list records, LOBBY_SHIP_STRIDE bytes each */
    LOBBY_SHIP_STRIDE = 0x1c,
    LOBBY_BOARD_RECS = 0x4ca4,    /* info board records, LOBBY_BOARD_STRIDE bytes each */
    LOBBY_BOARD_TEXT = 0x4ccc,    /* text of an info board record (record + 0x28) */
    LOBBY_BOARD_STRIDE = 0x98,
    INPUT_BUTTONS = 0x20,         /* input global: the button state object */
    INPUT_FLAGS = 0x10,           /* input object: pressed-button flag word (0x400 select, 0x2 cancel) */
};

/* PSO3_Lobby_LoadBurstPlayerList(list, count, a2, id) (original: 0x8009591C, 31 ins): state r13-0x599C = 2,
 * halfword r13-0x59A4 = a2; copies `count` records (0x43C bytes each) from `list` into the record table
 * (80092900(table + n*0x43C, list + n*0x43C)) starting at index r13-0x59A2 (s16), then the count becomes the new
 * r13-0x59A2 and r13-0x5BAC = the 4th argument. */
void port_Lobby_LoadBurstPlayerList(CPUState* ctx) {
    const u32 list = ctx->gpr[3];
    const u32 count = ctx->gpr[4];
    const u32 a2 = ctx->gpr[5];
    const u32 id = ctx->gpr[6];
    const u32 table = LOBBY_REC_TABLE;
    s32 i = g_s16(ctx, SMALL_DATA(LG_REC_COUNT));
    /* remember the action (2 = burst list) and the second argument */
    g_w32(ctx, SMALL_DATA(LG_ACTION), 2);
    u32 off = (u32)i * JOINREC_SIZE;
    g_w16(ctx, SMALL_DATA(LG_REC_ARG), a2);
    /* copy the records one by one into the table, after the ones already there */
    while (i < (s32)((u32)g_s16(ctx, SMALL_DATA(LG_REC_COUNT)) + count)) {
        guest_call(ctx, K_80092900, table + off, list + off);
        i++;
        off += JOINREC_SIZE;
    }
    /* the table now holds `count` records; keep the id for the later CreatePlayers call */
    g_w16(ctx, SMALL_DATA(LG_REC_COUNT), count);
    g_w32(ctx, G_HUD_SEAT_OTHER, id);
}

/* PSO3_TLobby_ResolvePendingAction() (original: 0x80095998, 42 ins): clears r13-0x5920 and runs the action named
 * by r13-0x599C: 1/2 CreatePlayersFromJoinList(table, s16 -0x59A2, s16 -0x59A4, -0x5BAC), 3/4
 * CreateLocalPlayerOffline, 5 80096BCC, 6 80091360. Then clears the action, the two halfwords, and (when the lobby
 * object r13-0x59B0 exists) its word +0x391C and runs 800C8CD4. */
void port_TLobby_ResolvePendingAction(CPUState* ctx) {
    g_w32(ctx, SMALL_DATA(LG_PENDING), 0);
    /* run the action that was waiting */
    switch (g_s32(ctx, SMALL_DATA(LG_ACTION))) {
        case 1: case 2:
            guest_call(ctx, K_8009455C, LOBBY_REC_TABLE, (u32)g_s16(ctx, SMALL_DATA(LG_REC_COUNT)), (u32)g_s16(ctx, SMALL_DATA(LG_REC_ARG)),
                       g_u32(ctx, G_HUD_SEAT_OTHER));
            break;
        case 3: case 4: guest_call(ctx, K_800949E8, 0); break;
        case 5: guest_call(ctx, K_80096BCC, 0); break;
        case 6: guest_call(ctx, K_80091360, 0); break;
        default: ctx->gpr[3] = 0; break;
    }
    /* action done: reset it and its arguments */
    const u32 lobby = g_u32(ctx, SMALL_DATA(LG_LOBBY));
    g_w32(ctx, SMALL_DATA(LG_ACTION), 0);
    g_w16(ctx, SMALL_DATA(LG_REC_COUNT), 0);
    g_w16(ctx, SMALL_DATA(LG_REC_ARG), 0);
    ctx->gpr[3] = lobby;
    if (lobby != 0) {
        /* tell the lobby the pending action is over */
        g_w32(ctx, lobby + LOBBY_PENDING_FLAG, 0);
        guest_call(ctx, K_800C8CD4, lobby);
    }
}

/* PSO3_TLobby_BeginPendingAction(flag) (original: 0x80095A40, 27 ins): 800C8DBC(flag), sets the lobby word +0x391C = 1
 * and r13-0x5920 = 1; when the lobby state r13-0x5998 is 0xD it becomes 0x18 with action r13-0x599C = 5; when
 * flag == 0 clears r13-0x5950 and r13-0x5954. */
void port_TLobby_BeginPendingAction(CPUState* ctx) {
    const u32 flag = ctx->gpr[3];
    /* mark the lobby as busy and the action as pending */
    guest_call(ctx, K_800C8DBC, flag);
    const u32 lobby = g_u32(ctx, SMALL_DATA(LG_LOBBY));
    g_w32(ctx, lobby + LOBBY_PENDING_FLAG, 1);
    g_w32(ctx, SMALL_DATA(LG_PENDING), 1);
    u32 r3 = lobby;
    /* lobby state 0xD (waiting) turns into 0x18 with action 5 */
    if (g_s32(ctx, SMALL_DATA(LG_STATE)) == 0xd) {
        g_w32(ctx, SMALL_DATA(LG_ACTION), 5);
        g_w32(ctx, SMALL_DATA(LG_STATE), 0x18);
        r3 = 5;
    }
    if ((s32)flag == 0) {
        g_w32(ctx, SMALL_DATA(LG_5950), 0);
        g_w32(ctx, SMALL_DATA(LG_5954), 0);
    }
    ctx->gpr[3] = r3;
}

/* PSO3_TLobby_Dtor(this, flags) (original: 0x80095C48, 48 ins): if this != 0: set the vtable (0x80446B5C), run
 * 80095AAC(this), reset all lobby globals at r13-0x59B0..-0x5918 (the flags -0x5994 and -0x5970 become 1, the
 * rest 0), run 80134944(this, 0) and free the object when flags > 0. Returns this. */
void port_TLobby_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 flags = ctx->gpr[4];
    if (self != 0) {
        g_w32(ctx, self + OBJ_VTABLE, LISADDI(-0x7fbc, 0x6b5c));
        /* tear down the battle objects, then reset every lobby global */
        guest_call(ctx, K_80095AAC, self);
        g_w32(ctx, SMALL_DATA(LG_LOBBY), 0);
        g_w32(ctx, SMALL_DATA(LG_59AC), 0);
        g_w32(ctx, SMALL_DATA(LG_REFRESHED), 0);
        g_w16(ctx, SMALL_DATA(LG_REC_ARG), 0);
        g_w16(ctx, SMALL_DATA(LG_REC_COUNT), 0);
        g_w16(ctx, SMALL_DATA(LG_59A0), 0);
        g_w32(ctx, SMALL_DATA(LG_ACTION), 0);
        g_w32(ctx, SMALL_DATA(LG_STATE), 0);
        g_w32(ctx, SMALL_DATA(LG_5994), 1);
        g_w32(ctx, SMALL_DATA(LG_5990), 0);
        g_w32(ctx, SMALL_DATA(LG_598C), 0);
        g_w32(ctx, SMALL_DATA(LG_LAST_SELECTION), 0);
        g_w32(ctx, SMALL_DATA(LG_5984), 0);
        g_w32(ctx, SMALL_DATA(LG_5980), 0);
        g_w32(ctx, SMALL_DATA(LG_MENU_MODE), 0);
        g_w32(ctx, SMALL_DATA(LG_5978), 0);
        g_w32(ctx, SMALL_DATA(LG_5974), 0);
        g_w32(ctx, SMALL_DATA(LG_5970), 1);
        g_w32(ctx, SMALL_DATA(LG_596C), 0);
        g_w32(ctx, SMALL_DATA(LG_PENDING), 0);
        g_w32(ctx, SMALL_DATA(LG_591C), 0);
        g_w32(ctx, SMALL_DATA(LG_TEAM_ARG), 0);
        /* run the base destructor and free the object when asked to */
        guest_call(ctx, K_80134944, self, 0);
        if ((s16)flags > 0) guest_call(ctx, K_801344EC, self);
    }
    ctx->gpr[3] = self;
}

/* PSO3_TLobby_RefreshLocalPlayerStatus() (original: 0x80095DFC, 14 ins): when 800D7910(r13-0x5BB8) finds the local
 * player object it runs 800D44C4; then 801556BC(r13-0x5BB8). */
void port_TLobby_RefreshLocalPlayerStatus(CPUState* ctx) {
    const u32 r = guest_call(ctx, K_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
    if (r != 0) guest_call(ctx, K_800D44C4, r);
    guest_call(ctx, K_801556BC, g_u32(ctx, G_GAME_HUD_SEAT));
}

/* PSO3_Lobby_RefreshAndChange(arg) (original: 0x8009655C, 18 ins): r13-0x59A8 = 1, RefreshLocalPlayerStatus,
 * 800F55E0(lobby r13-0x59B0, arg), state r13-0x5998 = 0x14. */
void port_Lobby_RefreshAndChange(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    /* mark the status refreshed, then tell the server about the lobby change */
    g_w32(ctx, SMALL_DATA(LG_REFRESHED), 1);
    guest_call(ctx, K_80095DFC);
    guest_call(ctx, K_800F55E0, g_u32(ctx, SMALL_DATA(LG_LOBBY)), arg);
    g_w32(ctx, SMALL_DATA(LG_STATE), 0x14);
}

/* PSO3_TLobby_CloseMenus() (original: 0x800965A4, 11 ins): 80097064(), RefreshLocalPlayerStatus, state r13-0x5998 = 0x13. */
void port_TLobby_CloseMenus(CPUState* ctx) {
    guest_call(ctx, K_80097064);
    guest_call(ctx, K_80095DFC);
    g_w32(ctx, SMALL_DATA(LG_STATE), 0x13);
}

/* PSO3_TLobby_OpenMakeTeam(mode) (original: 0x8009692C, 43 ins): 8009882C(mode), deletes the windows in
 * r13-0x5948, -0x5944 and -0x592C (8014EA58, then clears them), creates the make-team window object
 * (80134514(0x3C), then 8016B4BC(obj, r13-0x5918, mode)) into r13-0x5938 and sets the state r13-0x5998 to 0xB
 * (0x25 when mode == 3). */
void port_TLobby_OpenMakeTeam(CPUState* ctx) {
    const u32 mode = ctx->gpr[3];
    /* end any pending battle transition before opening the window */
    guest_call(ctx, K_8009882C, mode);
    static const s16 slots[3] = { LG_WIN_MENU, LG_5944, LG_592C };
    for (int k = 0; k < 3; k++) {
        const u32 w = g_u32(ctx, SMALL_DATA(slots[k]));
        if (w != 0) {
            guest_call(ctx, K_8014EA58, w);
            g_w32(ctx, SMALL_DATA(slots[k]), 0);
        }
    }
    /* allocate and construct the make-team window (0x3C bytes) */
    u32 r = guest_call(ctx, K_80134514, 0x3c);
    if (r != 0) r = guest_call(ctx, K_8016B4BC, r, g_u32(ctx, SMALL_DATA(LG_TEAM_ARG)), mode);
    g_w32(ctx, SMALL_DATA(LG_WIN_TEAMNAME), r);
    g_w32(ctx, SMALL_DATA(LG_STATE), (s32)mode == 3 ? 0x25u : 0xbu);
}

/* PSO3_Lobby_BuildMenuWidget_0xcf() (original: 0x80096C90, 113 ins): 800988D8(3), looks up widget 0xC0 and builds
 * the menu list window (8016C7E0 with 2, 3 or 6 depending on r13-0x597C < 0xD / < 0xF / else), stored in
 * r13-0x5948, adds the text entries (80099390(id) as text, 8016C62C(window, text, 6, index)): ids 0x35,0x36 for the
 * first form; 0x35,0x36,0x47(idx 3) for the second; 0x35,0x52,0x53,0x55,0x56,0x36 for the third. Then
 * 8016C090/8016BD60/800960F4 on it, RefreshLocalPlayerStatus and state r13-0x5998 = 3. */
void port_Lobby_BuildMenuWidget_0xcf(CPUState* ctx) {
    guest_call(ctx, K_800988D8, 3);
    /* the menu window goes at widget 0xC0 */
    u32 w = guest_call(ctx, K_UiLayout_GetWidgetPos, 0xc0);
    const s32 mode = g_s32(ctx, SMALL_DATA(LG_MENU_MODE));
    static const u8 idsA[2] = { 0x35, 0x36 }, idxA[2] = { 0, 1 };
    static const u8 idsB[3] = { 0x35, 0x36, 0x47 }, idxB[3] = { 0, 1, 3 };
    static const u8 idsC[6] = { 0x35, 0x52, 0x53, 0x55, 0x56, 0x36 }, idxC[6] = { 0, 4, 5, 6, 7, 1 };
    const u8* ids; const u8* idx; int n; u32 kind;
    if (mode < 0xd) { kind = 2; ids = idsA; idx = idxA; n = 2; }
    else if (mode < 0xf) { kind = 3; ids = idsB; idx = idxB; n = 3; }
    else { kind = 6; ids = idsC; idx = idxC; n = 6; }
    w = guest_call(ctx, K_8016C7E0, w, kind);
    g_w32(ctx, SMALL_DATA(LG_WIN_MENU), w);
    /* add the text entries */
    for (int k = 0; k < n; k++) {
        const u32 text = guest_call(ctx, K_80099390, ids[k]);
        guest_call(ctx, K_8016C62C, g_u32(ctx, SMALL_DATA(LG_WIN_MENU)), text, 6, idx[k]);
    }
    guest_call(ctx, K_8016C090, g_u32(ctx, SMALL_DATA(LG_WIN_MENU)));
    guest_call(ctx, K_8016BD60, g_u32(ctx, SMALL_DATA(LG_WIN_MENU)));
    guest_call(ctx, K_800960F4, g_u32(ctx, SMALL_DATA(LG_WIN_MENU)));
    guest_call(ctx, K_80095DFC);
    g_w32(ctx, SMALL_DATA(LG_STATE), 3);
}

/* PSO3_TLobby_CloseAllWindows() (original: 0x80096ED8, 99 ins): for each lobby window pointer slot in order
 * r13-0x592C, -0x5930, -0x5960, -0x595C, -0x5958, -0x5950, -0x594C, -0x5948, -0x5944, -0x5940 (8014EA58),
 * -0x593C (8019471C), -0x5938, -0x5934, -0x5924, -0x5928 (80017B74): if set, delete it and clear the slot.
 * Then state r13-0x5998 = 0xF. */
void port_TLobby_CloseAllWindows(CPUState* ctx) {
    static const struct { s16 off; u8 fn; } t[] = {
        { LG_592C, 0 }, { LG_5930, 0 }, { LG_5960, 0 }, { LG_WIN_INFOTEXT, 0 }, { LG_WIN_LIST, 0 }, { LG_5950, 0 },
        { LG_594C, 0 }, { LG_WIN_MENU, 0 }, { LG_5944, 0 }, { LG_5940, 0 }, { LG_593C, 1 }, { LG_WIN_TEAMNAME, 2 },
        { LG_5934, 2 }, { LG_WIN_MSGBOX, 2 }, { LG_5928, 2 },
    };
    static const u32 fns[3] = { PSO3_Window_Close, PSO3_UIObject_DeleteWrap, PSO3_UIObject_MarkForDelete_80017B74 };
    for (unsigned k = 0; k < sizeof(t) / sizeof(t[0]); k++) {
        const u32 w = g_u32(ctx, SMALL_DATA(t[k].off));
        if (w != 0) {
            guest_call(ctx, fns[t[k].fn], w);
            g_w32(ctx, SMALL_DATA(t[k].off), 0);
        }
    }
    /* state 0xF: windows closed */
    g_w32(ctx, SMALL_DATA(LG_STATE), 0xf);
}

/* PSO3_TLobby_MessageBox_WaitClose() (original: 0x8009787C, 27 ins): when the message box (r13-0x5924) exists: if the
 * input object at 0x804A2938 reports button 0xE (800CA65C) the box is deleted (801B3140), the slot cleared and
 * CloseAllWindows, 800C9EF4 and 800F2EA8(lobby) run; with no message box 80097064() runs. */
void port_TLobby_MessageBox_WaitClose(CPUState* ctx) {
    if (g_u32(ctx, SMALL_DATA(LG_WIN_MSGBOX)) != 0) {
        const u32 r = guest_call(ctx, K_800CA65C, INPUT_GLOBAL + INPUT_BUTTONS, 0xe);
        if (r != 0) {
            guest_call(ctx, K_801B3140, g_u32(ctx, SMALL_DATA(LG_WIN_MSGBOX)));
            g_w32(ctx, SMALL_DATA(LG_WIN_MSGBOX), 0);
            guest_call(ctx, K_LobbyCloseAllWindows);
            guest_call(ctx, K_800C9EF4);
            guest_call(ctx, K_800F2EA8, g_u32(ctx, SMALL_DATA(LG_LOBBY)));
        }
    } else {
        guest_call(ctx, K_80097064);
    }
}

/* PSO3_TLobby_InfoText2_WaitClose() (original: 0x800979A0, 46 ins): when the info text window (r13-0x595C) exists:
 * button 4 pressed -> if 8016F8D4(window) is 0 then 8016F978(window), else delete the window, clear the slot and
 * 80097064(); otherwise button 2 pressed -> delete the window, clear the slot, 80097064(). With no window
 * 80097064(). Always ends with 800C9EF4(). */
void port_TLobby_InfoText2_WaitClose(CPUState* ctx) {
    if (g_u32(ctx, SMALL_DATA(LG_WIN_INFOTEXT)) != 0) {
        const u32 in = INPUT_GLOBAL + INPUT_BUTTONS;
        if (guest_call(ctx, K_800CA65C, in, 4) != 0) {
            if (guest_call(ctx, K_8016F8D4, g_u32(ctx, SMALL_DATA(LG_WIN_INFOTEXT))) == 0) {
                guest_call(ctx, K_8016F978, g_u32(ctx, SMALL_DATA(LG_WIN_INFOTEXT)));
            } else {
                guest_call(ctx, K_8014EA58, g_u32(ctx, SMALL_DATA(LG_WIN_INFOTEXT)));
                g_w32(ctx, SMALL_DATA(LG_WIN_INFOTEXT), 0);
                guest_call(ctx, K_80097064);
            }
        } else if (guest_call(ctx, K_800CA65C, in, 2) != 0) {
            guest_call(ctx, K_8014EA58, g_u32(ctx, SMALL_DATA(LG_WIN_INFOTEXT)));
            g_w32(ctx, SMALL_DATA(LG_WIN_INFOTEXT), 0);
            guest_call(ctx, K_80097064);
        }
    } else {
        guest_call(ctx, K_80097064);
    }
    guest_call(ctx, K_800C9EF4);
}

/* PSO3_TLobby_Menu_InfoBoardList() (original: 0x80097A58, 100 ins; frame 0x50, records at sp+0x24 and sp+8): the
 * info board list window (r13-0x5958): when 80097478 says an entry was chosen the window is deleted and the chosen
 * record (index 8016D1F8, 0x98 bytes each at lobby+0x4CA4) is copied (80097BE8 init, 80029964 copy) and sent with
 * 800F5FD8; otherwise the highlighted entry's text is refreshed in r13-0x595C (8017017C, 8016F978), and the
 * select / cancel bits (0x400, 0x2) of the input flags decide whether the record is sent (800F5C1C) or the
 * list is closed (8014EA58 / 800967BC). */
void port_TLobby_Menu_InfoBoardList(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x50);
    if (g_u32(ctx, SMALL_DATA(LG_WIN_LIST)) == 0) { port_frame_leave(ctx, 0x50); return; }
    if (guest_call(ctx, K_80097478, g_u32(ctx, SMALL_DATA(LG_WIN_LIST))) != 0   /* r3 = the window (lwz r3,-0x5958(r13)) */) {
        /* a record was chosen: take its index, delete the list and send the record */
        const u32 sel = guest_call(ctx, K_8016D1F8, g_u32(ctx, SMALL_DATA(LG_WIN_LIST)));
        guest_call(ctx, K_8014EA58, g_u32(ctx, SMALL_DATA(LG_WIN_LIST)));
        g_w32(ctx, SMALL_DATA(LG_WIN_LIST), 0);
        guest_call(ctx, K_80097BE8, sp + 0x24);
        guest_call(ctx, K_80029964, sp + 0x24, g_u32(ctx, SMALL_DATA(LG_LOBBY)) + sel * LOBBY_BOARD_STRIDE + LOBBY_BOARD_RECS);
        guest_call(ctx, K_800F5FD8, g_u32(ctx, SMALL_DATA(LG_LOBBY)), sp + 0x24, GUEST_R2 - 0x6e70u, GUEST_R2 - 0x6e70u);
        const u32 w = g_u32(ctx, SMALL_DATA(LG_5960));
        if (w != 0) {
            guest_call(ctx, K_8014EA58, w);
            g_w32(ctx, SMALL_DATA(LG_5960), 0);
        }
        guest_call(ctx, K_80097064);
        port_frame_leave(ctx, 0x50);
        return;
    }
    if (g_u32(ctx, SMALL_DATA(LG_WIN_INFOTEXT)) != 0) {
        const u32 sel = guest_call(ctx, K_8016D1F8, g_u32(ctx, SMALL_DATA(LG_WIN_LIST)));
        if ((s32)sel != g_s32(ctx, SMALL_DATA(LG_LAST_SELECTION))) {
            guest_call(ctx, K_TWindow_AddLine, g_u32(ctx, SMALL_DATA(LG_WIN_INFOTEXT)), g_u32(ctx, SMALL_DATA(LG_LOBBY)) + sel * LOBBY_BOARD_STRIDE + LOBBY_BOARD_TEXT, 3);
            guest_call(ctx, K_8016F978, g_u32(ctx, SMALL_DATA(LG_WIN_INFOTEXT)));
            const u32 w = g_u32(ctx, SMALL_DATA(LG_5960));
            if (w != 0) {
                guest_call(ctx, K_8014EA58, w);
                g_w32(ctx, SMALL_DATA(LG_5960), 0);
            }
            g_w32(ctx, SMALL_DATA(LG_LAST_SELECTION), sel);
            port_frame_leave(ctx, 0x50);
            return;
        }
    }
    /* no entry chosen: the pressed buttons decide (select sends the record, cancel closes) */
    const u32 flags = g_u32(ctx, g_u32(ctx, INPUT_GLOBAL) + INPUT_FLAGS);
    if (flags & 0x400u) {
        const u32 sel = guest_call(ctx, K_8016D1F8, g_u32(ctx, SMALL_DATA(LG_WIN_LIST)));
        guest_call(ctx, K_80097BE8, sp + 8);
        guest_call(ctx, K_80029964, sp + 8, g_u32(ctx, SMALL_DATA(LG_LOBBY)) + sel * LOBBY_BOARD_STRIDE + LOBBY_BOARD_RECS);
        guest_call(ctx, K_800F5C1C, g_u32(ctx, SMALL_DATA(LG_LOBBY)), sp + 8);
    } else if (flags & 0x2u) {
        const u32 w = g_u32(ctx, SMALL_DATA(LG_5960));
        if (w != 0) {
            guest_call(ctx, K_8014EA58, w);
            g_w32(ctx, SMALL_DATA(LG_5960), 0);
        } else {
            guest_call(ctx, K_800967BC);
        }
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_TLobby_Menu_TeamNameSubmit(this) (original: 0x80097E14, 58 ins): the team name entry window (r13-0x5938):
 * if 8009752C says it was confirmed it reads the two values from the window (8016AAC4, 8016AAB0), runs the
 * 80097F0C / 8016AA6C / 80097F04 / 80097EFC accessors and the 8016AA5C result, then sends the team: 800F125C
 * (state 0xB) or 800F211C(lobby, this+0x1C, a, b); then CloseAllWindows. A missing first value calls 80097064.
 * If not confirmed, 80097520 (cancel) decides whether 80097064 runs. */
void port_TLobby_Menu_TeamNameSubmit(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 win0 = g_u32(ctx, SMALL_DATA(LG_WIN_TEAMNAME));
    if (win0 == 0) return;
    if (guest_call(ctx, K_8009752C, win0) != 0) {
        const u32 a = guest_call(ctx, K_8016AAC4, g_u32(ctx, SMALL_DATA(LG_WIN_TEAMNAME)));
        if (a == 0) { guest_call(ctx, K_80097064); return; }
        const u32 b = guest_call(ctx, K_8016AAB0, g_u32(ctx, SMALL_DATA(LG_WIN_TEAMNAME)));
        guest_call(ctx, K_80097F0C, g_u32(ctx, SMALL_DATA(LG_WIN_TEAMNAME)));
        guest_call(ctx, K_8016AA6C, g_u32(ctx, SMALL_DATA(LG_WIN_TEAMNAME)));
        guest_call(ctx, K_80097F04, g_u32(ctx, SMALL_DATA(LG_WIN_TEAMNAME)));
        guest_call(ctx, K_80097EFC, g_u32(ctx, SMALL_DATA(LG_WIN_TEAMNAME)));
        const u32 c = guest_call(ctx, K_8016AA5C, g_u32(ctx, SMALL_DATA(LG_WIN_TEAMNAME)));
        if (g_s32(ctx, SMALL_DATA(LG_STATE)) == 0xb) {
            guest_call(ctx, K_800F125C, g_u32(ctx, SMALL_DATA(LG_LOBBY)), a, b, c);
        } else {
            guest_call(ctx, K_800F211C, g_u32(ctx, SMALL_DATA(LG_LOBBY)), self + 0x1c, a, b);
        }
        guest_call(ctx, K_LobbyCloseAllWindows);
    } else {
        if (guest_call(ctx, K_80097520, g_u32(ctx, SMALL_DATA(LG_WIN_TEAMNAME))) != 0) guest_call(ctx, K_80097064);
    }
}

/* PSO3_TLobby_Menu_ShipJump() (original: 0x800980E4, 46 ins): the ship list window (r13-0x5958): when 80097478
 * says an entry was chosen, delete the window, clear the slot and send the jump (800F5FD8 with the record at
 * lobby+0x3DA8 + index*0x1C), then CloseMenus; otherwise, if bit 0x400 of the input flags is set, 800F5C1C with
 * the record of the highlighted entry. */
void port_TLobby_Menu_ShipJump(CPUState* ctx) {
    if (g_u32(ctx, SMALL_DATA(LG_WIN_LIST)) == 0) return;
    if (guest_call(ctx, K_80097478, g_u32(ctx, SMALL_DATA(LG_WIN_LIST))) != 0   /* r3 = the window (lwz r3,-0x5958(r13)) */) {
        const u32 sel = guest_call(ctx, K_8016D1F8, g_u32(ctx, SMALL_DATA(LG_WIN_LIST)));
        guest_call(ctx, K_8014EA58, g_u32(ctx, SMALL_DATA(LG_WIN_LIST)));
        g_w32(ctx, SMALL_DATA(LG_WIN_LIST), 0);
        guest_call(ctx, K_800F5FD8, g_u32(ctx, SMALL_DATA(LG_LOBBY)), g_u32(ctx, SMALL_DATA(LG_LOBBY)) + sel * LOBBY_SHIP_STRIDE + LOBBY_SHIP_RECS,
                   LISADDI(-0x7fc1, -0x4dcc), GUEST_R2 - 0x6e70u);
        guest_call(ctx, K_800965A4);
    } else if (g_u32(ctx, g_u32(ctx, INPUT_GLOBAL) + INPUT_FLAGS) & 0x400u) {
        const u32 sel = guest_call(ctx, K_8016D1F8, g_u32(ctx, SMALL_DATA(LG_WIN_LIST)));
        const u32 lobby = g_u32(ctx, SMALL_DATA(LG_LOBBY));
        guest_call(ctx, K_800F5C1C, lobby, lobby + sel * LOBBY_SHIP_STRIDE + LOBBY_SHIP_RECS);
    }
}
