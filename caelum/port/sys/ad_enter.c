/* p5a - priority-1 port (builder plan: differs between the PAL and USA/Japan discs), 2026-11-22.
 *
 *   0x801A7924 PSO3_TAdEnter_ReopenWithTradeResult       (30 instructions)
 *
 * Reached at boot after a memory card had to be formatted (PSO_CARD_FAULT=broken, then Format): the entry screen
 * reopens its message sub-window with the card-trade save result text.
 * HOST-SIDE EFFECTS: none of its own (the callees build window text).
 */
#include "port.h"

enum {
    TADE_TEXT = 0x6C,   /* char[] message buffer inside the TAdEnter object */
};
/* Text table group used by the entry screen's card messages, and the entries read here. */
#define TEXT_GROUP_ENTRY_CARD  0x14u
#define TEXT_ENTRY_TRADE_RESULT 8u      /* message copied into the object's buffer */
#define TEXT_ENTRY_TITLE        0x16u   /* window title line */
#define TEXT_ENTRY_BUTTON       0x29u   /* window button line */
#define SUBWINDOW_MODE_1        1u      /* mode argument of ReopenSubWindow */
static const u32 K_CardTrade_EnsureSaveResult = PSO3_CardTrade_EnsureSaveResult;   /* (self) */
static const u32 K_Text_GetString            = PSO3_Text_GetString_8008DBDC;   /* (group, entry) -> char* */
static const u32 K_strcpy                    = SDK_strcpy;   /* (dst, src) */
static const u32 K_TAdEnter_ReopenSubWindow  = PSO3_TAdEnter_ReopenSubWindow;   /* (self, text, 1, button text, title text) */

/** PSO3_TAdEnter_ReopenWithTradeResult - makes sure the card-trade save result is recorded, copies text 0x14/8 into
 * the object's message buffer (+0x6C) and reopens the sub-window with it (mode 1), with texts 0x14/0x29 and 0x14/0x16
 * as the window's other two lines. r3 = the TAdEnter object; no result.
 * The original keeps the object in r30 and the 0x14/0x16 text in r31 across its calls (callee-saved registers that
 * callees spill into their frames): mirrored here, the caller's values restored on return.
 * Original 0x801A7924 PSO3_TAdEnter_ReopenWithTradeResult, 30 instructions (frame 0x10). */
void port_TAdEnter_ReopenWithTradeResult(CPUState* ctx)
{
    /* Save the caller's callee-saved r30/r31 (the original spills them in its frame). */
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 self = ctx->gpr[3];
    /* r30 = object, kept across the calls like the original. */
    ctx->gpr[30] = self;
    /* Make sure the card-trade save result is recorded. */
    guest_call(ctx, K_CardTrade_EnsureSaveResult, self);
    /* Copy the trade-result text into the object's message buffer. */
    const u32 msg = guest_call(ctx, K_Text_GetString, TEXT_GROUP_ENTRY_CARD, TEXT_ENTRY_TRADE_RESULT);
    guest_call(ctx, K_strcpy, self + TADE_TEXT, msg);
    /* Title text; also left in r31 as the original does. */
    const u32 title = guest_call(ctx, K_Text_GetString, TEXT_GROUP_ENTRY_CARD, TEXT_ENTRY_TITLE);
    ctx->gpr[31] = title;
    /* Button text, then reopen the sub-window in mode 1 with the message. */
    const u32 button = guest_call(ctx, K_Text_GetString, TEXT_GROUP_ENTRY_CARD, TEXT_ENTRY_BUTTON);
    guest_call(ctx, K_TAdEnter_ReopenSubWindow, self, self + TADE_TEXT, SUBWINDOW_MODE_1, button, title);
    /* Restore the caller's r30/r31. */
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
}
