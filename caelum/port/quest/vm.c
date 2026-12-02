/* vm.c - quest: 3 port(s), split out of hand_drwc.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

static const u32 K_GlobalFlag_Test = PSO3_GlobalFlag_Test;

static const u32 K_Nj_Printf = PSO3_Nj_Printf;

static const u32 K_Nj_SetPrintColor = PSO3_Nj_SetPrintColor;

static const u32 K_Nj_SetPrintSize = PSO3_Nj_SetPrintSize;

/* mine-display state (+0xA4): 0 = waiting for the owner to come near, 2 = following the owner's target */
enum { MINEDISP_STATE = 0xA4, MINEDISP_OWNER = 0x10, MINEDISP_SLOT = 0xA8, MINETRAP_SLOT = 0xAC };

/* vtables of the two display classes */
enum { VT_TOMINETRAPDISP = VTABLE_TOMineTrapDisp, VT_TOMINEDISP = VTABLE_TOMineDisp };

/* The chip objects draw `count` (+0x54) chips from the array at +0x70 (0x38 bytes each: position at
 * +0, rotation ints at +0x18..+0x20, alpha float at +0x30), model +0x64, uniform scale +0x60.
 * Flag +0x6C bit 4 = fade (per-chip constant-material colour from a 4-word table, alpha from +0x30
 * of the chip), bit 8 = environment-mapped. */
enum { CHIP_FLAGS = 0x6C, CHIP_COUNT = 0x54, CHIP_ARRAY = 0x70, CHIP_STRIDE = 0x38 };

/* the packet-handler table: 8-byte entries {u16 command, u16 scene mask, u32 handler}, ends at command 0;
 * the scene mask byte for the current scene is read from 0x80452008 + Scene_GetCurrentSub() */
enum { NET_CMD_TABLE = 0x8045202C, NET_SCENE_MASKS = G_NET_SCENE_MASKS };

/* ---- the quad-sprite classes: Base is the shared list owner; Col / Normal / Scl differ only in how the
 * sprites are projected and when they are drawn (see quad_sprite_render) ---- */
enum { QS_VT_COL = VTABLE_TQuadSpriteCol, QS_VT_NORMAL = VTABLE_TQuadSpriteNormal, QS_VT_SCL = VTABLE_TQuadSpriteScl,
       QS_VT_SCLCOL = VTABLE_TQuadSpriteSclCol, QS_VT_SCLCOLROT = VTABLE_TQuadSpriteSclColRot };

enum { QS_COL = 0, QS_NORMAL = 1, QS_SCL = 2 };

/* shared by the two scene model walkers: one node's start (fog / flag bits) and end */
enum { SCN_FOG = 1, SCN_FLAG2 = 2, SCN_SHADOW = 0x10 };

/* Print colours (RGBA) and sizes used by the debug text of the quest tools */
#define PRINT_COLOR_TITLE 0x00FF00FFu   /* the checker title / the highlighted grid cell */
#define PRINT_COLOR_DEFAULT 0xF0F0F0FFu /* the default print colour that every function restores */
#define PRINT_COLOR_WHITE 0x00FFFFFFu   /* the page / cursor lines */
#define PRINT_SIZE_TITLE 0xe            /* 14: text size of titles and the grid */
#define PRINT_SIZE_DEFAULT 0xc          /* 12: the default text size, restored afterwards */

/* quest-opcode table (8-byte entries, handler at +4) and the strings of the debug screens */
#define QOP_TABLE G_QOP_TABLE
#define STR_QUEST_SCRIPT_CHECK G_STR_QUEST_SCRIPT_CHECK /* "QUEST SCRIPT CHECK" */
#define STR_PAGE_FMT G_STR_PAGE_FMT           /* "PAGE : %2d/%2d" */
#define STR_CURSOR_FMT G_STR_CURSOR_FMT         /* "CURSOR : %d" */

/* TSeqVarsEdit fields */
enum { SEQVARS_FIRST_INDEX = 0x38, SEQVARS_PAGE = 0x3c, SEQVARS_PAGE_B = 0x40, SEQVARS_CURSOR = 0x44, SEQVARS_COUNT = 0x48 };

/* Not ported (too risky to port exactly):
 *  0x80114790 PSO3_MemCard_ProbeDrawAndClose - blocking frame loop (MemCard_Probe / DrawWaitFrame / Frame_End
 *             repeated until FinishAndClose reports done); the fuzzer cannot rewind the frame ends.
 */

