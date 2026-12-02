/* rp1b - region-specific functions (they differ between the PAL, USA and Japan discs), ported from the PAL code:
 * the team-list request and a two-item menu of the lobby, the movie player's per-frame loop (TMovie_Update with its
 * abort poll and present step), the movie player block setup (named PSO3_Str_AllocDup) and the disc-error
 * message language setup.
 *
 *   0x80095ED4 PSO3_Lobby_TeamWindowE6Request      0x80096044 PSO3_Window_BuildMenuWithItems
 *   0x800A14D8 PSO3_TMovie_PresentFrame            0x800A1828 PSO3_Str_AllocDup
 *   0x800A1B04 PSO3_TMovie_PollAbortInput          0x800A1C90 PSO3_TMovie_Update
 *   0x800A3210 PSO3_DiscError_ConfigureLanguage
 *
 * Host hooks: none of these seven is hooked itself. TMovie_PollAbortInput / TMovie_Update call
 * PSO3_TMovie_IsPlaybackFinished (0x800A1488) and PSO3_TMovie_DecodeNextFrame (0x800A1674), which the host movie
 * player always hooks (port/sys/mov.c movie_hook_active; they fall back to the original for a non-credits movie).
 * The calls below go through guest_call, so those hooks apply exactly as for the original's calls.
 */
#include "port.h"

/* ---- small-data globals ---- */
static const u32 G_LOBBY_TEAM_ARG   = G_NET_OBJECT;  /* argument of the E6 team-list request */
static const u32 G_LOBBY_MENU_STATE = G_LOBBY_MENU_STATE_8057C588;  /* the lobby menu state machine's state */
static const u32 G_LOBBY_WIN_A      = SMALL_DATA_BELOW(0x5944);  /* a lobby menu window (closed before the new menu opens) */
static const u32 G_LOBBY_WIN_MENU   = SMALL_DATA_BELOW(0x5940);  /* the lobby's current menu window */
static const u32 G_MOVIE_CFG_SELECT = SMALL_DATA_BELOW(0x7CCC);  /* non-zero: movie config set A, zero: set B */
static const u32 G_MOVIE_BUF_SIZE   = G_MOVIE_BUF_SIZE_8057C6C8;  /* movie config: size of the player work buffer */
static const u32 G_MOVIE_RATE_A     = SMALL_DATA_BELOW(0x5854);  /* movie config: frame rate used when the VI query answers 1 */
static const u32 G_MOVIE_RATE_B     = SMALL_DATA_BELOW(0x5850);  /* movie config: frame rate otherwise */
static const u32 G_MOVIE_CFG_C      = SMALL_DATA_BELOW(0x584C);  /* movie config words copied into the player params */
static const u32 G_MOVIE_CFG_D      = SMALL_DATA_BELOW(0x5848);
static const u32 G_MOVIE_CFG_E      = SMALL_DATA_BELOW(0x5844);
static const u32 G_MOVIE_OPEN_FN    = SMALL_DATA_BELOW(0x4CD0);  /* function pointer: open the decoder with the params */
static const u32 G_MOVIE_OUT_A      = G_NJ_XFB_A;  /* output buffers handed to TMovie_SetOutputBuffers */
static const u32 G_MOVIE_OUT_B      = G_NJ_XFB_B;
static const u32 G_LANGUAGE         = G_GAME_FONT_SINGLE_BYTE_OK;  /* the game's language index (0..4) */

/* ---- read-only data ---- */
static const u32 K_PAD_MAIN         = G_PAD_MAIN;  /* the pad block 0x804A2AC8 + 0x20 (pad 1 state) */
static const u32 K_I2F_BIAS         = G_I2F_BIAS;  /* double 0x4330000080000000 (int-to-float bias) */
static const u32 K_CAM_EYE          = G_CAM_EYE;  /* 3 words each: the camera of the fallback present path */
static const u32 K_CAM_TARGET       = G_CAM_TARGET;
static const u32 K_CAM_UP           = G_CAM_UP;
static const u32 K_DISCERR_TEXTS    = G_DISCERR_TEXTS;  /* 5 languages x 2 string pointers */

