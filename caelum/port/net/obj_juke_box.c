/* Lobby jukebox readable ports (pso_ep3_caelum_jukebox.md). Porting them gives each one a port entry check in its
 * generated chunk (tools/port_entries.py), so the caelum_music.txt hooks (runtime/music_ext.h) also see callers in
 * the same chunk (PSO3_Sub6xBF_PlayBgm reaches PlayTrack with a goto). These ports are the stock behaviour. */
#include "port.h"

enum {
    JUKEBOX_SONGS = 0x34,              /* rows of the song menu, entries of the play table */
    JUKEBOX_PRICE = 100,               /* Meseta per song (also the BA spend amount in TObjJukeBox_Update) */
    JUKEBOX_SONG_TEXT = 0x178,         /* text group 2: label of song i = 0x178 + i */
    JUKEBOX_HELP_TEXT = 0x1AD,         /* text group 2: "Welcome to the Lobby Jukebox! Only 100 Meseta per song! ..." */
    JUKEBOX_ITEM_STYLE = 6,            /* menu item style passed to TWindow_AddItem[Disabled] */
    JUKEBOX_WIDGET_MENU = 0xE1,        /* UiLayout widget (position) of the song menu */
    JUKEBOX_WIDGET_HELP = 0xE3,        /* UiLayout widget (position) of the help window */
    JUKEBOX_TEXT_SELECT = 0x4C,        /* text group 2: menu title "Select" */
    JUKEBOX_HELP_LINE_ARG = 0x80,      /* third argument of TWindow_AddLine for the help text */
    JUKEBOX_SCROLL_ARG1_OFF = 0x2C30,  /* GUEST_R2 - x: f32 605.0, first float argument of the menu layout */
    JUKEBOX_SCROLL_ARG2_OFF = 0x2C2C   /* GUEST_R2 - x: f32 168.0, second float argument of the menu layout */
};
static const u32 K_JukeboxFiles = G_JUKEBOX_FILES;      /* 52 pointers to "mainthem.adx" .. "opa_opa.adx" */
static const u32 K_HelpWindowStyle = G_HELP_WINDOW_STYLE;   /* message-window style record (lis -0x7fbd; subi 0x29c0) */
static const u32 K_Text_GetGroup2 = PSO3_Text_GetGroup2, K_UiLayout_GetWidgetPos = PSO3_UiLayout_GetWidgetPos;
static const u32 K_TWindowMenu_CreateWithScroll_Thunk = PSO3_TWindowMenu_CreateWithScroll_Thunk, K_Object_Set74Bit100 = PSO3_Object_Set74Bit100;
static const u32 K_Global_Get3998 = PSO3_Global_Get3998, K_Flag_TestBit = PSO3_Flag_TestBit;
static const u32 K_TWindow_AddItemDisabled = PSO3_TWindow_AddItemDisabled, K_TWindow_AddItem = PSO3_TWindow_AddItem;
static const u32 K_TWindow_SetScrollBottom = PSO3_TWindow_SetScrollBottom, K_TWindow_LayoutEntriesScroll = PSO3_TWindow_LayoutEntriesScroll;
static const u32 K_TWindowMessage_New_b = PSO3_TWindowMessage_New_b, K_TWindow_AddLine = PSO3_TWindow_AddLine;
static const u32 K_BGM_PlayFile = PSO3_BGM_PlayFile_8013125C;

static void jbx_load_f32(CPUState* ctx, unsigned r, u32 addr) {
    union { u32 u; float f; } x = { g_u32(ctx, addr) };
    ctx->fpr[r] = ctx->ps1[r] = x.f;
}

/** 8030DDD8 PSO3_TObjJukeBox_CreateSongMenu (56 instructions). Builds the jukebox's scrolling song menu ("Select",
 *  52 rows): song i is listed when PSO3_Flag_TestBit(i) says it is unlocked, with its label (text group 2, 0x178 + i)
 *  and item id i, greyed out while the player's Meseta (PSO3_Global_Get3998) is below 100. Returns the window. */
void port_TObjJukeBox_CreateSongMenu(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x20);
    /* Window title and position, then the scrolling menu with one row per possible song. */
    ctx->gpr[31] = guest_call(ctx, K_Text_GetGroup2, JUKEBOX_TEXT_SELECT);                                  /* title "Select" */
    const u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, JUKEBOX_WIDGET_MENU);
    const u32 win = guest_call(ctx, K_TWindowMenu_CreateWithScroll_Thunk, pos, JUKEBOX_SONGS, ctx->gpr[31]);
    ctx->gpr[31] = win;
    guest_call(ctx, K_Object_Set74Bit100, win);
    /* Rows are greyed out when the player cannot afford a song. */
    const u32 meseta = guest_call(ctx, K_Global_Get3998);
    const u32 too_poor = meseta < JUKEBOX_PRICE;                  /* subfc / subfe / neg: 1 when below the price */
    ctx->gpr[29] = too_poor;
    /* One row per unlocked song: label from text group 2, item id = song number. */
    for (u32 song = 0; song < JUKEBOX_SONGS; song++) {
        ctx->gpr[30] = song;
        if (guest_call(ctx, K_Flag_TestBit, song) == 0) continue;
        const u32 label = guest_call(ctx, K_Text_GetGroup2, song + JUKEBOX_SONG_TEXT);
        guest_call(ctx, too_poor ? K_TWindow_AddItemDisabled : K_TWindow_AddItem, win, label, JUKEBOX_ITEM_STYLE, song);
    }
    /* Float arguments (f1, f2) for the scroll layout, then scroll to the bottom and lay out the rows. */
    jbx_load_f32(ctx, 1, G_QOPC_R2 - JUKEBOX_SCROLL_ARG1_OFF);
    jbx_load_f32(ctx, 2, G_QOPC_R2 - JUKEBOX_SCROLL_ARG2_OFF);
    guest_call(ctx, K_TWindow_SetScrollBottom, win);
    guest_call(ctx, K_TWindow_LayoutEntriesScroll, win);
    ctx->gpr[3] = win;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8030DD78 PSO3_TObjJukeBox_CreateHelpWindow (24 instructions). Opens the jukebox's message window (layout widget
 *  0xE3) with the help text (text group 2, 0x1AD). Returns the window. */
void port_TObjJukeBox_CreateHelpWindow(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    /* Message window at the help widget position, then its single help-text line. */
    const u32 pos = guest_call(ctx, K_UiLayout_GetWidgetPos, JUKEBOX_WIDGET_HELP);
    const u32 win = guest_call(ctx, K_TWindowMessage_New_b, pos, K_HelpWindowStyle, 1);
    ctx->gpr[31] = win;
    const u32 text = guest_call(ctx, K_Text_GetGroup2, JUKEBOX_HELP_TEXT);
    guest_call(ctx, K_TWindow_AddLine, win, text, JUKEBOX_HELP_LINE_ARG);
    ctx->gpr[3] = win;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8030DCF4 PSO3_JukeBox_PlayTrack (21 instructions). Plays jukebox song `song` (r3, the 6xBF subcommand's u32) as
 *  background music: only ids 0..0x33 whose unlock bit PSO3_Flag_TestBit is set; any other id is ignored. */
void port_JukeBox_PlayTrack(CPUState* ctx) {
    const u32 song = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = song;
    /* Only valid, unlocked song numbers start playing; the file name comes from the 52-entry pointer table. */
    if ((s32)song >= 0 && song < JUKEBOX_SONGS && guest_call(ctx, K_Flag_TestBit, song) != 0)
        guest_call(ctx, K_BGM_PlayFile, g_u32(ctx, K_JukeboxFiles + song * 4));
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
