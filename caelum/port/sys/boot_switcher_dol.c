/* rp1a.c - readable ports of region-specific functions (they differ between the PAL, USA and Japan discs;
 * these are the PAL bodies).
 *
 *   0x8002ABD0  PSO3_MemCardError_ShowBlocking      memory-card error box, shown for ~30 frames (blocking)
 *   0x8002D358  PSO3_OpenSystemManual               boot the browser on the system manual
 *   0x8002D398  PSO3_BootSwitcher_OpenConfigPage    boot the browser on the config / licence page
 *   0x8002D520  PSO3_BootSwitcherDol                load switcher.dol and boot it with a browser URL
 *   0x8002D5D4  PSO3_BootSwitcherDol_Thunk          pick the browser start page, then boot switcher.dol
 *   0x8004C468  PSO3_Global_Set4fe8                 store one global word
 *   0x8009404C  PSO3_Net_Cmd_BurstOverwritePlayer   lobby command: a player (re)joins a running lobby slot
 */
#include "port.h"

/* ---- small-data globals (r13 = 0x80581F20) ---- */
static const u32 G_LobbyState       = G_LOBBY_MENU_STATE_8057C588;  /* s32 lobby / menu state; 0x0F and 0x10 accept a burst join */
static const u32 G_BurstArg5994     = G_SD_NET_SEND_MODE;  /* u32 third argument of the burst command */
static const u32 G_EventSlot        = G_HUD_SEAT_OTHER;  /* s32 the slot that runs the burst ("event" player) */
static const u32 G_MySlot           = G_GAME_HUD_SEAT;  /* s32 our own lobby slot */
static const u32 G_LobbyWindow      = SMALL_DATA(-0x5950);  /* u32 -> the lobby message window */
static const u32 G_NetHandle        = G_NET_OBJECT;  /* u32 -> the network session block (+0x3900: our 8-byte id record) */
static const u32 G_UdpList          = G_SD_UDP_LIST;  /* u32 -> the UDP peer manager (+0x14: first peer node) */
static const u32 G_SideFlags        = G_SHOP_SEAT_STATES;  /* u8[12] per-slot side byte sent in the answer packet */
static const u32 G_SlotObjCreated   = G_SC_OWNED_FLAGS;  /* u8[12] set to 1 when the slot's player object is (re)built */
static const u32 G_SwitcherBuffer   = G_SYSINIT_HEAP_BUF_80000;  /* u32 -> the buffer switcher.dol is loaded into */
static const u32 G_Global4fe8       = SMALL_DATA(-0x4FE8);  /* u32 a global flag (set by PSO3_Global_Set4fe8) */
static const u32 G_ErrBoxInitA      = SMALL_DATA(-0x5D24);  /* s8 "static position A computed" guard */
static const u32 G_ErrBoxInitB      = SMALL_DATA(-0x5D1C);  /* s8 "static x B computed" guard */
static const u32 G_ErrBoxXB         = SMALL_DATA(-0x5D20);  /* f32 static x B */
static const u32 G_CameraObj        = G_GAME_CAMERA_OBJ;  /* u32 -> the camera object, or 0 */

/* ---- float constants (r2 = 0x80587340) ---- */
static const u32 C_ErrBoxPadX       = CONST_POOL(-0x7CC8);  /* f32 20.0 */
static const u32 C_ErrBoxPadY       = CONST_POOL(-0x7CC4);  /* f32 10.0 */
static const u32 C_ErrBoxInsetB     = CONST_POOL(-0x7CC0);  /* f32 40.0 */
static const u32 C_ErrBoxPriority   = CONST_POOL(-0x7CBC);  /* f32 -100.0 */
static const u32 C_ErrBoxFrames     = CONST_POOL(-0x7CB8);  /* f32 30.0 - frames the box stays up */