/* ---- callees ---- */
static const u32 FN_LOBBY_SHOWMENUWIDGET = PSO3_Lobby_ShowMenuWidget_0xcf;
static const u32 FN_TLOBBY_CLOSETEAMWINS = PSO3_TLobby_CloseTeamWindows;
static const u32 FN_NET_SNDE6_REQLIST    = PSO3_Net_SndE6_00_RequestList;
static const u32 FN_WINMENU_STARTCLOSE   = PSO3_TWindowMenu_StartClose;
static const u32 FN_UILAYOUT_WIDGETPOS   = PSO3_UiLayout_GetWidgetPos;
static const u32 FN_WINMENU_CREATE4      = PSO3_TWindowMenu_Create4;
static const u32 FN_TEXT_GROUP6          = PSO3_Text_GetGroup6_Thunk;
static const u32 FN_WINDOW_ADDITEM       = PSO3_TWindow_AddItem;
static const u32 FN_WINMENU_FIT          = PSO3_TWindowMenu_FitToEntries;
static const u32 FN_WINDOW_LAYOUTSCROLL  = PSO3_TWindow_LayoutEntriesScroll;
static const u32 FN_WINDOW_SETFLAG74B0   = PSO3_TWindow_SetFlag74Bit0;
static const u32 FN_WINBASE_SETPRIORITY  = PSO3_TWindowBase_SetPriorityAndReinsert;
static const u32 FN_VIDEO_PRESENTYUV     = PSO3_Video_PresentYuvFrame_Thunk;
static const u32 FN_GX_DRAWFBQUAD        = PSO3_Gx_DrawFramebufferTexQuad_Thunk;
static const u32 FN_GFX_FRAMECOPYTEX     = PSO3_Gfx_CreateFrameCopyTex_Thunk;
static const u32 FN_MEMSET               = SDK_memset;
static const u32 FN_MOVIE_CFG_A          = PSO3_Net_InitConfigGlobals;  /* PSO3_Net_InitConfigGlobals (movie config set A) */
static const u32 FN_MOVIE_CFG_B          = PSO3_Net_InitConfigGlobalsB;  /* PSO3_Net_InitConfigGlobalsB (movie config set B) */
static const u32 FN_SYSHEAP_ALLOC        = PSO3_SysHeap_Alloc_8038CF94;
static const u32 FN_STRCPY               = SDK_strcpy;
static const u32 FN_VI_MODE_QUERY        = 0x8031D0DCu;  /* unnamed SDK VI query (interrupt-guarded) */
static const u32 FN_GLOBAL_GET4E2F       = PSO3_Global_Get4e2f;  /* PSO3_Global_Get4e2f: the byte at r13-0x4E2F */
static const u32 FN_PAD_ISPRESSED        = PSO3_Pad_IsPressed;  /* PSO3_Pad_IsPressed(pad, mask) */
static const u32 FN_PAD_ISHELD           = PSO3_Pad_IsHeld;  /* PSO3_Pad_IsHeld(pad, mask) */
static const u32 FN_PAD_RECALIBRATE      = PSO3_Pad_RecalibrateOnReconnect_800C9074;
static const u32 FN_DISC_POLLERROR       = PSO3_Disc_PollError_800C96DC;  /* PSO3_Disc_PollError (s8 result) */
static const u32 FN_MOVIE_ISFINISHED     = PSO3_TMovie_IsPlaybackFinished;  /* PSO3_TMovie_IsPlaybackFinished (host-hooked) */
static const u32 FN_EXITREASON_SET       = PSO3_ExitReason_Set;
static const u32 FN_MOVIE_SETDISCERR     = PSO3_TMovie_SetDiscErrorFlag;
static const u32 FN_UIOBJ_MARKDELETE     = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 FN_FRAME_END            = PSO3_Frame_End_800FC81C;
static const u32 FN_MOVIE_SETOUTBUFS     = PSO3_TMovie_SetOutputBuffers;
static const u32 FN_DISC_STATUSSCREEN    = PSO3_Disc_DrawStatusScreen;
static const u32 FN_MOVIE_POLLABORT      = PSO3_TMovie_PollAbortInput;
static const u32 FN_NJ_APPLYVIEWPORT     = PSO3_Nj_ApplyViewport_8038B558;
static const u32 FN_PAD_UPDATE           = PSO3_Pad_Update_800C97E8;
static const u32 FN_INPUT_UPDATEFRAME    = PSO3_Input_UpdateFrame_800C9790;
static const u32 FN_MOVIE_DECODENEXT     = PSO3_TMovie_DecodeNextFrame;  /* PSO3_TMovie_DecodeNextFrame (host-hooked) */
static const u32 FN_MOVIE_PRESENTFRAME   = PSO3_TMovie_PresentFrame;
static const u32 FN_NJ_FRAME_CALLBACK    = 0x8038B740u;  /* unnamed: calls the function pointer at r13-0x3208 if set */
static const u32 FN_NJ_PERSPECTIVE       = 0x80384BB4u;  /* unnamed Ninja projection setup (r3 angle, f1..f3) */
static const u32 FN_NJ_LOOKAT            = 0x8038499Cu;  /* unnamed: MTXLookAt on the Ninja view matrix */
static const u32 FN_MOVIE_WAITRETRACE    = PSO3_TMovie_WaitRetrace;
static const u32 FN_DISCERR_SETLANG      = SDK_Disc_DrawErrorMessage;  /* Disc_DrawErrorMessage (takes the language code) */
static const u32 FN_DISCERR_SETTEXT      = 0x803E0AA4u;  /* unnamed: set disc-error text slot r3 to string r4 */