/* PSO3_QOp_DispatchHandler(index) (original: 0x8010A0F4, 16 ins): calls the handler of the quest-opcode
 * table entry (8-byte entries at 0x80453614, handler at +4) with the entry address, then clears
 * r13-0x54DC. */
void port_QOp_DispatchHandler(CPUState* ctx) {
    const u32 entry = QOP_TABLE + ctx->gpr[3] * 8;
    guest_call(ctx, g_u32(ctx, entry + 4), entry);
    g_w32(ctx, G_SD_QOPC_VA_FLAG, 0);
}

/* PSO3_TQuestScriptChecker_DrawTitle() (original: 0x8010B378, 23 ins): prints the checker title at
 * screen position 0x40008 in colour 0x00FF00FF (size 14) from the string at 0x803EFFCC, then restores the
 * default print colour 0xF0F0F0FF and size 12. */
void port_TQuestScriptChecker_DrawTitle(CPUState* ctx) {
    /* size 14, title colour, print the title string at the fixed position */
    guest_call(ctx, K_Nj_SetPrintSize, PRINT_SIZE_TITLE);
    guest_call(ctx, K_Nj_SetPrintColor, PRINT_COLOR_TITLE);
    guest_call(ctx, K_Nj_Printf, 0x40008u, STR_QUEST_SCRIPT_CHECK);
    /* restore the default colour and size */
    guest_call(ctx, K_Nj_SetPrintColor, PRINT_COLOR_DEFAULT);
    guest_call(ctx, K_Nj_SetPrintSize, PRINT_SIZE_DEFAULT);
}

/* PSO3_TSeqVarsEdit_DrawGrid(this) (original: 0x80110BFC, 118 ins): prints the sequence-variable grid:
 * 3 rows of 25 cells (screen position = (col + 5) | ((row * 11 + 4) << 16)) of "index value" starting at
 * the first index +0x38; the cell whose running number equals the cursor (+0x44) is yellow, the rest
 * 0xF0F0F0FF.  When the entry count (+0x48) is non-zero and the page (+0x3C) equals +0x40, cells stop at
 * the count.  Then the page / cursor lines are printed and the default print colour / size restored. */
void port_TSeqVarsEdit_DrawGrid(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 CELLFMT = G_CELLFMT;
    s32 n = 0;                                          /* the running cell number (r31) */
    u32 idx = 0;
    guest_call(ctx, K_Nj_SetPrintSize, PRINT_SIZE_TITLE);
    /* the grid stops at the entry count when it is set and the page matches */
    const s32 count = g_s32(ctx, self + SEQVARS_COUNT);
    const bool limited = (count != 0) && (g_s32(ctx, self + SEQVARS_PAGE) == g_s32(ctx, self + SEQVARS_PAGE_B));
    /* first flag index shown, then 3 rows of 25 cells */
    idx = g_u32(ctx, self + SEQVARS_FIRST_INDEX);
    for (u32 row = 0; row < 3; row++) {
        const u32 rowpos = (row * 0xb + 4) << 16;
        for (u32 col = 0; col < 0x19; col++) {
            if (limited && !(n < g_s32(ctx, self + SEQVARS_COUNT))) continue;
            const u32 colr = (g_s32(ctx, self + SEQVARS_CURSOR) == n) ? PRINT_COLOR_TITLE : PRINT_COLOR_DEFAULT;
            guest_call(ctx, K_Nj_SetPrintColor, colr);
            const u32 v = guest_call(ctx, K_GlobalFlag_Test, idx);
            guest_call(ctx, K_Nj_Printf, (col + 5) | rowpos, CELLFMT, idx, v);
            idx++;
            n++;
        }
    }
    /* page and cursor lines in white */
    guest_call(ctx, K_Nj_SetPrintColor, PRINT_COLOR_WHITE);
    guest_call(ctx, K_Nj_Printf, 0x1D0004u, STR_PAGE_FMT, g_u32(ctx, self + SEQVARS_PAGE), g_u32(ctx, self + SEQVARS_PAGE_B));
    guest_call(ctx, K_Nj_Printf, 0x40004u, STR_CURSOR_FMT, g_u32(ctx, self + SEQVARS_CURSOR));
    guest_call(ctx, K_Nj_SetPrintColor, PRINT_COLOR_DEFAULT);
    guest_call(ctx, K_Nj_SetPrintSize, PRINT_SIZE_DEFAULT);
}