/* ---- data in the DOL ---- */
static const u32 D_ErrBoxPos        = 0x803E73F8u;   /* f32[2] window position (46, 131) */
static const u32 D_ErrBoxSize       = 0x803E7400u;   /* f32[2] window size (548, 220) */
static const u32 D_IntToFloatBias   = 0x803E7420u;   /* f64 2^52 + 2^31 (the int -> float bias) */
static const u32 D_ErrBoxStaticA    = 0x80435AB4u;   /* f32[2] static position A written once */
static const u32 S_SwitcherDol      = 0x803E7718u;   /* "switcher.dol" */
static const u32 S_ManualUrl        = 0x803E76FCu;   /* "file:/manual/manual.html" */
static const u32 T_ConfigOrLicence  = 0x80435B04u;   /* char*[2]: config.htm, license.htm */
static const u32 T_SonicStartPage   = 0x80435AF8u;   /* char*[3]: index.html, config.htm, config.htm */
static const u32 S_UdpClose         = 0x803EB124u;   /* "udp close %d %d.%d.%d.%d" (debug text) */
static const u32 S_DeletePlayer     = 0x803EB018u;   /* "delete player %d" (debug text) */
static const u32 S_BurstPlayer      = 0x803EB02Cu;   /* "burst player %d" (debug text) */
static const u32 D_ObjRoot          = G_GAME_SPECIALCAM_OBJ;   /* the scene object list root */
static const u32 D_SlotHeaders      = G_SESSION_BASE + 0x4158u; /* 0x20-byte per-slot headers: +0 8-byte rec, +8 id, +0xC slot, +0x10 name[16] */
static const u32 D_SlotPresent      = G_SESSION_BASE + 0x4148u; /* u32[12] slot present flags */
static const u32 D_RosterA          = G_SESSION_BASE + 0xCu;    /* 0x43C-byte roster entries (no local player object) */
static const u32 D_MsgBuffer        = G_SESSION_BASE + 0x42D8u; /* the "player joined" text */
static const u32 D_RosterB          = G_HUMOR_BATTLE_PLAYERS;   /* 0x43C-byte roster entries (with player object) */
static const u32 D_LobbyPlayerRecs  = G_SYNC_RECORDS;   /* 0x48C-byte lobby player records */