/* ---- TMovie object (the UI object that owns a movie) ---- */
enum {
    TMOVIE_FILE   = 0x1C,   /* non-zero once the movie file is open */
    TMOVIE_PLAYER = 0x20,   /* the player block (below) */
    TMOVIE_DIRECT = 0x48,   /* non-zero: present directly, without setting up the camera first */
};
/* ---- movie player block ---- */
enum {
    PLAYER_STATE    = 0x04,  /* cleared on setup; also the decoder object (vtable at +0, method +0x28 = pause(int)) */
    PLAYER_PARAMS   = 0x08,  /* decoder parameter block: +0 frame rate (f32), +4/+8/+0xC config words */
    PLAYER_FRAMES   = 0x7C,  /* > 0: a picture is ready for the framebuffer-quad path */
    PLAYER_WORKBUF  = 0x9C,  /* the work buffer from the system heap (0 = no movie) */
    PLAYER_NAME     = 0xA4,  /* the movie file name (strcpy'd) */
    PLAYER_FIELD_C4 = 0xC4,  /* cleared on setup */
    PLAYER_FIELD_C8 = 0xC8,  /* set to 1 on setup */
    PLAYER_YUV      = 0xCC,  /* non-zero: the picture is presented as a YUV frame */
};

/* ---- decoder parameter block (player + PLAYER_PARAMS) ---- */
enum {
    PARAMS_RATE  = 0x0,   /* f32 frame rate */
    PARAMS_CFG_C = 0x4,
    PARAMS_CFG_D = 0x8,
    PARAMS_CFG_E = 0xC,
};
/* ---- stack slots ---- */
enum {
    STK_I2F_HI    = 0x08,  /* PlayerSetup: high word of the int-to-float double (0x43300000) */
    STK_I2F_LO    = 0x0C,  /* PlayerSetup: low word (rate ^ 0x80000000) */
    STK_CAM_UP    = 0x08,  /* TMovie_Update: camera up vector (3 words) */
    STK_CAM_TGT   = 0x14,  /* TMovie_Update: camera target vector */
    STK_CAM_EYE   = 0x20,  /* TMovie_Update: camera eye vector */
    STK_TEXT_TAB  = 0x08,  /* DiscError_ConfigureLanguage: copy of the 5x2 string-pointer table */
};
#define PAD_BTN_START        4u      /* pad button mask: Start */
#define PAD_BTN_CANCEL       8u      /* pad button mask pressed for the cancel combo */
#define PAD_BTN_CANCEL_BLOCK 0x402u  /* pad buttons that, when held, block the cancel combo */
#define MOVIE_PERSPECTIVE_ANGLE 0x4Bu /* projection angle passed to the Ninja perspective setup */
#define PLAYER_VT_PAUSE      0x28    /* decoder vtable method: pause(int) */
#define MOVIE_I2F_HI_WORD    0x43300000u /* high word of the int-to-float bias double */
#define MOVIE_I2F_SIGN       0x80000000u /* sign flip of the integer rate */
#define F32_NEG_300  (GUEST_R2 - 0x6E68) /* f32 -300.0: window draw priority */
#define F32_PERSP_A  (GUEST_R2 - 0x6DF8) /* f32 1.1333334: projection parameter */
#define F32_PERSP_B  (GUEST_R2 - 0x6DF4) /* f32 1.0: projection parameter */
#define F32_PERSP_C  (GUEST_R2 - 0x6DF0) /* f32 21000.0: far plane */

