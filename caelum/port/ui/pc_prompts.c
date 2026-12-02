/* pc_prompts.c - the two online-mode prompts shown after choosing a character that are meant for a console player:
 *
 *   "In order to play PSO Episode III online you must purchase a Hunter's License ..." (Agree / Disagree)
 *   "Connecting to the network using Nintendo GameCube Broadband Adapter ... " (Yes / No)
 *
 * On the PC port neither carries a decision: there is no license to buy and no adapter to connect. Both screens are
 * session-mode objects (TAdLicAgreementGC, TAdConnectAgreementGC) whose OnAccept function requests the next session
 * mode - exactly what choosing the top entry does. The screen's per-frame Update is replaced by a call of its own
 * OnAccept, so the game moves on as if "Agree" / "Yes" had been pressed (no cursor movement is involved).
 *
 * Hooks see calls between recompiled chunks only; both Update functions are reached through the virtual call of the
 * session loop, which is such a call. */
#include "pc_prompts.h"
#include "pc_typing.h"
#include "../port.h"

#include <stdlib.h>

#define LICENSE_UPDATE PSO3_TAdLicAgreementGC_Update
#define LICENSE_ON_ACCEPT PSO3_TAdLicAgreementGC_OnAccept   /* PSO3_TAdLicAgreementGC_OnAccept: next session mode 31 */
#define CONNECT_UPDATE PSO3_TAdConnectAgreementGC_Update
#define CONNECT_ON_ACCEPT PSO3_TAdConnectAgreementGC_OnAccept   /* PSO3_TAdConnectAgreementGC_OnAccept: next session mode 15 (online) */

static int enabled(void) {
    static int on = -1;
    if (on < 0) {
        const char* e = getenv("PSO_AUTO_PROMPTS");
        on = !(e && e[0] == '0');
    }
    return on;
}

/* The game's Options menu (PSO3_TWindowOptionCtrl_CreateMainMenu 0x80171EA4) adds "Network Option" as the item with id
 * 16 (state 16 of the window's update): on the console it opens the Sega web browser (switcher.dol) to set the
 * connection, which the PC port cannot load - the host's own network settings are used. "Snapshot" (id 11) saved a
 * screenshot to the memory card with a second controller connected; the PC has Print Screen. Both items are left out
 * by skipping their call of the menu's AddItem (0x8016C62C: menu, text, kind 6, id) from inside CreateMainMenu. */
#define MENU_ADD_ITEM PSO3_TWindow_AddItem
#define OPTIONS_MENU_BEGIN PSO3_TWindowOptionCtrl_CreateMainMenu
#define OPTIONS_MENU_END PSO3_TWindowOptionCtrl_Render
#define NETWORK_OPTION_ID 16u
#define SNAPSHOT_OPTION_ID 11u              /* "Snapshot": needed a second controller in slot 4; a PC has Print Screen */

/* Soft keyboard (TWindowKeyBoardSoft, the chat / name keyboard): Start jumps the cursor to the OK key instead of closing
 * the keyboard and opening the Start menu. The window's per-frame Update runs the keyboard's input handlers; before it
 * does, a Start press on the player's pad (state block 0x804A2938, +0x4C = pressed, Dreamcast-style bit 8) moves the
 * cursor (+0x69 column, +0x6A row; page layout [*(r13-0x5A00)+4]: row 6, columns 12-15 hold code 0 = OK on every page)
 * and is removed from the pad's pressed and held words so nothing else reacts to it. The window is live when +0x70
 * (the text-entry owner) is set. */
#define SOFTKB_UPDATE PSO3_TWindowKeyBoardSoft_Update
#define CHAT_RESOLVE_SENDER_ID PSO3_Chat_ResolveSenderId
#define SE_PLAY PSO3_SE_Play_80130608
#define PAD_STATE G_PAD_STATE
#define PAD_STRIDE 0x50u
#define PAD_START 0x8u
#define SOFTKB_OK_COL 12
#define SOFTKB_OK_ROW 6
#define PAD_Z 0x100u                /* Z button bit; the 0x108 mask of Pad_IsPressed is Start | Z */
/* Pad state block fields */
enum { PADST_HELD = 0x48, PADST_PRESSED = 0x4C };
/* TWindowKeyBoardSoft fields */
enum { SOFTKB_PLAYER_ID = 0x20, SOFTKB_COL = 0x69, SOFTKB_ROW = 0x6A, SOFTKB_TEXT_OWNER = 0x70 };