/* ---- callees ---- */
static const u32 F_TWindowMessage_New       = PSO3_TWindowMessage_New;
static const u32 F_Text_GetString           = PSO3_Text_GetString_8008DBDC;
static const u32 F_TWindow_AddLine          = PSO3_TWindow_AddLine;
static const u32 F_TWindowBase_SetPriority  = PSO3_TWindowBase_SetPriorityAndReinsert;
static const u32 F_TWindow_ResetLines       = PSO3_TWindow_ResetLines;
static const u32 F_Scene_GetCurrent         = PSO3_Scene_GetCurrent_8000E9C8;
static const u32 F_TLobby_BeginPending      = PSO3_TLobby_BeginPendingAction;
static const u32 F_TLobby_ResolvePending    = PSO3_TLobby_ResolvePendingAction;
static const u32 F_Nj_ApplyViewport         = PSO3_Nj_ApplyViewport_8038B558;
static const u32 F_Pad_Update               = PSO3_Pad_Update_800C97E8;
static const u32 F_TCameraCtrl_ApplyLookAt  = PSO3_TCameraCtrl_ApplyLookAt;
static const u32 F_ObjList_Draw             = PSO3_ObjList_Draw_80133834;
static const u32 F_Loader_WaitIdleFrames    = PSO3_Loader_WaitIdleFrames;
static const u32 F_Disc_PollError           = PSO3_Disc_PollError_800C96DC;
static const u32 F_Frame_End                = PSO3_Frame_End_800FC81C;
static const u32 F_MZ_SetSharedMode         = 0x803E06F8u;  /* unnamed: shared mem +8 = r3 (0 ok, -1 not open) */
static const u32 F_MZ_SetLaunchArgs         = 0x803E07E0u;  /* unnamed: copy (buf, len <= 0x800) to shared mem */
static const u32 F_MZ_CheckSharedMem        = SDK_MZ_CheckSharedMem;
static const u32 F_MZ_LaunchBrowser         = SDK_MZ_LaunchBrowser;
static const u32 F_Exi_IsDeviceKind         = PSO3_Exi_IsDeviceKind;
static const u32 F_File_GetSize             = PSO3_File_GetSize_8004D4B4;
static const u32 F_File_Read                = PSO3_File_Read_8004D528;
static const u32 F_DiscError_ConfigureLang  = PSO3_DiscError_ConfigureLanguage;
static const u32 F_VISetBlack               = SDK_VISetBlack;
static const u32 F_VIFlush                  = SDK_VIFlush;
static const u32 F_VIWaitForRetrace         = SDK_VIWaitForRetrace;
static const u32 F_GXDrawDone               = SDK_GXDrawDone;
static const u32 F_memset                   = SDK_memset;
static const u32 F_strcpy                   = SDK_strcpy;
static const u32 F_strlen                   = SDK_strlen;
static const u32 F_BootSwitcherDol          = PSO3_BootSwitcherDol;
static const u32 F_LobbyRec_Copy            = PSO3_LobbyRec_Copy;
static const u32 F_LobbyRec_Free            = PSO3_SysFree_Thunk11;
static const u32 F_PlayerBattleCtx_Create   = PSO3_PlayerBattleCtx_Create;
static const u32 F_PlayerBattleCtx_Fill     = PSO3_PlayerBattleCtx_FillFromIdentity;
static const u32 F_Copy8Bytes               = PSO3_Copy8Bytes;
static const u32 F_strncpy                  = SDK_strncpy;
static const u32 F_Text_GetGroup6_Thunk     = PSO3_Text_GetGroup6_Thunk;
static const u32 F_sprintf                  = SDK_sprintf;
static const u32 F_Window_BuildMessage      = PSO3_Window_BuildMessageWithLayout;
static const u32 F_UIObject_ParentToMain    = PSO3_UIObject_ParentToMainCtrl;
static const u32 F_ObjList_PreUpdate_Stub   = PSO3_ObjList_PreUpdate_Stub_80133498;
static const u32 F_ObjLayer5070_Update      = PSO3_ObjLayer5070_UpdateLocked;
static const u32 F_ObjList_Present          = PSO3_ObjList_Present_80133440;
static const u32 F_Flags4_Toggle8_Thunk     = PSO3_Flags4_Toggle8_Thunk;
static const u32 F_TObjPlayer_GetBySlot     = PSO3_TObjPlayer_GetBySlot_800D7910;
static const u32 F_DebugPrint               = PSO3_Nop2;  /* PSO3_Nop2: a variadic debug print, compiled out */
static const u32 F_Net_SendToPlayerOrLoop   = PSO3_Net_SendToPlayerOrLoopbackWithSwap;
static const u32 F_Str_CopyN4               = PSO3_Str_CopyN4;
static const u32 F_GetGlobalByte6CC8_ThunkK = PSO3_GetGlobalByte6CC8_ThunkK;
static const u32 F_Rec8_Copy                = PSO3_Rec8_Copy;
static const u32 F_Net_SendPacketTraced4    = PSO3_Net_SendPacketTraced_Thunk4;
static const u32 F_GetCurrentIdentity       = PSO3_GetCurrentIdentity_8011B56C;
static const u32 F_Battle_SetPlayerName     = PSO3_Battle_SetPlayerName;
static const u32 F_GetGlobalByte6CC8Via     = PSO3_GetGlobalByte6CC8ViaThunk;
static const u32 F_Net_PrepareAndSend       = PSO3_Net_PrepareAndSend;
static const u32 F_Battle_SendLocalRating   = PSO3_Battle_SendLocalRating;
static const u32 F_LobbyPlayerRec_FromPlayer= PSO3_LobbyPlayerRec_ConstructFromPlayer;
static const u32 F_TObjPlayer_Create        = PSO3_TObjPlayer_Create;
static const u32 F_Stub_Nop_EO              = PSO3_Stub_Nop_EO;
static const u32 F_PlayerRoster_CopyEntry   = PSO3_PlayerRoster_CopyEntry;
static const u32 F_TObjPlayer_BuildLobbyRec = PSO3_TObjPlayer_BuildLobbyRec;
static const u32 F_LobbyPlayerRec_ByteSwap  = PSO3_LobbyPlayerRec_ByteSwap;
static const u32 F_memmove                  = SDK_memmove;
static const u32 F_Record_InitKind72        = PSO3_Record_InitKind72;
static const u32 F_Net_SendViaDispatch13    = PSO3_Net_SendViaDispatch_Thunk13;

/* objects with a vtable: +0x18 -> vtable; slot +8 = destroy(self, flags), slot +0x20 = activate(self) */
enum { OBJ_VTABLE = 0x18, VT_DESTROY = 0x08, VT_ACTIVATE = 0x20 };

static f64 rp1a_lfs(CPUState* ctx, u32 a) { return (f64)g_f32(ctx, a); }
static void rp1a_stfs(CPUState* ctx, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(ctx, a, x.u); }
static f64 rp1a_lfd(CPUState* ctx, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}
static void set_fpr(CPUState* ctx, f64 v) { ctx->fpr[1] = v; ctx->ps1[1] = v; }
static u32 rp1a_vcall(CPUState* ctx, u32 obj, u32 slot_off, int with_r4, u32 r4) {
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + slot_off);
    return with_r4 ? guest_call(ctx, fn, obj, r4) : guest_call(ctx, fn, obj);
}