static inline void set_f(CPUState* ctx, int r, float v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

/* PSO3_Lobby_TeamWindowE6Request() (original: 0x80095ED4, 14 ins): shows lobby message widget 4, closes the team
 * windows, sends the E6 "request team list" packet with the argument at r13-0x59B0 and sets the lobby menu state to
 * 0x1C. Returns the packet sender's r3. Host effect: sends a network packet. */
void port_Lobby_TeamWindowE6Request(CPUState* ctx) {
    guest_call(ctx, FN_LOBBY_SHOWMENUWIDGET, 4u);
    guest_call(ctx, FN_TLOBBY_CLOSETEAMWINS);                 /* takes no argument (r3 passes through) */
    guest_call(ctx, FN_NET_SNDE6_REQLIST, g_u32(ctx, G_LOBBY_TEAM_ARG));
    g_w32(ctx, G_LOBBY_MENU_STATE, 0x1C);
}

/* PSO3_Window_BuildMenuWithItems(flag) (original: 0x80096044, 44 ins): starts closing the window at r13-0x5944,
 * opens a new 2-column menu window at layout position 0xC2 (kept at r13-0x5940) with the text-group-6 items 0x59
 * (id 0) and 0x5A (id 1), fits and lays it out, sets its flag bit 0 and its draw priority (r2-0x6E68). Then the
 * lobby menu state becomes 0x23 if flag != 0, else 0x22. Returns r3 = 0 if flag != 0, else -1 (the addic/subfe
 * idiom's leftover). */
void port_Window_BuildMenuWithItems(CPUState* ctx) {
    const u32 flag = ctx->gpr[3];
    guest_call(ctx, FN_WINMENU_STARTCLOSE, g_u32(ctx, G_LOBBY_WIN_A));
    const u32 pos = guest_call(ctx, FN_UILAYOUT_WIDGETPOS, 0xC2u);
    g_w32(ctx, G_LOBBY_WIN_MENU, guest_call(ctx, FN_WINMENU_CREATE4, pos, 2u));
    for (u32 item = 0; item < 2; item++) {
        const u32 text = guest_call(ctx, FN_TEXT_GROUP6, 0x59u + item);
        guest_call(ctx, FN_WINDOW_ADDITEM, g_u32(ctx, G_LOBBY_WIN_MENU), text, 6u, item);
    }
    guest_call(ctx, FN_WINMENU_FIT, g_u32(ctx, G_LOBBY_WIN_MENU));
    guest_call(ctx, FN_WINDOW_LAYOUTSCROLL, g_u32(ctx, G_LOBBY_WIN_MENU));
    guest_call(ctx, FN_WINDOW_SETFLAG74B0, g_u32(ctx, G_LOBBY_WIN_MENU));
    const u32 win = g_u32(ctx, G_LOBBY_WIN_MENU);
    set_f(ctx, 1, g_f32(ctx, F32_NEG_300));
    guest_call(ctx, FN_WINBASE_SETPRIORITY, win);
    const u32 r3 = flag != 0 ? 0u : 0xFFFFFFFFu;
    g_w32(ctx, G_LOBBY_MENU_STATE, r3 + 0x23);
    ctx->gpr[3] = r3;
}

/* PSO3_TMovie_PresentFrame(player) (original: 0x800A14D8, 21 ins): puts the current movie picture on screen.
 * No work buffer: returns 1. A YUV player presents through PSO3_Video_PresentYuvFrame_Thunk; otherwise, if a
 * picture is ready (+0x7C > 0), it is drawn as a framebuffer texture quad. Returns the callee's r3 (1), or the
 * player pointer unchanged when nothing was drawn. Host effect: draws (GX). */
void port_TMovie_PresentFrame(CPUState* ctx) {
    const u32 player = ctx->gpr[3];
    if (g_u32(ctx, player + PLAYER_WORKBUF) == 0) {
        ctx->gpr[3] = 1;
    } else if (g_s32(ctx, player + PLAYER_YUV) != 0) {
        guest_call(ctx, FN_VIDEO_PRESENTYUV, player);
    } else if (g_s32(ctx, player + PLAYER_FRAMES) > 0) {
        guest_call(ctx, FN_GX_DRAWFBQUAD, player);
    }
}

/* PSO3_Str_AllocDup(player, name) (original: 0x800A1828, 71 ins) - really the movie player block setup:
 * makes the frame-copy texture, clears +4..+0xCB, loads movie config set A or B (r13-0x7CCC), allocates the work
 * buffer (size r13-0x5858) into +0x9C. On success: +4 = 0, +0xC8 = 1, +0xC4 = 0, copies the file name to +0xA4,
 * fills the decoder params at +8 (frame rate = r13-0x5854 if the VI query returns 1, else r13-0x5850, converted
 * to float through the 0x43300000 bias words at sp+8/sp+0xC; then the three config words) and calls the open
 * function at r13-0x4CD0 (params, the integer rate). Returns that function's r3, or 0 when the allocation failed.
 * Leaves f1 = the bias constant (lfd f1) on the success path, as the original. */
void port_Str_AllocDup(CPUState* ctx) {
    const u32 player = ctx->gpr[3], name = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* make the frame-copy texture, clear the block, load the movie config set */
    guest_call(ctx, FN_GFX_FRAMECOPYTEX);
    guest_call(ctx, FN_MEMSET, player + 4, 0u, 0xC8u);
    if (g_s32(ctx, G_MOVIE_CFG_SELECT) != 0) guest_call(ctx, FN_MOVIE_CFG_A);
    else guest_call(ctx, FN_MOVIE_CFG_B);
    /* allocate the player work buffer; no buffer means no movie */
    g_w32(ctx, player + PLAYER_WORKBUF, guest_call(ctx, FN_SYSHEAP_ALLOC, g_u32(ctx, G_MOVIE_BUF_SIZE)));
    if (g_u32(ctx, player + PLAYER_WORKBUF) != 0) {
        g_w32(ctx, player + PLAYER_STATE, 0);
        g_w32(ctx, player + PLAYER_FIELD_C8, 1);
        g_w32(ctx, player + PLAYER_FIELD_C4, 0);
        guest_call(ctx, FN_STRCPY, player + PLAYER_NAME, name);
        const u32 params = player + PLAYER_PARAMS;
        const u32 rate = guest_call(ctx, FN_VI_MODE_QUERY) == 1 ? g_u32(ctx, G_MOVIE_RATE_A)
                                                                : g_u32(ctx, G_MOVIE_RATE_B);
        /* int -> float: the double {0x43300000, rate ^ 0x80000000} minus the bias, rounded to single */
        g_w32(ctx, sp + STK_I2F_HI, MOVIE_I2F_HI_WORD);
        g_w32(ctx, sp + STK_I2F_LO, rate ^ MOVIE_I2F_SIGN);
        union { u64 u; f64 d; } bias, biased;
        bias.u = ((u64)g_u32(ctx, K_I2F_BIAS) << 32) | g_u32(ctx, K_I2F_BIAS + 4);
        biased.u = ((u64)g_u32(ctx, sp + STK_I2F_HI) << 32) | g_u32(ctx, sp + STK_I2F_LO);
        ctx->fpr[1] = bias.d;                                 /* lfd f1 (ps1 untouched) */
        const f32 frate = (f32)(biased.d - bias.d);
        ctx->fpr[0] = frate; ctx->ps1[0] = frate;
        union { f32 f; u32 u; } fb = { frate };
        g_w32(ctx, params + PARAMS_RATE, fb.u);
        g_w32(ctx, params + PARAMS_CFG_C, g_u32(ctx, G_MOVIE_CFG_C));
        g_w32(ctx, params + PARAMS_CFG_D, g_u32(ctx, G_MOVIE_CFG_D));
        g_w32(ctx, params + PARAMS_CFG_E, g_u32(ctx, G_MOVIE_CFG_E));
        /* open the decoder with (params, integer rate) */
        const u32 open = g_u32(ctx, G_MOVIE_OPEN_FN);
        ctx->gpr[12] = open;
        guest_call(ctx, open, params, rate);
    }
    port_frame_leave(ctx, 0x20);
}

/* the "0x8 pressed while 0x402 is not held" part of the abort test (pad 1) */
static int pad_cancel_combo(CPUState* ctx) {
    return guest_call(ctx, FN_PAD_ISPRESSED, K_PAD_MAIN, PAD_BTN_CANCEL) != 0 &&
           guest_call(ctx, FN_PAD_ISHELD, K_PAD_MAIN, PAD_BTN_CANCEL_BLOCK) == 0;
}

/* PSO3_TMovie_PollAbortInput(movie) (original: 0x800A1B04, 96 ins): should the movie stop this frame?
 * Mode = (s8) the byte at r13-0x4E2F:
 *   0: stop on pad-1 Start (0x4), on 0x8 pressed without 0x402 held, on a pad reconnect/reset, on a disc error, or
 *      when the player says the movie is finished - then sets the exit reason to 2;
 *   1: the same tests (reconnect polled first, disc error tested before the 0x8 test) - and when it stops because
 *      of a disc error (polled again) or a reconnect, sets the movie's disc-error flag;
 *   other: never stops.
 * Returns 1 = stop, 0 = keep playing. Host effect: reads the pad (through the Pad_* callees). */
void port_TMovie_PollAbortInput(CPUState* ctx) {
    const u32 movie = ctx->gpr[3];
    const s32 mode = (s8)guest_call(ctx, FN_GLOBAL_GET4E2F);
    u32 stop = 0;
    if (mode == 0) {
        const int abort = guest_call(ctx, FN_PAD_ISPRESSED, K_PAD_MAIN, PAD_BTN_START) != 0 ||
                          pad_cancel_combo(ctx) ||
                          guest_call(ctx, FN_PAD_RECALIBRATE) != 0 ||
                          (s8)guest_call(ctx, FN_DISC_POLLERROR) != 0 ||
                          guest_call(ctx, FN_MOVIE_ISFINISHED, g_u32(ctx, movie + TMOVIE_PLAYER)) != 0;
        if (abort) {
            guest_call(ctx, FN_EXITREASON_SET, 2u);
            stop = 1;
        }
    } else if (mode == 1) {
        const u32 reconnect = guest_call(ctx, FN_PAD_RECALIBRATE);
        const int abort = guest_call(ctx, FN_PAD_ISPRESSED, K_PAD_MAIN, PAD_BTN_START) != 0 ||
                          (s8)guest_call(ctx, FN_DISC_POLLERROR) != 0 ||
                          pad_cancel_combo(ctx) ||
                          reconnect != 0 ||
                          guest_call(ctx, FN_MOVIE_ISFINISHED, g_u32(ctx, movie + TMOVIE_PLAYER)) != 0;
        if (abort) {
            if ((s8)guest_call(ctx, FN_DISC_POLLERROR) != 0 || reconnect != 0) guest_call(ctx, FN_MOVIE_SETDISCERR);
            stop = 1;
        }
    }
    ctx->gpr[3] = stop;
}

/* the decoder object's method +0x28 (pause / resume, r4 = 1 while the disc status screen is up) */
static void player_decoder_pause(CPUState* ctx, u32 movie, u32 paused) {
    const u32 dec = g_u32(ctx, g_u32(ctx, movie + TMOVIE_PLAYER) + PLAYER_STATE);
    if (dec == 0) return;
    const u32 vtable = g_u32(ctx, dec);
    const u32 fn = g_u32(ctx, vtable + PLAYER_VT_PAUSE);
    ctx->gpr[5] = vtable;
    ctx->gpr[12] = fn;
    guest_call(ctx, fn, dec, paused);
}

/* PSO3_TMovie_Update(movie) (original: 0x800A1C90, 109 ins): the blocking movie loop. Without an open file or a
 * player the object just marks itself for deletion. Otherwise: two Frame_Ends, set the output buffers, then loop
 * until PSO3_TMovie_PollAbortInput says stop (then mark for deletion and return):
 *   - Disc_DrawStatusScreen() != 0 (normal play): poll abort, resume the decoder (method +0x28, 0), apply the
 *     viewport, update the pad and input, decode the next frame, then present it - directly when +0x48 is set
 *     (followed by the Ninja frame callback 0x8038B740), else after a projection (0x4B, r2-0x6DF8/-0x6DF4/-0x6DF0)
 *     and a look-at camera built from the three vectors at 0x803EB3A8 / B4 / C0 copied to sp+0x20 / 0x14 / 8,
 *     followed by Frame_End;
 *   - else (the disc status screen is up): pause the decoder (method +0x28, 1), wait two retraces right after
 *     normal play, else Frame_End.
 * Host effects: draws, reads the pad, waits for retrace. The loop only ends through PollAbortInput (the movie
 * finishing counts), so on a player that never finishes and no input it does not terminate - as the original. */
void port_TMovie_Update(CPUState* ctx) {
    const u32 movie = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    if (g_u32(ctx, movie + TMOVIE_FILE) == 0 || g_u32(ctx, movie + TMOVIE_PLAYER) == 0) {
        guest_call(ctx, FN_UIOBJ_MARKDELETE, movie);
        port_frame_leave(ctx, 0x40);
        return;
    }
    /* flush two frames and hand the XFB buffers to the player */
    guest_call(ctx, FN_FRAME_END);                            /* r3 passes through, as in the original */
    guest_call(ctx, FN_FRAME_END);
    guest_call(ctx, FN_MOVIE_SETOUTBUFS, g_u32(ctx, G_MOVIE_OUT_A), g_u32(ctx, G_MOVIE_OUT_B));
    int was_playing = 1;
    for (;;) {
        if (guest_call(ctx, FN_DISC_STATUSSCREEN) != 0) {
            was_playing = 1;
            if (guest_call(ctx, FN_MOVIE_POLLABORT, movie) != 0) break;
            player_decoder_pause(ctx, movie, 0);
            guest_call(ctx, FN_NJ_APPLYVIEWPORT);
            guest_call(ctx, FN_PAD_UPDATE);
            guest_call(ctx, FN_INPUT_UPDATEFRAME);
            /* decode the next picture, then present it */
            guest_call(ctx, FN_MOVIE_DECODENEXT, g_u32(ctx, movie + TMOVIE_PLAYER));
            if (g_s32(ctx, movie + TMOVIE_DIRECT) != 0) {
                guest_call(ctx, FN_MOVIE_PRESENTFRAME, g_u32(ctx, movie + TMOVIE_PLAYER));
                guest_call(ctx, FN_NJ_FRAME_CALLBACK);
                continue;
            }
            /* the camera vectors, copied to the frame (eye sp+0x20, target sp+0x14, up sp+8) */
            for (u32 i = 0; i < 3; i++) {
                g_w32(ctx, sp + STK_CAM_EYE + 4 * i, g_u32(ctx, K_CAM_EYE + 4 * i));
                g_w32(ctx, sp + STK_CAM_TGT + 4 * i, g_u32(ctx, K_CAM_TARGET + 4 * i));
                g_w32(ctx, sp + STK_CAM_UP + 4 * i, g_u32(ctx, K_CAM_UP + 4 * i));
            }
            /* the original's loads leave these registers set when it calls the projection setup */
            ctx->gpr[4] = g_u32(ctx, K_CAM_UP + 4);
            ctx->gpr[5] = g_u32(ctx, K_CAM_UP);
            ctx->gpr[6] = K_CAM_UP;
            ctx->gpr[7] = g_u32(ctx, K_CAM_TARGET + 8);
            ctx->gpr[8] = g_u32(ctx, K_CAM_TARGET + 4);
            ctx->gpr[9] = g_u32(ctx, K_CAM_TARGET);
            ctx->gpr[10] = g_u32(ctx, K_CAM_EYE + 8);
            ctx->gpr[11] = g_u32(ctx, K_CAM_EYE + 4);
            ctx->gpr[12] = g_u32(ctx, K_CAM_EYE);
            set_f(ctx, 1, g_f32(ctx, F32_PERSP_A));
            set_f(ctx, 2, g_f32(ctx, F32_PERSP_B));
            set_f(ctx, 3, g_f32(ctx, F32_PERSP_C));
            guest_call(ctx, FN_NJ_PERSPECTIVE, MOVIE_PERSPECTIVE_ANGLE);
            guest_call(ctx, FN_NJ_LOOKAT, sp + STK_CAM_EYE, sp + STK_CAM_TGT, sp + STK_CAM_UP);
            guest_call(ctx, FN_MOVIE_PRESENTFRAME, g_u32(ctx, movie + TMOVIE_PLAYER));
            guest_call(ctx, FN_FRAME_END);
        } else {
            /* disc status screen is up: pause the decoder and pace the frames */
            player_decoder_pause(ctx, movie, 1);
            if (was_playing) {
                guest_call(ctx, FN_MOVIE_WAITRETRACE);
                guest_call(ctx, FN_MOVIE_WAITRETRACE);
            } else {
                guest_call(ctx, FN_FRAME_END);
            }
            was_playing = 0;
        }
    }
    guest_call(ctx, FN_UIOBJ_MARKDELETE, movie);
    port_frame_leave(ctx, 0x40);
}

/* PSO3_DiscError_ConfigureLanguage() (original: 0x800A3210, 100 ins): sets the disc-error message system up for
 * the game's language (r13-0x5A04): the language code (0,1 -> 0, 2 -> 1, 3 -> 2, 4 -> 3, other -> 0) goes to
 * Disc_DrawErrorMessage; then the 5x2 string-pointer table 0x803EB65C is copied to sp+8..sp+0x2F and the pair of
 * the language (re-read; other -> pair 1) is set as text slots 1 and 2 (0x803E0AA4). Returns that callee's r3. */
void port_DiscError_ConfigureLanguage(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x30);
    const s32 lang = g_s32(ctx, G_LANGUAGE);
    u32 code;
    switch (lang) {
    case 2:  code = 1; break;
    case 3:  code = 2; break;
    case 4:  code = 3; break;
    default: code = 0; break;   /* 0, 1 and anything else */
    }
    /* tell the SDK error message system the language, then set the two text slots */
    guest_call(ctx, FN_DISCERR_SETLANG, code);
    for (u32 i = 0; i < 10; i++) g_w32(ctx, sp + STK_TEXT_TAB + 4 * i, g_u32(ctx, K_DISCERR_TEXTS + 4 * i));
    const s32 lang2 = g_s32(ctx, G_LANGUAGE);
    const u32 pair = (lang2 >= 0 && lang2 <= 4) ? (u32)lang2 : 1u;
    guest_call(ctx, FN_DISCERR_SETTEXT, 1u, g_u32(ctx, sp + STK_TEXT_TAB + 8 * pair));
    guest_call(ctx, FN_DISCERR_SETTEXT, 2u, g_u32(ctx, sp + STK_TEXT_TAB + 8 * pair + 4));
    port_frame_leave(ctx, 0x30);
}
