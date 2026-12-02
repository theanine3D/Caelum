/* btl.c - readable ports of PSO Ep.III battle / result-screen support functions
 *
 * Areas covered: the card-battle camera director (per-frame update, talking-seat tracking, camera
 * override, event-target resolution), the on-screen keyboard window (modifier flags, typed-key test,
 * queued-char feed, update), generic window update thunks (break-in window, message window, keyboard
 * base window, close-with-sound-effect) and a few scene / game-data accessors.  Everything is written
 * against guest memory (big-endian, by guest address); the rules are in port.h.
 *
 * Addressing: r13 = 0x80581F20 (small data) -> SMALL_DATA(off); r2 = 0x80587340 (float pool) -> R2F(off).
 * Static file-local constants only (other drafts define the same names).
 */
#include "port.h"
#include "layout.h"

#define R2F(off) g_f32(ctx, G_QOPC_R2 + (u32)(s32)(off)) /* lfs fD, off(r2) */

/* ---- callee addresses ---- */
static const u32 K_memmove              = SDK_memmove;
static const u32 K_Scene_GetCurrent     = PSO3_Scene_GetCurrent_8000E9C8;
static const u32 K_Scene_GetCurrentSub  = PSO3_Scene_GetCurrentSub_8011BAB0;
static const u32 K_GetCurrentGameData   = PSO3_GetCurrentGameData;
static const u32 K_Scene_IsLobbyRoot    = PSO3_Scene_IsLobbyRoot;
static const u32 K_Scene_IsCardBattle   = PSO3_Scene_IsCardBattle_8022D79C;
static const u32 K_Battle_GetLocalPlayerIndex = PSO3_Battle_GetLocalPlayerIndex;
static const u32 K_Battle_GetPlayerObj  = PSO3_Battle_GetPlayerObj_801EC080;
static const u32 K_Table8046d298_Get8   = PSO3_Table8046d298_Get8;
static const u32 K_Obj_GetA8            = PSO3_Obj_GetA8;
static const u32 K_TObject_CallVf12     = PSO3_TObject_CallVf12_801DD254;
static const u32 K_Card_GetSeatIndex    = PSO3_Card_GetSeatIndex_801DD2DC;
static const u32 K_BattleTable_Get8ForPlayer = PSO3_BattleTable_Get8ForPlayer;
static const u32 K_PlayerBattleCtx_GetIfNotInBattle = PSO3_PlayerBattleCtx_GetIfNotInBattle;
static const u32 K_ChatTarget_IsBusy    = PSO3_ChatTarget_IsBusy;
static const u32 K_Object_GetFlag       = PSO3_Object_GetFlag;
static const u32 K_Object_Check6B       = PSO3_Object_Check6B;
static const u32 K_Object_SetFieldC4    = PSO3_Object_SetFieldC4;
static const u32 K_Object_SetFieldC8    = PSO3_Object_SetFieldC8;
static const u32 K_CameraDirector_SetCameraMode = PSO3_TCardCameraDirector_SetCameraMode;
static const u32 K_CameraDirector_BeginShot = PSO3_Cutscene_BeginShot;
static const u32 K_CameraDirector_UpdateTalkingSeat = PSO3_TCardCameraDirector_UpdateTalkingSeat;
static const u32 K_CameraDirector_UpdateCameraOverride = PSO3_TCardCameraDirector_UpdateCameraOverride;
static const u32 K_CameraDirector_ResolveEventTarget = PSO3_TCardCameraDirector_ResolveEventTarget;
static const u32 K_CameraDirector_MapEventToShot = PSO3_TCardCameraDirector_MapEventToShot;
static const u32 K_CameraDirector_ApplyShotChange = PSO3_TCardCameraDirector_ApplyShotChange;
static const u32 K_CameraDirector_CommitShotState = PSO3_TCardCameraDirector_CommitShotState;
static const u32 K_Pad_IsPressedRepeatWithStick = PSO3_Pad_IsPressedRepeatWithStick;
static const u32 K_Pad_IsPressed        = PSO3_Pad_IsPressed;
static const u32 K_SE_Play              = PSO3_SE_Play_80130608;
static const u32 K_GetCurrentGameData_Thunk = PSO3_GetCurrentGameData_Thunk;
static const u32 K_UiObject_CloseWithSE = PSO3_UiObject_CloseWithSE;
static const u32 K_Window_Thunk150ebc   = PSO3_TWindow_Thunk150ebc;
static const u32 K_Window_AnimateRectStep = PSO3_Window_AnimateRectStep;
static const u32 K_WinParts_DrawAll     = PSO3_WinParts_DrawAll;
static const u32 K_Object_CheckBit0Of30Clear = PSO3_Object_CheckBit0Of30Clear;
static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_UIObject_SetFlag0x10 = PSO3_UIObject_SetFlag0x10_80018538;
static const u32 K_TWindowBase_GetEntry = PSO3_TWindowBase_GetEntry;
static const u32 K_Global_Get4fc4Bit0   = PSO3_Global_Get4fc4Bit0_80151544;
static const u32 K_Global_Get4fc4Bit1   = PSO3_Global_Get4fc4Bit1_80151518;
static const u32 K_Global_Get4fc4Bit0B  = PSO3_Global_Get4fc4Bit0B_8015150C;
static const u32 K_Global_Get4fc4Bit2   = PSO3_Global_Get4fc4Bit2;
static const u32 K_WinFlags2_Clear2     = PSO3_WinFlags2_Clear2;
static const u32 K_WinFlags2_Set2       = PSO3_WinFlags2_Set2;
static const u32 K_TWindow_ToggleEntryFlags = PSO3_TWindow_ToggleEntryFlags;
static const u32 K_ShortCut_Invoke      = PSO3_ShortCut_Invoke;
static const u32 K_Kbd_IsCtrlHeld       = PSO3_Kbd_IsCtrlHeld_8008CEB8;
static const u32 K_Kbd_IsAltHeld        = PSO3_Kbd_IsAltHeld_8008CFE8;
static const u32 K_Kbd_IsKey5BWithLayout = PSO3_Kbd_IsKey5BWithLayout;
static const u32 K_Kbd_IsKeyDown        = PSO3_Kbd_IsKeyDown_8008D0CC;
static const u32 K_Kbd_GetLayoutKind    = PSO3_Kbd_GetLayoutKind_8008D108;
static const u32 K_Kbd_GetQueuedCount   = PSO3_Kbd_GetQueuedCount_8008D0C4;
static const u32 K_Kbd_GetQueuedChar    = PSO3_Kbd_GetQueuedChar_8008D0A0;
static const u32 K_Kbd_IsCtrlHeldGlobal = PSO3_Kbd_IsCtrlHeldGlobal;
static const u32 K_TWindowChat_UpdateImeAndKbd = PSO3_TWindowChat_UpdateImeAndKbd;
static const u32 K_TWindowKeyBoardHard_IsCommitRequested = PSO3_TWindowKeyBoardHard_IsCommitRequested;
static const u32 K_Object_Get64HalfBit0B = PSO3_Object_Get64HalfBit0B;
static const u32 K_GameData_TestAnyFlags10x4 = PSO3_GameData_TestAnyFlags10x4;
static const u32 K_TWindowKeyBoardHard_AnyTypingKeyPressed = PSO3_TWindowKeyBoardHard_AnyTypingKeyPressed;
static const u32 K_TWindowKeyBoardHard_UpdateModifierFlags = PSO3_TWindowKeyBoardHard_UpdateModifierFlags;
static const u32 K_TWindowKeyBoardHard_FeedQueuedChars = PSO3_TWindowKeyBoardHard_FeedQueuedChars;
static const u32 K_TWindowMessage_StepScroll = PSO3_TWindowMessage_StepScroll;
static const u32 K_TWindowMessage_ScrollOutOldEntries = PSO3_TWindowMessage_ScrollOutOldEntries;
static const u32 K_TWindowMessage_TickEntryDelays = PSO3_TWindowMessage_TickEntryDelays;
static const u32 K_TWindowMessage_AdvanceReadCursor = PSO3_TWindowMessage_AdvanceReadCursor;