/* =====================================================================================
 * PSO3_MemCardError_ShowBlocking(s32 error)  (original 0x8002ABD0, 152 instructions)
 * Shows a memory-card error message box and keeps the game drawing (viewport, pad, camera, scene)
 * for 30 frames, or until a disc error is detected, then closes the box. The box text depends on
 * the card error code: -2 -> text 0x1C/3, -9 -> 0x1C/0x11, -4 -> 0x1C/0xE, anything else -> 0x1C/0xD.
 * In the lobby (scene 0x0F) the lobby's pending action is begun before and resolved after.
 * The first call also fills two static layout values (position A at 0x80435AB4, x B at r13-0x5D20)
 * the game keeps from the box geometry. Returns (r3) the window's destroy result, or the last
 * scene / lobby call when no window could be made. Host effects: draws, reads the pad.
 * The frame counter is converted to float with the 0x43300000 bias idiom at sp+8 (stack words kept).
 * ===================================================================================== */
/* ERRBOX_STK_BIAS_*: the two stack words of the int -> double bias idiom (hi 0x43300000, lo = frame ^ 0x80000000) */
enum { ERRBOX_FRAME = 0x40, ERRBOX_STK_BIAS_HI = 8, ERRBOX_STK_BIAS_LO = 0xC, LOBBY_SCENE = 0x0F };

void port_MemCardError_ShowBlocking(CPUState* ctx)
{
    const s32 error = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, ERRBOX_FRAME);

    if (g_s8(ctx, G_ErrBoxInitA) == 0) {        /* static: position A = pos + padding, y below the box */
        const f64 pos_x = rp1a_lfs(ctx, D_ErrBoxPos), pos_y = rp1a_lfs(ctx, D_ErrBoxPos + 4);
        const f64 size_y = rp1a_lfs(ctx, D_ErrBoxSize + 4);
        const f64 bottom = (f64)(f32)(pos_y + size_y);
        const f64 ax = (f64)(f32)(rp1a_lfs(ctx, C_ErrBoxPadX) + pos_x);
        const f64 pad_y = rp1a_lfs(ctx, C_ErrBoxPadY);
        set_fpr(ctx, pad_y);
        g_w8(ctx, G_ErrBoxInitA, 1);
        rp1a_stfs(ctx, D_ErrBoxStaticA, ax);
        rp1a_stfs(ctx, D_ErrBoxStaticA + 4, (f64)(f32)(pad_y + bottom));
    }
    if (g_s8(ctx, G_ErrBoxInitB) == 0) {        /* static: x B = width - inset */
        const f64 inset = rp1a_lfs(ctx, C_ErrBoxInsetB);
        const f64 size_x = rp1a_lfs(ctx, D_ErrBoxSize);
        set_fpr(ctx, size_x);
        g_w8(ctx, G_ErrBoxInitB, 1);
        rp1a_stfs(ctx, G_ErrBoxXB, (f64)(f32)(size_x - inset));
    }

    const u32 window = guest_call(ctx, F_TWindowMessage_New, D_ErrBoxPos, D_ErrBoxSize, 1u, 4u);
    if (window != 0) {
        u32 text_id;
        switch (error) {
        case -2: text_id = 0x03; break;
        case -9: text_id = 0x11; break;
        case -4: text_id = 0x0E; break;
        default: text_id = 0x0D; break;
        }
        const u32 text = guest_call(ctx, F_Text_GetString, 0x1Cu, text_id);
        guest_call(ctx, F_TWindow_AddLine, window, text, 3u);
        set_fpr(ctx, rp1a_lfs(ctx, C_ErrBoxPriority));
        guest_call(ctx, F_TWindowBase_SetPriority, window);
        guest_call(ctx, F_TWindow_ResetLines, window);
    }

    if ((s32)guest_call(ctx, F_Scene_GetCurrent) == LOBBY_SCENE)
        guest_call(ctx, F_TLobby_BeginPending, 1u);

    const f64 frames_max = rp1a_lfs(ctx, C_ErrBoxFrames);
    const f64 bias = rp1a_lfd(ctx, D_IntToFloatBias);
    for (u32 frame = 1;; frame++) {
        guest_call(ctx, F_Nj_ApplyViewport);
        guest_call(ctx, F_Pad_Update);
        const u32 camera = g_u32(ctx, G_CameraObj);
        if (camera != 0)
            guest_call(ctx, F_TCameraCtrl_ApplyLookAt, camera, 0u);
        guest_call(ctx, F_ObjList_Draw, D_ObjRoot);

        g_w32(ctx, sp + ERRBOX_STK_BIAS_HI, 0x43300000u);        /* (f32)(s32)frame through the bias double */
        g_w32(ctx, sp + ERRBOX_STK_BIAS_LO, frame ^ 0x80000000u);
        const f64 shown = (f64)(f32)(rp1a_lfd(ctx, sp + ERRBOX_STK_BIAS_HI) - bias);
        if (shown >= frames_max)
            break;
        guest_call(ctx, F_Loader_WaitIdleFrames);
        if ((s8)guest_call(ctx, F_Disc_PollError) != 0)
            break;
        guest_call(ctx, F_Frame_End);
    }

    if ((s32)guest_call(ctx, F_Scene_GetCurrent) == LOBBY_SCENE)
        guest_call(ctx, F_TLobby_ResolvePending);
    if (window != 0)
        rp1a_vcall(ctx, window, VT_DESTROY, 1, 1u);   /* delete the window */
    port_frame_leave(ctx, ERRBOX_FRAME);
}