/* The Start menu is opened earlier in the frame than the keyboard's Update runs: PSO3_TWindowMainMenu_SelectEntryForBattle
 * (0x80158074) asks Pad_IsPressed(pad, 0x108) (Start or Z) at the call whose return address is 0x801581CC. While the
 * keyboard is open that answer is "no" for a Start press, so the menu stays closed. The keyboard counts as open for a
 * few frames after its last Update. */
#define MENU_START_CHECK_LR 0x801581CCu
#define PAD_IS_PRESSED PSO3_Pad_IsPressed
static int softkb_age = 1000;

bool pc_prompts_menu_start_suppressed(CPUState* ctx, u32 pad) {
    if (softkb_age > 3 || !enabled()) return false;
    softkb_age++;
    /* a Start press without Z counts */
    u32 pressed = g_u32(ctx, pad + PADST_PRESSED);
    return (pressed & PAD_START) && !(pressed & PAD_Z);
}

static void softkb_start_to_ok(CPUState* ctx) {
    u32 kb = ctx->gpr[3];
    if (!kb || g_u32(ctx, kb + SOFTKB_TEXT_OWNER) == 0) return;
    softkb_age = 0;
    pc_typing_note_softkb(ctx, kb);
    u32 player = guest_call(ctx, CHAT_RESOLVE_SENDER_ID, (u32)(s32)(s16)g_u16(ctx, kb + SOFTKB_PLAYER_ID)) & 3u;
    u32 pad = PAD_STATE + player * PAD_STRIDE;
    if (!(g_u32(ctx, pad + PADST_PRESSED) & PAD_START)) return;
    g_w32(ctx, pad + PADST_PRESSED, g_u32(ctx, pad + PADST_PRESSED) & ~PAD_START);
    g_w32(ctx, pad + PADST_HELD, g_u32(ctx, pad + PADST_HELD) & ~PAD_START);
    g_w8(ctx, kb + SOFTKB_COL, SOFTKB_OK_COL);
    g_w8(ctx, kb + SOFTKB_ROW, SOFTKB_OK_ROW);
    guest_call(ctx, SE_PLAY, 0x51433u, 0, 0, 0);
}

bool pc_prompts_options_item_hidden(u32 id) {
    return (id == NETWORK_OPTION_ID || id == SNAPSHOT_OPTION_ID) && enabled();
}

bool pc_prompts_call(CPUState* ctx, u32 address) {
    if (address == PSO3_Kbd_Update_8008D354) return pc_typing_kbd_update(ctx);
    if (address == PSO3_NetRcv_06_Chat || address == PSO3_NetCb_ChatReceived || address == PSO3_ChatLog_Post) {
        pc_typing_trace_chat(ctx, address);
        return address == PSO3_ChatLog_Post && pc_typing_chat_post(ctx);
    }
    if (address == PSO3_TWindowChat_Update) { pc_typing_note_chat(ctx, ctx->gpr[3]); return false; }
    if (address == PSO3_TKeyBoardControl_Update) { pc_typing_note_control(ctx->gpr[3]); return false; }
    if (address == PAD_IS_PRESSED) {
        if (ctx->lr != MENU_START_CHECK_LR || !pc_prompts_menu_start_suppressed(ctx, ctx->gpr[3])) return false;
        ctx->gpr[3] = 0;
        ctx->pc = ctx->lr & ~3u;
        return true;
    }
    if (address == SOFTKB_UPDATE) {
        if (!enabled()) return false;
        u32 r3 = ctx->gpr[3];
        softkb_start_to_ok(ctx);
        ctx->gpr[3] = r3;                   /* the original Update still runs, with its own arguments */
        return false;
    }
    if (address == MENU_ADD_ITEM) {
        if (!pc_prompts_options_item_hidden(ctx->gpr[6]) || ctx->lr < OPTIONS_MENU_BEGIN || ctx->lr >= OPTIONS_MENU_END)
            return false;
        ctx->pc = ctx->lr & ~3u;            /* no item added; r3 (the menu) stays as it was */
        return true;
    }
    u32 accept;
    if (address == LICENSE_UPDATE) accept = LICENSE_ON_ACCEPT;
    else if (address == CONNECT_UPDATE) accept = CONNECT_ON_ACCEPT;
    else return false;
    if (!enabled()) return false;
    guest_call(ctx, accept, ctx->gpr[3]);
    ctx->gpr[3] = 0;
    ctx->pc = ctx->lr & ~3u;
    return true;
}