/* ---- fixed guest addresses ---- */
static const u32 K_KbdState        = G_KBD_STATE;   /* the keyboard state block every Kbd_* call takes */
static const u32 K_ShortCutArgs    = G_SHORT_CUT_ARGS;   /* 12-byte argument block copied by ShortCut_Invoke_ThunkC */
static const u32 K_BattleCardTable = G_BATTLE_CARD_TABLE;   /* per-seat float table, stride 0x50 (field +0x48 is tested) */
static const u32 K_BattleSeatTable = G_BATTLE_SEAT_TABLE;   /* per-seat input table, stride 0x50 */
static const u32 K_DirectorBase    = G_DIRECTOR_BASE;   /* camera-director data block (shot tables ...) */
static const u32 K_DirectorSrc     = G_GAME_STATE;   /* source block the director copies from at start-up */
static const u32 K_TalkingSeatTbl  = G_TALKING_SEAT_TBL;   /* 4 words: which seats were already "talking" */
static const u32 K_MiscByteBlock   = G_GAME_TURN_SE_MODE;   /* byte +3 is a signed value copied into the director */

/* ---- field offsets (named after what the code does with them) ---- */
enum {   /* UI window object */
    WIN_PLAYER = 0x20, WIN_FRAME_CNT = 0x22, WIN_PARTS = 0x24, WIN_FLAGS = 0x30, WIN_COUNTER = 0x60,
    WIN_KB_FLAGS = 0x64, WIN_REPEAT_TIMER = 0x6C, WIN_OWNER = 0x74, OWNER_FLAGS = 0xB8
};
enum {   /* TCardCameraDirector */
    CAMDIR_SHOT = 0x1C, CAMDIR_STATE = 0x20, CAMDIR_MODE = 0x24, CAMDIR_TARGET_OBJ = 0x44, CAMDIR_SEAT = 0x48,
    CAMDIR_EVENT_ID = 0x74, CAMDIR_EVENT_SEAT = 0x80, CAMDIR_SEAT_OWNER = 0x84, CAMDIR_WAIT = 0x88,
    CAMDIR_SAVED_EVENT_ID = 0xC0, CAMDIR_SAVED_FIELD_6C = 0xC4, CAMDIR_SHOT_PENDING = 0xC8,
    CAMDIR_SHOT_DELAY = 0xCC, CAMDIR_FLAGS = 0xE8,
    CAMDIR_NEW_SHOT = 0x6C, CAMDIR_FLAG_8C = 0x8C, CAMDIR_INVALIDATE = 0x90, CAMDIR_FIELD_78 = 0x78,
    SHOT_SLOT_AUTOELLI_A = 0xA0, SHOT_SLOT_PANEL = 0xA4, SHOT_SLOT_AUTOELLI_B = 0xA8,
    SHOT_SLOT_CAM_B = 0xB0, SHOT_SLOT_CAM_A = 0xB4
};
enum { BTLTBL_PLAYER_IDX = 0xBC, BTLTBL_STATE = 0xDC };               /* battle table entry */
enum { SEAT_STRIDE = 0x50, SEATCARD_FLOAT = 0x48, SEAT_PAD_STATE = 0x20, SEAT_STICK_X = 0x38, SEAT_STICK_Y = 0x3A };  /* per-seat tables */
enum { OBJ_VTABLE = 8, VT_PLAYER_METHOD = 0x44, GAMEDATA_FLAGS = 0x10 };
#define TALKING_SEAT   SMALL_DATA(-0x4348)   /* seat the talking camera follows (-1 = none) */
#define TALK_CAM_FLAG  SMALL_DATA(-0x6D70)   /* signed flag: >= 0 selects the seat-owner flag from it */
#define SCENE_ID_BYTE  G_SCENE_ID_BYTE   /* signed byte: current scene id */
#define DIR_COPY_BYTE  G_DIR_COPY_BYTE   /* 1 byte copied from the source block at director start-up */

/* =====================================================================================
 *  Scene / game-data accessors
 * ===================================================================================== */