/* =====================================================================================
 * PSO3_OpenSystemManual()  (original 0x8002D358, 16 instructions)
 * Sets the browser launch mode 0x14B in the shared boot memory and boots switcher.dol on
 * "file:/manual/manual.html". Returns (r3) PSO3_BootSwitcherDol's result (1, if it returns at all).
 * ===================================================================================== */
void port_OpenSystemManual(CPUState* ctx)
{
    guest_call(ctx, F_MZ_SetSharedMode, 0x14Bu);
    ctx->gpr[3] = guest_call(ctx, F_BootSwitcherDol, S_ManualUrl);
}

/* =====================================================================================
 * PSO3_BootSwitcher_OpenConfigPage(?, int licence)  (original 0x8002D398, 14 instructions)
 * Boots switcher.dol on the browser's config page (r4 == 0) or licence page (r4 != 0). r3 is
 * ignored. Returns (r3) PSO3_BootSwitcherDol's result.
 * ===================================================================================== */
void port_BootSwitcher_OpenConfigPage(CPUState* ctx)
{
    const u32 index = ctx->gpr[4] != 0 ? 1u : 0u;
    ctx->gpr[3] = guest_call(ctx, F_BootSwitcherDol, g_u32(ctx, T_ConfigOrLicence + 4 * index));
}

/* =====================================================================================
 * PSO3_BootSwitcherDol(const char* url)  (original 0x8002D520, 45 instructions)
 * Loads switcher.dol (the browser boot stub) into the switcher buffer, blanks the screen, waits
 * four retraces and for the GPU, copies `url` (with its terminator) as the launch arguments into
 * the shared boot memory and launches it. Returns 1 (if the launch returns).
 * Frame 0x120: the URL copy is built in a 0xFF-byte cleared buffer at sp+8.
 * Host effects: file I/O, video (VISetBlack / retrace waits), GX.
 * ===================================================================================== */
enum { SWITCHER_FRAME = 0x120, SWITCHER_STK_ARGS = 8 };

void port_BootSwitcherDol(CPUState* ctx)
{
    const u32 url = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, SWITCHER_FRAME);
    const u32 args = sp + SWITCHER_STK_ARGS;   /* 0xFF-byte launch-argument buffer */

    const u32 size = guest_call(ctx, F_File_GetSize, S_SwitcherDol);
    guest_call(ctx, F_DiscError_ConfigureLang);
    const u32 buffer = g_u32(ctx, G_SwitcherBuffer);
    guest_call(ctx, F_File_Read, S_SwitcherDol, buffer);
    guest_call(ctx, F_VISetBlack, 1u);
    guest_call(ctx, F_VIFlush);
    for (int i = 0; i < 4; i++)
        guest_call(ctx, F_VIWaitForRetrace);
    guest_call(ctx, F_GXDrawDone);

    guest_call(ctx, F_memset, args, 0u, 0xFFu);
    guest_call(ctx, F_strcpy, args, url);
    const u32 len = guest_call(ctx, F_strlen, args);
    guest_call(ctx, F_MZ_SetLaunchArgs, args, len + 1);
    guest_call(ctx, F_MZ_LaunchBrowser, buffer, size);

    port_frame_leave(ctx, SWITCHER_FRAME);
    ctx->gpr[3] = 1;
}

