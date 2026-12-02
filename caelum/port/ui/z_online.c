/* z_online.c - ui: ports of the per-frame functions of the online lobby scene (scene 15) that the online-mode
 * save states dispatch. None draws anything itself (the drawing they trigger was already ported); they are the
 * frame's call sequence. See port.h for the rules of a port. */

#include "port.h"

/* Button masks returned by GetCameraResetButtonMask. */
#define CAMRESET_BUTTON_FLAG_CLEAR 0x20000u /* flag test returned 0 */
#define CAMRESET_BUTTON_FLAG_SET   0x10000u /* flag test returned non-zero */
/* Flag index tested by the TestFlags10 thunk. */
#define GAMEDATA_FLAG_INDEX 2
/* Word list ending in -1: sub-scene ids (11, 12, 13, 14, ...) that Scene_IsSubInList accepts. */
#define SUBSCENE_LIST_ADDR G_WORD_TABLE_F02E4
#define SUBSCENE_LIST_END  0xFFFFFFFFu /* terminator word */



/* 0x80024F28 PSO3_GameData_TestFlags10_Thunk: TestFlags(r3, 2) with the caller's r3. */
void port_GameData_TestFlags10_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_GameData_TestFlags10, ctx->gpr[3], GAMEDATA_FLAG_INDEX);
}

/* 0x80024EF8 PSO3_TFollowCamera_GetCameraResetButtonMask: the camera-reset button mask, 0x10000 when the flag test
 * (TestFlags10_Thunk) is non-zero and 0x20000 when it is zero. */
void port_TFollowCamera_GetCameraResetButtonMask(CPUState* ctx) {
    /* Test the flag with the caller's r3, then pick the mask from the result. */
    const u32 r = guest_call(ctx, PSO3_GameData_TestFlags10_Thunk, ctx->gpr[3]);
    ctx->gpr[3] = (r == 0) ? CAMRESET_BUTTON_FLAG_CLEAR : CAMRESET_BUTTON_FLAG_SET;
}

/* 0x8011BA20 PSO3_Scene_IsSubInList: r = Scene_GetSubScene(); 1 when r is in the -1 terminated word list at
 * 0x803F02E4, else 0. */
void port_Scene_IsSubInList803f02e4(CPUState* ctx) {
    /* v = the current sub-scene id. */
    const u32 v = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
    u32 result = 0;
    for (u32 i = 0;; i++) {
        /* Walk the list until the terminator; a match makes the result 1. */
        const u32 e = g_u32(ctx, SUBSCENE_LIST_ADDR + 4 * i);
        if (e == SUBSCENE_LIST_END) break;
        if (e == v) { result = 1; break; }
    }
    ctx->gpr[3] = result;
}

/* SKIPPED (not ported):
 *   0x800C7F38 PSO3_FieldScene_FrameTick  86 instructions: ends with Frame_End (0x800FC81C), the blocking per-frame
 *                                         wait; a port run inside a guest call stops the game after one frame
 *                                         (gx_ab on the online states: the ports-on run ended after 1 frame).
 *   0x800C8090 PSO3_Scene15_Online_Tick   13 instructions: tail-calls FieldScene_FrameTick or 0x800C7DF0 - the same
 *                                         wait, so it stays original too. */