/* PSO3_BattleTable_Get8ForPlayer(slot, tableIdx) (original: 0x801DF1EC, 35 ins): looks up entry
 * `tableIdx` of the 8-entry battle table; if present and its field +0xDC is non-negative and slot is
 * 0..3, takes the object index at entry+0xBC+slot*4 (>= 0), fetches that player object and returns
 * its virtual method at vtable+0x44.  Returns -1 for every failure. */
void port_BattleTable_Get8ForPlayer(CPUState* ctx) {
    const s32 slot = (s32)ctx->gpr[3];
    const u32 tbl = guest_call(ctx, K_Table8046d298_Get8, ctx->gpr[4]);
    if (tbl == 0 || (s32)g_u32(ctx, tbl + BTLTBL_STATE) < 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
    if (slot < 0 || slot >= 4) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
    const u32 idx = g_u32(ctx, tbl + BTLTBL_PLAYER_IDX + (u32)slot * 4);
    if ((s32)idx < 0) { ctx->gpr[3] = 0xFFFFFFFFu; return; }
    const u32 obj = guest_call(ctx, K_Battle_GetPlayerObj, idx);
    const u32 vtbl = g_u32(ctx, obj + OBJ_VTABLE);
    const u32 fn = g_u32(ctx, vtbl + VT_PLAYER_METHOD);
    ctx->gpr[12] = fn;
    ctx->gpr[3] = guest_call(ctx, fn, obj);
}

/* PSO3_Scene_IsLobbyRoot() (original: 0x8022CD90, 17 ins): 1 when the current scene is 0xE or 0xF
 * and the current sub-scene is 0, else 0. */
void port_Scene_IsLobbyRoot(CPUState* ctx) {
    const u32 scene = guest_call(ctx, K_Scene_GetCurrent);
    if (scene == 0xE || scene == 0xF) {
        ctx->gpr[3] = guest_call(ctx, K_Scene_GetCurrentSub) == 0 ? 1u : 0u;
    } else {
        ctx->gpr[3] = 0;
    }
}

/* PSO3_GetCurrentGameData_Thunk(player) (original: 0x800C8ABC, 17 ins): a player number >= 4 is
 * replaced by the local player index (small data -0x5BB8); returns 1 when that player has no game
 * data, else bits 8..9 of data+0x10. */
void port_GetCurrentGameData_Thunk(CPUState* ctx) {
    u32 player = ctx->gpr[3];
    if ((s32)player >= 4) player = g_u32(ctx, G_GAME_HUD_SEAT);
    const u32 data = guest_call(ctx, K_GetCurrentGameData, player);
    if (data == 0) ctx->gpr[3] = 1;
    else ctx->gpr[3] = (g_u32(ctx, data + GAMEDATA_FLAGS) >> 8) & 3u;
}

/* PSO3_Scene_GetCurrentId() (original: 0x802304C4, 13 ins): 0x1C inside the lobby root, otherwise the
 * signed byte at small data -0x43E7. */
void port_Scene_GetCurrentId(CPUState* ctx) {
    if (guest_call(ctx, K_Scene_IsLobbyRoot) != 0) ctx->gpr[3] = 0x1C;
    else ctx->gpr[3] = (u32)(s32)g_s8(ctx, SCENE_ID_BYTE);
}

/* PSO3_Kbd_IsCtrlHeldGlobal() (original: 0x800C912C, 10 ins): Kbd_IsCtrlHeld on the global keyboard
 * state block. */
void port_Kbd_IsCtrlHeldGlobal(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Kbd_IsCtrlHeld, K_KbdState);
}

/* =====================================================================================
 *  Window update thunks and window helpers
 * ===================================================================================== */

/* PSO3_UiObject_CloseWithSE(win) (original: 0x80150EBC, 114 ins; 0x20 frame): the per-frame
 * open/close animation of a UI window.  win+0x60 is a counter that is topped up (+ game-data value
 * + 1) while below 0x1000000; win+0x30 holds the flags: 0x1 opening, 0x2 animation running, 0x4 "play
 * the SE", 0x10 delete when done, 0x20 no SE; win+0x22 is a frame counter.  Plays SE 0x51430 /
 * 0x5142C once the animation thresholds (floats at r2-0x6278 / r2-0x627C) are reached.  The two
 * int-to-float bias words go to sp+8 / sp+0xC like in the original. */