/* =====================================================================================
 * PSO3_BootSwitcherDol_Thunk(int open_page)  (original 0x8002D5D4, 28 instructions)
 * Picks the browser start page and boots switcher.dol: open_page == 0 -> "file:/sonic/index.html";
 * otherwise the config page (table entries 1 and 2 are both "config.htm"; entry 2 is used when
 * PSO3_Exi_IsDeviceKind answers non-zero). Checks the shared boot memory first, and once more
 * when entry 1 is chosen. Returns (r3) PSO3_BootSwitcherDol's result.
 * ===================================================================================== */
void port_BootSwitcherDol_Thunk(CPUState* ctx)
{
    const u32 open_page = ctx->gpr[3];
    guest_call(ctx, F_MZ_CheckSharedMem);
    const u32 device = guest_call(ctx, F_Exi_IsDeviceKind) != 0 ? 1u : 0u;
    const u32 index = open_page != 0 ? device + 1 : 0u;
    if (index == 1)
        guest_call(ctx, F_MZ_CheckSharedMem);
    ctx->gpr[3] = guest_call(ctx, F_BootSwitcherDol, g_u32(ctx, T_SonicStartPage + 4 * index));
}

/* =====================================================================================
 * PSO3_Global_Set4fe8(u32 value)  (original 0x8004C468, 2 instructions)
 * Stores `value` in the global word at r13-0x4FE8. r3 is left unchanged.
 * ===================================================================================== */
void port_Global_Set4fe8(CPUState* ctx)
{
    g_w32(ctx, G_Global4fe8, ctx->gpr[3]);
}

/* =====================================================================================
 * PSO3_Net_Cmd_BurstOverwritePlayer(packet, event_slot, arg)  (original 0x8009404C, 269 instructions)
 * Lobby command: a player bursts into a running lobby / room slot (only in lobby state 0x0F or
 * 0x10; any other state returns at once with r3 = packet). The packet's LobbyRec is copied to the
 * stack (sp+0x2C: +4 id at sp+0x30, +8 at sp+0x34, +0xC slot at sp+0x38, +0x10 name[16] at sp+0x3C,
 * +0x20 identity at sp+0x4C, +0x390 at sp+0x3BC). A record for our own slot is just freed.
 * Otherwise:
 *  - creates / fills the slot's battle context, stores header, id, slot and name in the slot header;
 *  - stores `arg` at r13-0x5994, builds the "<name> ..." lobby message and shows it, draws three frames;
 *  - stores `event_slot` at r13-0x5BAC; deletes the slot's old player object and its UDP peer node;
 *  - if we are the event player, answers the slot (SendToPlayerOrLoopbackWithSwap);
 *  - always sends our id record (sp+0x18) and side packet (sp+0xC) and the local rating;
 *  - rebuilds the slot's player object and roster entry when we have a player object, else only
 *    marks the slot present and stores the roster entry;
 *  - if we are the event player, sends a type-0x72 record (sp+8); frees the stack LobbyRec.
 * Returns (r3) the LobbyRec free result. Host effects: draws (3 frames), sends network packets.
 * The slot and our slot are re-read from memory each time the original re-reads them.
 * ===================================================================================== */
enum {
    BURST_FRAME = 0x480,
    REC = 0x2C,                 /* the stack LobbyRec */
    REC_ID = 0x30, REC_ID2 = 0x34, REC_SLOT = 0x38, REC_NAME = 0x3C, REC_IDENTITY = 0x4C, REC_EXTRA = 0x3BC,
    SLOT_HEADER_SIZE = 0x20, ROSTER_ENTRY_SIZE = 0x43C, LOBBY_PLAYER_REC_SIZE = 0x48C,
    PEER_NEXT = 0x0C, PEER_SLOT = 0x06, PEER_IP = 0x1C, UDP_FIRST_PEER = 0x14,
    PLAYER_LOBBY_REC8 = 0xDAC, LOBBY_REC_EXTRA = 0xC8,
    NET_OWN_ID_RECORD = 0x3900,     /* in the session block: our 8-byte id record */
    LOBBY_STATE_BURST_A = 0x0F, LOBBY_STATE_BURST_B = 0x10,   /* the lobby states that accept a burst join */
    /* stack slots (frame BURST_FRAME) besides the LobbyRec at REC */
    STK_RATING_REC = 0x08,      /* type-0x72 record sent when we are the event player */
    STK_SIDE_PACKET = 0x0C,     /* side-byte packet; its byte at +8 (sp+0x14) is our side flag */
    STK_SIDE_FLAG = 0x14,
    STK_ID_PACKET = 0x18,       /* our id packet: 8-byte record at +8 (sp+0x20), our slot byte at +0x10 (sp+0x28) */
    STK_ID_RECORD = 0x20,
    STK_ID_SLOT_BYTE = 0x28,
};

static void rp1a_draw_one_frame(CPUState* ctx)
{
    guest_call(ctx, F_ObjList_PreUpdate_Stub, D_ObjRoot);
    guest_call(ctx, F_ObjLayer5070_Update, D_ObjRoot);
    guest_call(ctx, F_ObjList_Draw, D_ObjRoot);
    guest_call(ctx, F_ObjList_Present, D_ObjRoot);
    guest_call(ctx, F_Frame_End);
}

/* SlotHeader fields (named in readability round 3). */
enum {
    SLOTHDR_SLOT = 0xC,   /* u32 slot index of the 0x20-byte slot header */
    SLOTHDR_NAME = 0x10,   /* char[0x10] player name */
};

/* Identity fields (named in readability round 3). */
enum {
    IDENT_NAME = 0x370,   /* character name / appearance block of the identity record */
};

void port_Net_Cmd_BurstOverwritePlayer_rp1a(CPUState* ctx)
{
    const u32 packet = ctx->gpr[3];
    const u32 event_slot = ctx->gpr[4];
    const u32 arg = ctx->gpr[5];
    const s32 state = (s32)g_u32(ctx, G_LobbyState);
    if (state != LOBBY_STATE_BURST_A && state != LOBBY_STATE_BURST_B)
        return;                                 /* r3 stays = packet */

    const u32 sp = port_frame_enter(ctx, BURST_FRAME);
    const u32 rec = sp + REC;
    guest_call(ctx, F_LobbyRec_Copy, rec, packet);
    #define SLOT() g_u32(ctx, sp + REC_SLOT)
    #define MY_SLOT() g_u32(ctx, G_MySlot)

    if ((s32)SLOT() == (s32)MY_SLOT()) {
        ctx->gpr[3] = guest_call(ctx, F_LobbyRec_Free, rec, 0xFFFFFFFFu);
        port_frame_leave(ctx, BURST_FRAME);
        return;
    }

    const u32 battle_ctx = guest_call(ctx, F_PlayerBattleCtx_Create, SLOT());
    if (battle_ctx != 0)
        guest_call(ctx, F_PlayerBattleCtx_Fill, battle_ctx, sp + REC_IDENTITY, g_u32(ctx, sp + REC_ID));

    /* the slot header: 8-byte record head, id word, slot, name */
    guest_call(ctx, F_Copy8Bytes, D_SlotHeaders + (SLOT() << 5), rec);
    {
        const u32 slot = SLOT();
        const u32 header = D_SlotHeaders + (slot << 5);
        g_w32(ctx, header + 8, g_u32(ctx, sp + REC_ID2));
        g_w32(ctx, header + SLOTHDR_SLOT, slot);
        guest_call(ctx, F_strncpy, header + SLOTHDR_NAME, sp + REC_NAME, 0x10u);
    }

    /* the lobby message, then three frames drawn */
    g_w32(ctx, G_BurstArg5994, arg);
    const u32 format = guest_call(ctx, F_Text_GetGroup6_Thunk, 0x10u);
    guest_call(ctx, F_sprintf, D_MsgBuffer, format, sp + REC_NAME);
    guest_call(ctx, F_Window_BuildMessage, D_MsgBuffer);
    guest_call(ctx, F_TWindow_ResetLines, g_u32(ctx, G_LobbyWindow));
    guest_call(ctx, F_UIObject_ParentToMain, g_u32(ctx, G_LobbyWindow));
    for (int i = 0; i < 3; i++)
        rp1a_draw_one_frame(ctx);
    guest_call(ctx, F_Flags4_Toggle8_Thunk, D_ObjRoot);
    g_w32(ctx, G_EventSlot, event_slot);

    /* delete the slot's old player object and the UDP peer node of that slot */
    const u32 old_player = guest_call(ctx, F_TObjPlayer_GetBySlot, SLOT());
    if (old_player != 0) {
        const u32 slot = SLOT();
        for (u32 peer = g_u32(ctx, g_u32(ctx, G_UdpList) + UDP_FIRST_PEER); peer != 0; peer = g_u32(ctx, peer + PEER_NEXT)) {
            if ((s32)g_u16(ctx, peer + PEER_SLOT) != (s32)slot)
                continue;
            guest_call(ctx, F_DebugPrint, S_UdpClose, slot, g_u8(ctx, peer + PEER_IP), g_u8(ctx, peer + PEER_IP + 1),
                       g_u8(ctx, peer + PEER_IP + 2), g_u8(ctx, peer + PEER_IP + 3));
            rp1a_vcall(ctx, peer, VT_DESTROY, 1, 1u);
            break;
        }
        rp1a_vcall(ctx, old_player, VT_DESTROY, 1, 1u);
        guest_call(ctx, F_DebugPrint, S_DeletePlayer, SLOT());
    }

    if ((s32)MY_SLOT() == (s32)g_u32(ctx, G_EventSlot))
        guest_call(ctx, F_Net_SendToPlayerOrLoop, SLOT());

    /* our id record and side byte to everyone */
    guest_call(ctx, F_Str_CopyN4, rec, (u32)(s32)(s16)SLOT());
    guest_call(ctx, F_GetGlobalByte6CC8_ThunkK, sp + STK_ID_PACKET);
    guest_call(ctx, F_Rec8_Copy, sp + STK_ID_RECORD, g_u32(ctx, G_NetHandle) + NET_OWN_ID_RECORD);
    g_w8(ctx, sp + STK_ID_SLOT_BYTE, MY_SLOT());
    guest_call(ctx, F_Net_SendPacketTraced4, sp + STK_ID_PACKET);
    const u32 identity = guest_call(ctx, F_GetCurrentIdentity, 0xFFFFu);
    if (identity != 0)
        guest_call(ctx, F_Battle_SetPlayerName, identity + IDENT_NAME, (u32)(s32)(s16)MY_SLOT());
    guest_call(ctx, F_GetGlobalByte6CC8Via, sp + STK_SIDE_PACKET);
    g_w8(ctx, sp + STK_SIDE_FLAG, g_u8(ctx, G_SideFlags + MY_SLOT()));
    guest_call(ctx, F_Net_PrepareAndSend, sp + STK_SIDE_PACKET);
    guest_call(ctx, F_Battle_SendLocalRating);

    /* rebuild the slot's player object / roster entry */
    if (guest_call(ctx, F_TObjPlayer_GetBySlot, MY_SLOT()) != 0) {
        guest_call(ctx, F_LobbyPlayerRec_FromPlayer, SLOT());
        if (guest_call(ctx, F_TObjPlayer_GetBySlot, SLOT()) == 0) {
            const u32 player = guest_call(ctx, F_TObjPlayer_Create, SLOT(), 4u, sp + REC_IDENTITY);
            guest_call(ctx, F_Rec8_Copy, player + PLAYER_LOBBY_REC8, rec);
            /* activate(player): r4 still holds rec from Rec8_Copy, r5 the Create leftover, as in the original */
            rp1a_vcall(ctx, player, VT_ACTIVATE, 1, rec);
            guest_call(ctx, F_Stub_Nop_EO, SLOT());
            guest_call(ctx, F_PlayerRoster_CopyEntry, D_RosterB + SLOT() * ROSTER_ENTRY_SIZE, rec);
            const u32 slot = SLOT();
            g_w8(ctx, G_SlotObjCreated + slot, 1);
            const u32 lobby_rec = D_LobbyPlayerRecs + slot * LOBBY_PLAYER_REC_SIZE;
            guest_call(ctx, F_TObjPlayer_BuildLobbyRec, player, lobby_rec);
            guest_call(ctx, F_LobbyPlayerRec_ByteSwap, lobby_rec);
            guest_call(ctx, F_memmove, lobby_rec + LOBBY_REC_EXTRA, sp + REC_EXTRA, 0x50u);
            guest_call(ctx, F_DebugPrint, S_BurstPlayer, SLOT());
        }
    } else {
        const u32 slot = SLOT();
        g_w32(ctx, D_SlotPresent + slot * 4, 1);
        guest_call(ctx, F_PlayerRoster_CopyEntry, D_RosterA + slot * ROSTER_ENTRY_SIZE, rec);
    }

    if ((s32)MY_SLOT() == (s32)g_u32(ctx, G_EventSlot)) {
        guest_call(ctx, F_Record_InitKind72, sp + STK_RATING_REC);
        guest_call(ctx, F_Net_SendViaDispatch13, sp + STK_RATING_REC);
    }
    ctx->gpr[3] = guest_call(ctx, F_LobbyRec_Free, rec, 0xFFFFFFFFu);
    port_frame_leave(ctx, BURST_FRAME);
    #undef SLOT
    #undef MY_SLOT
}