void port_UiObject_CloseWithSE(CPUState* ctx) {
    enum { FRAME = 0x20, BIAS = 8 };
    enum { F_OPEN = 0x1, F_ACTIVE = 0x2, F_SE = 0x4, F_DELETE = 0x10, F_NOSE = 0x20 };
    const u32 win = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);

    if ((s32)g_u32(ctx, win + WIN_COUNTER) < 0x1000000) {
        const u32 gd = guest_call(ctx, K_GetCurrentGameData_Thunk, (u32)(s32)g_s16(ctx, win + WIN_PLAYER));
        g_w32(ctx, win + WIN_COUNTER, gd + g_u32(ctx, win + WIN_COUNTER) + 1);
    }
    u32 flags = g_u32(ctx, win + WIN_FLAGS);
    if (!(flags & F_ACTIVE)) {
        if (flags & F_DELETE) {
            if (guest_call(ctx, K_Object_CheckBit0Of30Clear, win) != 0)
                guest_call(ctx, K_UIObject_MarkForDelete, win);
        }
    } else if (flags & F_OPEN) {
        const u32 v = g_u32(ctx, win + WIN_COUNTER);
        g_w32(ctx, sp + BIAS, 0x43300000u); g_w32(ctx, sp + BIAS + 4, v ^ 0x80000000u);
        const f32 cur = (f32)(s32)v;
        if (cur >= R2F(-0x6278) /* f32 7.5: open animation end */) {
            if (flags & F_SE) {
                if (!(flags & F_NOSE)) guest_call(ctx, K_SE_Play, 0x51430, 0, 0, 0);
                g_w32(ctx, win + WIN_FLAGS, g_u32(ctx, win + WIN_FLAGS) & ~(u32)(F_OPEN | F_SE));
            } else {
                g_w32(ctx, win + WIN_FLAGS, flags & ~(u32)F_ACTIVE);
            }
        }
    } else {
        const u32 cnt = (g_u16(ctx, win + WIN_FRAME_CNT) + 1u) & 0xFFFFu;
        g_w16(ctx, win + WIN_FRAME_CNT, cnt);
        const s32 sc = (s32)g_s16(ctx, win + WIN_FRAME_CNT);
        g_w32(ctx, sp + BIAS, 0x43300000u); g_w32(ctx, sp + BIAS + 4, (u32)sc ^ 0x80000000u);
        const f32 cur = (f32)sc;
        if (cur >= R2F(-0x627C) /* f32 4.5: close animation end (frames) */) {
            if (g_u32(ctx, win + WIN_FLAGS) & F_DELETE) {
                guest_call(ctx, K_UIObject_SetFlag0x10, win);
                guest_call(ctx, K_UIObject_MarkForDelete, win);
            }
            g_w16(ctx, win + WIN_FRAME_CNT, 0);
            flags = g_u32(ctx, win + WIN_FLAGS);
            if (flags & F_SE) {
                if (!(flags & F_NOSE)) guest_call(ctx, K_SE_Play, 0x5142C, 0, 0, 0);
                g_w32(ctx, win + WIN_FLAGS, g_u32(ctx, win + WIN_FLAGS) & ~(u32)F_SE);
                g_w32(ctx, win + WIN_FLAGS, g_u32(ctx, win + WIN_FLAGS) | F_OPEN);
                g_w32(ctx, win + WIN_COUNTER, 0);
            } else {
                g_w32(ctx, win + WIN_FLAGS, flags & ~(u32)F_ACTIVE);
                guest_call(ctx, K_UIObject_SetFlag0x10, win);
            }
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TWindow_Thunk150ebc(win) (original: 0x801510A4, 8 ins): calls UiObject_CloseWithSE(win). */
void port_TWindow_Thunk150ebc(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_UiObject_CloseWithSE, ctx->gpr[3]);
}

/* PSO3_TWindow_ToggleEntryFlags(win) (original: 0x80151300, 128 ins; 0x30 frame): fetches entries
 * 7..0 of the window (TWindowBase_GetEntry) and handles them in pairs (7,6) (5,4) (3,2) (1,0), one
 * global option getter per pair: when the getter returns non-zero both entries get
 * WinFlags2_Clear2, else WinFlags2_Set2.  Null entries are skipped. */
void port_TWindow_ToggleEntryFlags(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    u32 e[8];                                              /* e[0] = entry 0 ... e[7] = entry 7 */
    for (int i = 7; i >= 0; i--) e[i] = guest_call(ctx, K_TWindowBase_GetEntry, win, (u32)i);
    const u32 getters[4] = { K_Global_Get4fc4Bit0, K_Global_Get4fc4Bit1, K_Global_Get4fc4Bit0B, K_Global_Get4fc4Bit2 };
    for (int pair = 0; pair < 4; pair++) {
        const u32 hi = e[7 - pair * 2], lo = e[6 - pair * 2];
        const u32 fn = guest_call(ctx, getters[pair]) != 0 ? K_WinFlags2_Clear2 : K_WinFlags2_Set2;
        if (hi != 0) guest_call(ctx, fn, hi);
        if (lo != 0) guest_call(ctx, fn, lo);
    }
}

/* PSO3_TWindowBreakIn_Update(win) (original: 0x801515A0, 16 ins): toggles the entry flags, runs the
 * close-with-SE animation, then draws all window parts (parts list at win+0x24). */
void port_TWindowBreakIn_Update(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    guest_call(ctx, K_TWindow_ToggleEntryFlags, win);
    guest_call(ctx, K_Window_Thunk150ebc, win);
    ctx->gpr[3] = guest_call(ctx, K_WinParts_DrawAll, win, win + WIN_PARTS);
}

/* PSO3_TWindowKeyBoardBase_Update(win) (original: 0x801659BC, 13 ins): close animation, then the
 * rectangle animation step. */
void port_TWindowKeyBoardBase_Update(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    guest_call(ctx, K_Window_Thunk150ebc, win);
    ctx->gpr[3] = guest_call(ctx, K_Window_AnimateRectStep, win);
}

/* PSO3_TWindowMessage_Update(win) (original: 0x80170328, 30 ins): when the window is not active
 * (win+0x30 bit 1) win+0x60 is reset to 0x1000000; then steps the scroll, scrolls out old entries,
 * ticks entry delays, advances the read cursor, runs the close animation, the rectangle animation and
 * draws the parts. */
void port_TWindowMessage_Update(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    if (!(g_u32(ctx, win + WIN_FLAGS) & 2)) g_w32(ctx, win + WIN_COUNTER, 0x1000000u);
    guest_call(ctx, K_TWindowMessage_StepScroll, win);
    guest_call(ctx, K_TWindowMessage_ScrollOutOldEntries, win);
    guest_call(ctx, K_TWindowMessage_TickEntryDelays, win);
    guest_call(ctx, K_TWindowMessage_AdvanceReadCursor, win);
    guest_call(ctx, K_Window_Thunk150ebc, win);
    guest_call(ctx, K_Window_AnimateRectStep, win);
    ctx->gpr[3] = guest_call(ctx, K_WinParts_DrawAll, win, win + WIN_PARTS);
}

/* PSO3_ShortCut_Invoke_ThunkC(a) (original: 0x80155974, 17 ins; 0x20 frame): copies the 12-byte block
 * at 0x8045AE88 into the frame (sp+8) and calls ShortCut_Invoke(a, &block). */
void port_ShortCut_Invoke_ThunkC(CPUState* ctx) {
    enum { FRAME = 0x20 };
    const u32 a = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    const u32 w0 = g_u32(ctx, K_ShortCutArgs), w1 = g_u32(ctx, K_ShortCutArgs + 4), w2 = g_u32(ctx, K_ShortCutArgs + 8);
    g_w32(ctx, sp + 8, w0); g_w32(ctx, sp + 0xC, w1); g_w32(ctx, sp + 0x10, w2);
    ctx->gpr[3] = guest_call(ctx, K_ShortCut_Invoke, a, sp + 8);
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  On-screen keyboard window (TWindowKeyBoardHard)
 * ===================================================================================== */

/* PSO3_TWindowKeyBoardHard_AnyTypingKeyPressed(win) (original: 0x80165C44, 75 ins; 0x20 frame):
 * 0 while Ctrl is held; 1 when any queued character is not one of the navigation codes
 * 0x61 0x4C 0x50 0x5E 0x5D 0x5C 0x5F; otherwise 1 when key 0x55, 0x54, 0x56 or 0x57 is down. */
void port_TWindowKeyBoardHard_AnyTypingKeyPressed(CPUState* ctx) {
    if (guest_call(ctx, K_Kbd_IsCtrlHeldGlobal) != 0) { ctx->gpr[3] = 0; return; }
    const u32 count = guest_call(ctx, K_Kbd_GetQueuedCount, K_KbdState) & 0xFFu;
    for (u32 i = 0; i < count; i++) {
        const u32 ch = guest_call(ctx, K_Kbd_GetQueuedChar, K_KbdState, i & 0xFFu) & 0xFFu;
        if (ch != 0x61 && ch != 0x4C && ch != 0x50 && ch != 0x5E && ch != 0x5D && ch != 0x5C && ch != 0x5F) {
            ctx->gpr[3] = 1;
            return;
        }
    }
    static const u32 keys[4] = { 0x55, 0x54, 0x56, 0x57 };
    for (int k = 0; k < 4; k++) {
        if (guest_call(ctx, K_Kbd_IsKeyDown, K_KbdState, keys[k]) != 0) { ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[3] = 0;
}

/* PSO3_TWindowKeyBoardHard_FeedQueuedChars(win) (original: 0x80166C98, 30 ins; 0x20 frame): unless
 * win+0x64 bit 1 is set, feeds every queued character (in order) to TWindowChat_UpdateImeAndKbd. */
void port_TWindowKeyBoardHard_FeedQueuedChars(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    if (g_u32(ctx, win + WIN_KB_FLAGS) & 2) return;
    const s32 count = (s32)(guest_call(ctx, K_Kbd_GetQueuedCount, K_KbdState) & 0xFFu);
    for (s32 i = 0; i < count; i++) {
        const u32 ch = guest_call(ctx, K_Kbd_GetQueuedChar, K_KbdState, (u32)i & 0xFFu);
        guest_call(ctx, K_TWindowChat_UpdateImeAndKbd, win, ch);
    }
}

/* PSO3_TWindowKeyBoardHard_UpdateModifierFlags(win) (original: 0x80166D10, 143 ins): recomputes the
 * modifier flag word at win+0x64 from the keyboard: 0x2 shift/ctrl, 0x4 alt, 0x8 key-5B-with-layout,
 * 0x1 layout kind 2 or 3, 0x80 key 0x54/0x55, 0x10 cleared when 0x80 and 0x1 are both set, 0x20 =
 * (0x80 xor 0x10).  Finally mirrors 0x80 into bit 0x20 of the flags word at (win+0x74)+0xB8. */
void port_TWindowKeyBoardHard_UpdateModifierFlags(CPUState* ctx) {
    enum { M_SHIFT = 0x2, M_ALT = 0x4, M_K5B = 0x8, M_LAYOUT23 = 0x1, M_NUMKEY = 0x80, M_X10 = 0x10, M_X20 = 0x20 };
    const u32 win = ctx->gpr[3];
    /* each SETCLR sets or clears one modifier bit in the flag word at win+WIN_KB_FLAGS */
    u32 f = g_u32(ctx, win + WIN_KB_FLAGS);
    #define SETCLR(bit, cond) do { if (cond) f |= (u32)(bit); else f &= ~(u32)(bit); g_w32(ctx, win + WIN_KB_FLAGS, f); } while (0)
    if ((guest_call(ctx, K_Kbd_GetLayoutKind, K_KbdState) & 0xFFu) != 0) {
        const int down = guest_call(ctx, K_Kbd_IsKeyDown, K_KbdState, 0x56) != 0 ||
                         guest_call(ctx, K_Kbd_IsKeyDown, K_KbdState, 0x5B) != 0;
        SETCLR(M_SHIFT, down);
    }
    SETCLR(M_SHIFT, guest_call(ctx, K_Kbd_IsCtrlHeld, K_KbdState) != 0);
    SETCLR(M_ALT, guest_call(ctx, K_Kbd_IsAltHeld, K_KbdState) != 0);
    SETCLR(M_K5B, guest_call(ctx, K_Kbd_IsKey5BWithLayout, K_KbdState) != 0);
    {
        int l23 = (guest_call(ctx, K_Kbd_GetLayoutKind, K_KbdState) & 0xFFu) == 2;
        if (!l23) l23 = (guest_call(ctx, K_Kbd_GetLayoutKind, K_KbdState) & 0xFFu) == 3;
        SETCLR(M_LAYOUT23, l23);
    }
    {
        const int num = guest_call(ctx, K_Kbd_IsKeyDown, K_KbdState, 0x54) != 0 ||
                        guest_call(ctx, K_Kbd_IsKeyDown, K_KbdState, 0x55) != 0;
        SETCLR(M_NUMKEY, num);
    }
    f = g_u32(ctx, win + WIN_KB_FLAGS);
    if ((f & M_NUMKEY) && (f & M_LAYOUT23)) { f &= ~(u32)M_X10; g_w32(ctx, win + WIN_KB_FLAGS, f); }
    f = g_u32(ctx, win + WIN_KB_FLAGS);
    SETCLR(M_X20, ((f & M_NUMKEY) != 0) != ((f & M_X10) != 0));
    #undef SETCLR
    const u32 owner = g_u32(ctx, win + WIN_OWNER);
    if (g_u32(ctx, win + WIN_KB_FLAGS) & M_NUMKEY) g_w32(ctx, owner + OWNER_FLAGS, g_u32(ctx, owner + OWNER_FLAGS) | 0x20);
    else g_w32(ctx, owner + OWNER_FLAGS, g_u32(ctx, owner + OWNER_FLAGS) & ~0x20u);
}

/* PSO3_TWindowKeyBoardHard_Update(win) (original: 0x801672A8, 54 ins): if the window has an owner
 * (win+0x74), no commit is requested and the owner is not flagged: when a typing key is pressed set
 * the repeat timer win+0x6C = 0x3C (only if small data -0x5A04 is 0), clear flag 0x100 of win+0x64
 * and 0x40 of owner+0xB8, and call GameData_TestAnyFlags10x4(owner) unless win+0x64 has 0x40; then
 * refresh the modifier flags and feed queued characters.  Always counts the timer down, runs the close
 * animation and the rectangle animation step. */
void port_TWindowKeyBoardHard_Update(CPUState* ctx) {
    const u32 win = ctx->gpr[3];
    if (g_u32(ctx, win + WIN_OWNER) == 0) return;
    int active = guest_call(ctx, K_TWindowKeyBoardHard_IsCommitRequested, win) == 0;
    if (active) active = guest_call(ctx, K_Object_Get64HalfBit0B, g_u32(ctx, win + WIN_OWNER)) == 0;
    if (active) {
        if (guest_call(ctx, K_TWindowKeyBoardHard_AnyTypingKeyPressed, win) != 0) {
            if (g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0) g_w32(ctx, win + WIN_REPEAT_TIMER, 0x3C);
            g_w32(ctx, win + WIN_KB_FLAGS, g_u32(ctx, win + WIN_KB_FLAGS) & ~0x100u);
            const u32 owner = g_u32(ctx, win + WIN_OWNER);
            g_w32(ctx, owner + OWNER_FLAGS, g_u32(ctx, owner + OWNER_FLAGS) & ~0x40u);
            if (!(g_u32(ctx, win + WIN_KB_FLAGS) & 0x40))
                guest_call(ctx, K_GameData_TestAnyFlags10x4, g_u32(ctx, win + WIN_OWNER));
        }
        guest_call(ctx, K_TWindowKeyBoardHard_UpdateModifierFlags, win);
        guest_call(ctx, K_TWindowKeyBoardHard_FeedQueuedChars, win);
    }
    const s32 t = (s32)g_u32(ctx, win + WIN_REPEAT_TIMER);
    if (t > 0) g_w32(ctx, win + WIN_REPEAT_TIMER, (u32)(t - 1));
    guest_call(ctx, K_Window_Thunk150ebc, win);
    ctx->gpr[3] = guest_call(ctx, K_Window_AnimateRectStep, win);
}

/* =====================================================================================
 *  Card-battle camera director (TCardCameraDirector)
 * ===================================================================================== */

/* TCardCameraDirector fields (named in readability round 3). */
enum {
    CAMDIR_CUR_SHOT = 0x70,   /* last committed shot id (9 = none) */
};

/* PSO3_TCardCameraDirector_ResolveEventTarget(dir) (original: 0x80254B54, 74 ins): returns 1 while
 * the director has to wait (countdown dir+0x88, or event id dir+0x74 out of 0..0x11) and 0 once the
 * event target card seat was resolved (stores the seat in dir+0x80, the seat-owner flag in dir+0x84,
 * and resets dir+0x8C / 0x6C).  An event id of 1 is first rewritten to dir+0x70 = 9. */
void port_TCardCameraDirector_ResolveEventTarget(CPUState* ctx) {
    const u32 dir = ctx->gpr[3];
    /* event 1 is remapped to value 9 in dir+0x70 */
    if (g_s32(ctx, dir + CAMDIR_EVENT_ID) == 1) g_w32(ctx, dir + CAMDIR_CUR_SHOT, 9);
    /* still counting down a wait: not resolved yet */
    const s32 wait = g_s32(ctx, dir + CAMDIR_WAIT);
    if (wait > 0) { g_w32(ctx, dir + CAMDIR_WAIT, (u32)(wait - 1)); ctx->gpr[3] = 1; return; }
    /* event ids outside 0..0x11 are ignored */
    const s32 ev = g_s32(ctx, dir + CAMDIR_EVENT_ID);
    if (ev < 0 || ev >= 0x12) { ctx->gpr[3] = 1; return; }
    const u32 t = guest_call(ctx, K_Table8046d298_Get8, 0);
    u32 card = 0;
    if (t != 0) {
        const u32 o = guest_call(ctx, K_Obj_GetA8, t);
        if (o != 0) card = guest_call(ctx, K_TObject_CallVf12, o, 0xFFFFFFFFu);
    }
    if (card == 0) { ctx->gpr[3] = 0; return; }
    g_w16(ctx, dir + CAMDIR_EVENT_SEAT, guest_call(ctx, K_Card_GetSeatIndex, card) & 0xFFFFu);
    const s32 g = g_s32(ctx, TALK_CAM_FLAG);
    const u32 ev2 = g_u32(ctx, dir + CAMDIR_EVENT_ID);
    if (g >= 0 && ev2 != 4 && ev2 != 5 && ev2 != 6) g_w32(ctx, dir + CAMDIR_SEAT_OWNER, g != 0 ? 1u : 0u);
    else g_w32(ctx, dir + CAMDIR_SEAT_OWNER, (u32)(s32)g_s8(ctx, K_MiscByteBlock + 3));
    if (g_u32(ctx, dir + CAMDIR_FLAG_8C) != 0) g_w32(ctx, dir + CAMDIR_INVALIDATE, 1);
    g_w32(ctx, dir + CAMDIR_FLAG_8C, 0);
    g_w32(ctx, dir + CAMDIR_NEW_SHOT, 9);
    ctx->gpr[3] = 0;
}

/* PSO3_TCardCameraDirector_UpdateCameraOverride(dir) (original: 0x80254C7C, 67 ins): when no override
 * objects (dir+0xA0, +0xB0, +0xA8) exist, switches the camera mode: with dir+0xB4 set, mode 4 (if the
 * current mode dir+0x24 is 4) or 1 unless Object_GetFlag(0) is set; without it mode 2 when the flag
 * is set.  With dir+0xB4 set and the saved event (dir+0xC4/0xC0) differing from the current one
 * (dir+0x6C/0x74), falls back to mode 1 unless in state 2 with mode 6/7/8. */
void port_TCardCameraDirector_UpdateCameraOverride(CPUState* ctx) {
    const u32 dir = ctx->gpr[3];
    if (g_u32(ctx, dir + SHOT_SLOT_AUTOELLI_A) == 0 && g_u32(ctx, dir + SHOT_SLOT_CAM_B) == 0 && g_u32(ctx, dir + SHOT_SLOT_AUTOELLI_B) == 0) {
        if (g_u32(ctx, dir + SHOT_SLOT_CAM_A) != 0) {
            if (guest_call(ctx, K_Object_GetFlag, 0) == 0) {
                if (g_s32(ctx, dir + CAMDIR_MODE) == 4) guest_call(ctx, K_CameraDirector_SetCameraMode, dir, 4);
                else guest_call(ctx, K_CameraDirector_SetCameraMode, dir, 1);
            }
        } else {
            if (guest_call(ctx, K_Object_GetFlag, 0) != 0) guest_call(ctx, K_CameraDirector_SetCameraMode, dir, 2);
        }
    }
    if (g_u32(ctx, dir + SHOT_SLOT_CAM_A) != 0) {
        if (g_s32(ctx, dir + CAMDIR_SAVED_FIELD_6C) == g_s32(ctx, dir + CAMDIR_NEW_SHOT) && g_s32(ctx, dir + CAMDIR_SAVED_EVENT_ID) == g_s32(ctx, dir + CAMDIR_EVENT_ID)) return;
        if (g_s32(ctx, dir + CAMDIR_STATE) == 2) {
            const s32 m = g_s32(ctx, dir + CAMDIR_MODE);
            if (m == 6) return;
            if ((u32)(m - 7) <= 1u) return;
        }
        guest_call(ctx, K_CameraDirector_SetCameraMode, dir, 1);
    }
}

/* PSO3_TCardCameraDirector_UpdateTalkingSeat(dir) (original: 0x80254D88, 129 ins; 0x40 frame):
 * decides which seat the "talking" camera follows and stores it in small data -0x4348 (-1 = none).
 * A seat whose chat target is busy gives -1.  Otherwise, for dir+0x20 in 1..3, in a card battle the
 * value is 0 if the float at table+0x48 is > the threshold (r2-0x3F48) else -1; outside card battle
 * the seats with a value above the threshold are collected in a frame array (sp+8), and a newly set
 * seat (compared with the 4 flags at 0x804EB7E0, which are then overwritten) is stored. */
void port_TCardCameraDirector_UpdateTalkingSeat(CPUState* ctx) {
    enum { FRAME = 0x40, ARR = 8 };
    const u32 dir = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    int done = 0;
    if (guest_call(ctx, K_Scene_IsCardBattle) != 0) {
        const u32 idx = (u32)(s32)(s16)(guest_call(ctx, K_Battle_GetLocalPlayerIndex) & 0xFFFFu);
        const u32 pc = guest_call(ctx, K_PlayerBattleCtx_GetIfNotInBattle, idx);
        if (pc != 0 && guest_call(ctx, K_ChatTarget_IsBusy, pc) != 0) {
            g_w32(ctx, TALKING_SEAT, 0xFFFFFFFFu);
            done = 1;
        }
    } else {
        for (u32 i = 0; i < 4 && !done; i++) {
            const u32 pc = guest_call(ctx, K_PlayerBattleCtx_GetIfNotInBattle, i);
            if (pc != 0 && guest_call(ctx, K_ChatTarget_IsBusy, pc) != 0) {
                g_w32(ctx, TALKING_SEAT, 0xFFFFFFFFu);
                done = 1;
            }
        }
    }
    if (!done) {
        const s32 state = g_s32(ctx, dir + CAMDIR_STATE);
        if (state == 1 || state == 2 || state == 3) {
            const f32 thr = R2F(-0x3F48);  /* f32 0.1: talking level threshold */
            if (guest_call(ctx, K_Scene_IsCardBattle) != 0) {
                const f32 v = g_f32(ctx, K_BattleCardTable + 0x48);
                g_w32(ctx, TALKING_SEAT, (v > thr) ? 0u : 0xFFFFFFFFu);
            } else {
                for (u32 i = 0; i < 4; i++) g_w32(ctx, sp + ARR + i * 4, 0);
                int any = 0;
                for (u32 i = 0; i < 4; i++) {
                    const s32 t = (s32)guest_call(ctx, K_BattleTable_Get8ForPlayer, i, 0);
                    if (t >= 0) {
                        const f32 v = g_f32(ctx, K_BattleCardTable + (u32)t * SEAT_STRIDE + SEATCARD_FLOAT);
                        if (v > thr) { any = 1; g_w32(ctx, sp + ARR + (u32)t * 4, 1); }
                    }
                }
                if (!any) {
                    for (u32 i = 0; i < 4; i++) g_w32(ctx, K_TalkingSeatTbl + i * 4, 0);
                    g_w32(ctx, TALKING_SEAT, 0xFFFFFFFFu);
                } else {
                    for (u32 i = 0; i < 4; i++) {
                        const u32 cur = g_u32(ctx, sp + ARR + i * 4);
                        if (g_u32(ctx, K_TalkingSeatTbl + i * 4) == 0 && cur != 0) g_w32(ctx, TALKING_SEAT, i);
                        g_w32(ctx, K_TalkingSeatTbl + i * 4, cur);
                    }
                }
            }
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* TCardCameraDirector fields (named in readability round 3). */
enum {
    CAMDIR_NEW_CFG = 0x50,   /* pending camera config word, committed to the current config (+0x5C) */
};

/* PSO3_TCardCameraDirector_Update(dir) (original: 0x80254F8C, 173 ins; 0x20 frame): per-frame update
 * of the battle camera director.  First time (dir+0xE8 bit 1 clear, dir+0x48 == 0, source block
 * 0x804EBF68 has a positive count) copies the shot tables from the source block into the director
 * data block and sets the bit.  Then: tracks the talking seat, counts down the pending-shot delay
 * (dir+0xCC), begins the shot dir+0x1C, updates the idle counter of seat dir+0x48
 * (0x804E9C80[seat]: 0x2710 = reset, else +1) and, in state 1, the camera fields; finally the
 * override and the event-target resolution and, when resolved, MapEventToShot / ApplyShotChange /
 * CommitShotState. */
void port_TCardCameraDirector_Update(CPUState* ctx) {
    enum { IDLE_CNT = 0x5B90, SEAT_FLAGS = 0x5A28 };
    const u32 dir = ctx->gpr[3];
    const u32 base = K_DirectorBase;
    if (g_u32(ctx, dir + CAMDIR_TARGET_OBJ) == 0) return;
    if (g_s32(ctx, dir + CAMDIR_SEAT) == 0 && !(g_u32(ctx, dir + CAMDIR_FLAGS) & 2)) {
        const u32 src = K_DirectorSrc;
        if ((s32)g_u32(ctx, src + 4) <= 0) return;
        guest_call(ctx, K_memmove, DIR_COPY_BYTE, src + 0xB, 1);
        guest_call(ctx, K_memmove, base + 0x5BA0, src + 0x1AB8, 0x90);
        guest_call(ctx, K_memmove, base + 0x5CC0, src + 0x1B48, 0x90);
        guest_call(ctx, K_memmove, base + 0x5D50, src + 0x118, 0x1400);
        guest_call(ctx, K_memmove, base + 0x7150, src + 0x1518, 0x5A0);
        guest_call(ctx, K_memmove, base + 0x5C30, src + 0x1BD8, 0x90);
        g_w32(ctx, dir + CAMDIR_FLAGS, g_u32(ctx, dir + CAMDIR_FLAGS) | 2);
    }
    if (!(g_u32(ctx, dir + CAMDIR_FLAGS) & 2)) return;

    /* track which seat is talking */
    guest_call(ctx, K_CameraDirector_UpdateTalkingSeat, dir);
    if (g_s32(ctx, dir + CAMDIR_SHOT_PENDING) != 0) {
        if (guest_call(ctx, K_Object_Check6B, g_u32(ctx, dir + CAMDIR_TARGET_OBJ)) != 0) return;
        const s32 left = g_s32(ctx, dir + CAMDIR_SHOT_DELAY) - 1;
        g_w32(ctx, dir + CAMDIR_SHOT_DELAY, (u32)left);
        if (left <= 0) {
            guest_call(ctx, K_CameraDirector_SetCameraMode, dir, 1);
            g_w32(ctx, dir + CAMDIR_SHOT_DELAY, 0x14);
            g_w32(ctx, dir + CAMDIR_SHOT_PENDING, 0);
        }
    }
    guest_call(ctx, K_CameraDirector_BeginShot, dir, g_u32(ctx, dir + CAMDIR_SHOT));

    if (g_s32(ctx, dir + CAMDIR_STATE) == 1) {
        for (u32 i = 0; i < 4; i++) {
            const s32 t = (s32)guest_call(ctx, K_BattleTable_Get8ForPlayer, i, 0);
            if (t < 0) continue;
            const u32 e = K_BattleSeatTable + (u32)t * SEAT_STRIDE;
            const s32 h0 = g_s16(ctx, e + SEAT_STICK_X), h1 = g_s16(ctx, e + SEAT_STICK_Y);
            const u32 cnt = base + IDLE_CNT + g_u32(ctx, dir + CAMDIR_SEAT) * 4;
            if (h0 != 0 || h1 != 0) {
                g_w32(ctx, cnt, 0);
            } else {
                const u32 pad = e + SEAT_PAD_STATE;
                if (guest_call(ctx, K_Pad_IsPressedRepeatWithStick, pad, 0xF0, 6, 1) != 0 ||
                    guest_call(ctx, K_Pad_IsPressed, pad, 6) != 0) {
                    g_w32(ctx, base + IDLE_CNT + g_u32(ctx, dir + CAMDIR_SEAT) * 4, 0x2710);
                } else {
                    const u32 a = base + IDLE_CNT + g_u32(ctx, dir + CAMDIR_SEAT) * 4;
                    g_w32(ctx, a, g_u32(ctx, a) + 1);
                }
            }
        }
        if (g_s32(ctx, dir + CAMDIR_FIELD_78) != 0xD) {
            guest_call(ctx, K_Object_SetFieldC4, g_u32(ctx, dir + SHOT_SLOT_PANEL), g_u32(ctx, dir + CAMDIR_NEW_CFG));
            guest_call(ctx, K_Object_SetFieldC8, g_u32(ctx, dir + SHOT_SLOT_PANEL), g_u32(ctx, dir + 0x54));
        }
    } else {
        g_w32(ctx, base + IDLE_CNT + g_u32(ctx, dir + CAMDIR_SEAT) * 4, 0x2710);
    }
    if (g_s32(ctx, dir + CAMDIR_STATE) == 3 && g_u32(ctx, dir + SHOT_SLOT_CAM_B) != 0) {
        const u32 a = base + SEAT_FLAGS + g_u32(ctx, dir + CAMDIR_SEAT) * 4;
        const u32 v = g_u32(ctx, a);
        if (v & 2) g_w32(ctx, a, v & ~2u);
    }
    /* switch camera mode if an override applies, then resolve the event target and apply the shot */
    guest_call(ctx, K_CameraDirector_UpdateCameraOverride, dir);
    if (guest_call(ctx, K_CameraDirector_ResolveEventTarget, dir) == 0) {
        guest_call(ctx, K_CameraDirector_MapEventToShot, dir);
        guest_call(ctx, K_CameraDirector_ApplyShotChange, dir);
        guest_call(ctx, K_CameraDirector_CommitShotState, dir);
    }
}

/* =====================================================================================
 * SKIPPED (not ported):
 *   0x80253800 PSO3_Cutscene_BeginShot (877 ins): two jump tables (0x8047D44C by shot kind 0..0xE,
 *   0x8047D400 by scene id 0..0x12), fifteen cases that build float vectors in a 0x1C0 frame and hand
 *   frame addresses to constructors; too large to port exactly without the table contents verified.
 * ===================================================================================== */
