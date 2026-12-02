/* p1d.c - the battle board view's target-selection update (PSO3_TBoardViewHelpers_UpdateTargetSelect).
 *
 * The board view is a card request (vtable at +8, slot 7 = this function) that lets the player pick a
 * card / player on the battle board. Each frame it
 *   - for an action of kind 5 (a yes/no question) opens or polls the yes/no window,
 *   - recomputes every board slot's screen point, previous point and light colour (4 players x 17 slots;
 *     slot 16 is the player's own "story character" marker),
 *   - keeps the current selection valid (falls back to the first on-screen slot),
 *   - moves the selection with the pad (direction buttons through the camera-facing presets),
 *   - handles cancel / confirm / timeout and writes the chosen slot into the active action,
 *   - and moves the four corners of the selection frame towards the selected slot.
 *
 * Every callee goes through guest_call (ported or not), in the original order with the original
 * arguments. Nothing here touches r14..r31 / f14..f31.
 */
#include "port.h"

void port_TBoardViewHelpers_UpdateTargetSelect(CPUState* ctx);

/* ---- callees ---- */
static const u32 K_TCardRequestBase_UpdateFadeColor          = PSO3_TCardRequestBase_UpdateFadeColor;
static const u32 K_ActionList_FindActive                     = PSO3_ActionList_FindActive;
static const u32 K_Obj_Get61A0                               = PSO3_Obj_Get61A0_80158288;   /* active player -> battle HUD */
static const u32 K_Card_GetSeatIndex                         = PSO3_Card_GetSeatIndex_801DD2DC;
static const u32 K_GetU32At5de4Indexed                       = PSO3_GetU32At5de4Indexed_8021AE48;
static const u32 K_BattleHud_IsSetPhaseReady                 = PSO3_BattleHud_IsSetPhaseReady;
static const u32 K_ActionList_GetActiveRecord                = PSO3_ActionList_GetActiveRecord_801E5F24;
static const u32 K_Text_GetString                            = PSO3_Text_GetString_8008DBDC;
static const u32 K_AI_Sim_GetPlayerField224LowNibble         = PSO3_AI_Sim_GetPlayerField224LowNibble;
static const u32 K_TWindowMessageYesNoTaskShare_Create       = PSO3_TWindowMessageYesNoTaskShare_Create;
static const u32 K_Vec2_Copy                                 = PSO3_Vec2_Copy_8002AE98;
static const u32 K_TWindowMenu_CreateVerticalYesNo_Thunk     = PSO3_TWindowMenu_CreateVerticalYesNo_Thunk;
static const u32 K_TWindowSub_SetMenuCursor                  = PSO3_TWindowSub_SetMenuCursor;
static const u32 K_WindowRef_GetFlag4                        = PSO3_WindowRef_GetFlag4;
static const u32 K_WindowRef_GetFlag2                        = PSO3_WindowRef_GetFlag2;
static const u32 K_Window_Close_Thunk5                       = PSO3_Window_Close_Thunk5;
static const u32 K_WindowRef_GetCurrentEntry                 = PSO3_WindowRef_GetCurrentEntry;
static const u32 K_ActionList_GetActiveField194              = PSO3_ActionList_GetActiveField194_801E5E20;
static const u32 K_ActionList_CallActiveVf78                 = PSO3_ActionList_CallActiveVf78;
static const u32 K_Object_Get78Bit2                          = PSO3_Object_Get78Bit2;
static const u32 K_Vec3_Copy                                 = PSO3_Vec3_Copy_8000EF4C;
static const u32 K_ActionPool_FindCard                       = PSO3_ActionPool_FindCard;
static const u32 K_TBoardViewHelpers_SetCardEffectA          = PSO3_TBoardViewHelpers_SetCardEffectA;
static const u32 K_TBoardViewHelpers_SetCardEffectB          = PSO3_TBoardViewHelpers_SetCardEffectB;
static const u32 K_TBoardViewHelpers_GetCardLightColor       = PSO3_TBoardViewHelpers_GetCardLightColor;
static const u32 K_Battle_IsPlayerActive                     = PSO3_Battle_IsPlayerActive_801EB9E4;
static const u32 K_TBoardViewHelpers_PlayCardSeEx            = PSO3_TBoardViewHelpers_PlayCardSeEx;
static const u32 K_TBoardViewHelpers_IsCardSlotOnScreen      = PSO3_TBoardViewHelpers_IsCardSlotOnScreen;
static const u32 K_Battle_GetCameraFacingPreset              = PSO3_Battle_GetCameraFacingPreset;
static const u32 K_BattlePlayer_Set21C                       = PSO3_BattlePlayer_Set21C;
static const u32 K_TBoardViewHelpers_FindNearestCardInDir    = PSO3_TBoardViewHelpers_FindNearestCardInDirection;
static const u32 K_Global_Return4                            = PSO3_Global_Return4;
static const u32 K_SE_Play                                   = PSO3_SE_Play_80130608;
static const u32 K_TBoardViewHelpers_PlayCardSe              = PSO3_TBoardViewHelpers_PlayCardSe;
static const u32 K_Vec3_LerpInPlace                          = PSO3_Vec3_LerpInPlace;
static const u32 K_ActionList_IsInactiveOrDone               = PSO3_ActionList_IsInactiveOrDone;
static const u32 K_TObject_UpdateChildren                    = PSO3_TObject_UpdateChildren_801347B0;

/* ---- data ---- */
static const u32 K_YesNoButtonPositions = G_YES_NO_BUTTON_POSITIONS;  /* 3 x vec2 (6 words) copied to the frame at sp+0x40 */
static const u32 K_FarPoint             = G_FAR_POINT;  /* vec3 (10000,10000,10000): "not on screen" */
static const u32 K_ZeroVec              = G_ZERO_VEC;  /* vec3 (0,0,0) */
static const u32 K_FontModeWord         = G_GAME_FONT_SINGLE_BYTE_OK;  /* r13-0x5A04 (layout.h GAME_FONT_SINGLE_BYTE_OK); ==2 moves the yes/no menu */
#define K_EMPTY_STRING CONST_POOL_BELOW(0x47CC)                  /* "" fallback for a missing text entry */

/* float constants from the constant pool (r2 - offset) */
#define F32_40_0   CONST_POOL_BELOW(0x47C8)   /* f32 40.0: the yes/no menu moves up by this in font mode 2 */
#define F32_200_0  CONST_POOL_BELOW(0x47C4)   /* f32 200.0: passed in f1 to CreateVerticalYesNo (menu width) */
#define F32_0_5    CONST_POOL_BELOW(0x47D8)   /* f32 0.5: light offset factor, frame easing rate */
#define F32_0_0    CONST_POOL_BELOW(0x47F0)   /* f32 0.0 */
#define F32_0_3    CONST_POOL_BELOW(0x47C0)   /* f32 0.3: character-marker shift scale */
#define F32_1_3    CONST_POOL_BELOW(0x47BC)   /* f32 1.3: character-marker light scale */
#define F32_0_99   CONST_POOL_BELOW(0x47B8)   /* f32 0.99: base z of the selection frame */
#define F32_0_001  CONST_POOL_BELOW(0x47B4)   /* f32 0.001: z step of the selection frame */
#define F32_19_0   CONST_POOL_BELOW(0x47B0)   /* f32 19.0: frame margin subtracted from the light size */

/* ---- stack slots of port_TBoardViewHelpers_UpdateTargetSelect (frame 0xF0) ---- */
enum {
    STK_NEW_PLAYER  = 0x08,  /* s32 player found by the direction search, -1 none */
    STK_NEW_SLOT    = 0x0C,  /* s32 slot found by the direction search, -1 none */
    STK_CHAR_OFS_Y  = 0x10,  /* f32 y offset from PlayCardSeEx (character slot) */
    STK_CHAR_OFS_X  = 0x14,  /* f32 x offset from PlayCardSeEx (character slot) */
    STK_EMPTY_OFS_Y = 0x18,  /* f32 y offset from PlayCardSeEx (kind-8 empty slot 15) */
    STK_EMPTY_OFS_X = 0x1C,  /* f32 x offset from PlayCardSeEx (kind-8 empty slot 15) */
    STK_WIN_POS     = 0x20,  /* vec2 yes/no window position */
    STK_FRAME_POS   = 0x28,  /* vec3 selection-frame origin (x, y, z) */
    STK_CUR_POINT   = 0x34,  /* vec3 screen point of the current selection */
    STK_BTN_POS     = 0x40,  /* 3 x vec2 yes/no button positions */
    STK_PRESET_A    = 0x58,  /* camera-facing preset buffer (normal kinds) */
    STK_PRESET_B    = 0x80,  /* camera-facing preset buffer (yes/no kind) */
};
/* camera-facing preset buffer fields */
enum { PRESET_BUTTON = 0x04, PRESET_DIRECTION = 0x1C };
/* board geometry */
enum { PLAYER_COUNT = 4, SLOTS_PER_PLAYER = 17, SLOT_LAST_CARD = 15, SLOT_CHARACTER = 16 };
/* card object field */
enum { VEC3_X = 0x0, VEC3_Y = 0x4, VEC3_Z = 0x8, VEC3_BYTES = 0xC };   /* f32 x, y, z of a vec3 */
enum { CARD_HANDLE = 0x08 };   /* s16 card handle */
/* action record kinds (REC_KIND) */
enum { KIND_FREE = 0, KIND_YES_NO = 5, KIND_PLAYER_SLOT15 = 8, KIND_ENDS_IF_EMPTY = 9 };

/* sound ids (SE_Play) */
enum {
    SE_CURSOR_TO_CHARACTER = 0x51440,   /* selection moved onto slot 16 */
    SE_CURSOR_TO_CARD      = 0x5145C,   /* selection moved onto a card slot */
    SE_CANCEL              = 0x51427,
    SE_CONFIRM_CHARACTER   = 0x51441,
    SE_CONFIRM_CARD        = 0x5143E,
};

/* pad buttons tested through the view's IsPressedWithStick (vtable +0x48) */
enum { PAD_CANCEL = 2, PAD_CONFIRM = 4 };

/* ---- the board view (this) ---- */
enum {
    VIEW_VTABLE       = 0x008,  /* vtable pointer */
    VIEW_FRAME_COUNT  = 0x01C,  /* s32 frames since the selection started */
    VIEW_SEL_SLOT     = 0x020,  /* s32 selected slot (0..15 card, 16 = character), <0 none */
    VIEW_SEL_PLAYER   = 0x024,  /* s32 selected player (0..3), <0 none */
    VIEW_FRAME_TARGET = 0x028,  /* 4 x vec3: selection-frame corners the frame moves to */
    VIEW_FRAME_NOW    = 0x058,  /* 4 x vec3: selection-frame corners drawn */
    VIEW_SCREEN_POS   = 0x088,  /* [4][17] vec3: slot screen points */
    VIEW_PREV_POS     = 0x3B8,  /* [4][17] vec3: second screen point (effect B / previous) */
    VIEW_LIGHT        = 0x6E8,  /* [4][17] vec3: slot light colour / offset */
    VIEW_YESNO_WINDOW = 0xA18,  /* yes/no window (TWindowMessageYesNoTaskShare) or 0 */
    VIEW_TASK_PARENT  = 0xA1C,  /* parent task of the window, also updated here */
    VIEW_PLAYER_STRIDE = 0xCC,  /* 17 x 12 */
    VIEW_SLOT_STRIDE   = 0x0C,
    VIEW_VF_IS_PRESSED = 0x48,  /* vtable slot: IsPressedWithStick(this, button, 0, 0) */
};

/* ---- the active action record (ActionList_GetActiveRecord = active + 0x114) ---- */
enum {
    REC_KIND     = 0x00,  /* s32: 0, 5 = yes/no question, 8, 9 ... */
    REC_PLAYER   = 0x04,  /* s32 player for kind 8 */
    REC_ALLOW_CHARACTER = 0x78,  /* s32: nonzero = slot 16 (the character) may be chosen / cancel not allowed */
    REC_TIMEOUT  = 0x7C,  /* s32 frame limit (<=0 none) */
};
/* ---- the action result (ActionList_GetActiveField194 = active + 0x194) ---- */
enum {
    RES_KIND   = 0x00,  /* copy of REC_KIND (yes/no answer) */
    RES_PLAYER = 0x04,  /* s32 chosen player, -1 = cancelled */
    RES_SLOT   = 0x08,  /* s32 chosen slot, -1 = cancelled */
    RES_CARD   = 0x0C,  /* s16 card handle under the cursor, -1 = none */
    RES_ANSWER = 0x78,  /* s32 yes/no answer: 0 = yes, 1 = no */
};
#define ACTIVE_STATE 0x218   /* u32 state word of the active list entry */

/* ---- float helpers (single precision as the original) ---- */
static f64 lfs_p1d(CPUState* c, u32 a) { return (f64)g_f32(c, a); }
static void stfs_p1d(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }
static void copy_word_p1d(CPUState* c, u32 to, u32 from) { g_w32(c, to, g_u32(c, from)); }   /* lfs + stfs */
static void set_fpr(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }
static f64 fadds_p1d(f64 a, f64 b) { return (f64)(f32)(a + b); }
static f64 fsubs_p1d(f64 a, f64 b) { return (f64)(f32)(a - b); }
static f64 fmuls_p1d(f64 a, f64 b) { return (f64)(f32)(a * b); }
static f64 fmadds_p1d(CPUState* c, f64 a, f64 m, f64 b) {       /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}
static f64 fnmsubs_p1d(CPUState* c, f64 a, f64 m, f64 b) {      /* -(a * m - b), one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, true, true, &r)) r = (f64)(f32)(-(a * m - b));
    return r;
}

/* ---- small wrappers over the action-list helpers ---- */
static u32 active_p1d(CPUState* ctx, u32 view) { return guest_call(ctx, K_ActionList_FindActive, view); }
static u32 record_p1d(CPUState* ctx, u32 view) { return guest_call(ctx, K_ActionList_GetActiveRecord, view); }
static s32 record_kind_p1d(CPUState* ctx, u32 view) { return g_s32(ctx, record_p1d(ctx, view) + REC_KIND); }
static u32 result_p1d(CPUState* ctx, u32 view) { return guest_call(ctx, K_ActionList_GetActiveField194, view); }
static s32 own_seat_p1d(CPUState* ctx, u32 view) {
    return (s16)guest_call(ctx, K_Card_GetSeatIndex, active_p1d(ctx, view));
}
/* view->vtable[+0x48](view, button, 0, 0): IsPressedWithStick - reads the pad (host side) */
static u32 is_pressed_p1d(CPUState* ctx, u32 view, u32 button) {
    return guest_call(ctx, g_u32(ctx, g_u32(ctx, view + VIEW_VTABLE) + VIEW_VF_IS_PRESSED), view, button, 0, 0);
}
/* the point record of (player, slot): view + player*0xCC + slot*0xC (add the array offset) */
static u32 slot_rec_p1d(u32 view, s32 player, s32 slot) {
    return view + (u32)player * VIEW_PLAYER_STRIDE + (u32)slot * VIEW_SLOT_STRIDE;
}
/* write the result (player, slot) and run the active action's vtable +0x78 */
static void finish_p1d(CPUState* ctx, u32 view, u32 slot, u32 player) {
    g_w32(ctx, result_p1d(ctx, view) + RES_SLOT, slot);
    g_w32(ctx, result_p1d(ctx, view) + RES_PLAYER, player);
    guest_call(ctx, K_ActionList_CallActiveVf78, view);
}
static u32 text_or_empty_p1d(CPUState* ctx, u32 id) {
    u32 s = guest_call(ctx, K_Text_GetString, 0x2B, id);
    return s ? s : K_EMPTY_STRING;
}

/* the yes/no question (action kind 5). Opens the window the first frame; afterwards polls it.
 * Returns 1 when the answer was delivered (the update ends). */
static int yes_no_question_p1d(CPUState* ctx, u32 view, u32 sp)
{
    const u32 window = g_u32(ctx, view + VIEW_YESNO_WINDOW);
    if (window == 0) {
        /* the three button positions (vec2 each) into the frame at sp+0x40 (both words loaded, then stored) */
        for (u32 i = 0; i < 3; i++) {
            const u32 a = g_u32(ctx, K_YesNoButtonPositions + i * 8), b = g_u32(ctx, K_YesNoButtonPositions + i * 8 + 4);
            g_w32(ctx, sp + STK_BTN_POS + i * 8, a);
            g_w32(ctx, sp + STK_BTN_POS + 4 + i * 8, b);
        }
        const u32 title = text_or_empty_p1d(ctx, 0x24);
        const u32 yes = text_or_empty_p1d(ctx, 0x34);
        const u32 no = text_or_empty_p1d(ctx, 0x35);
        /* which button position: the player's field-224 low nibble 7.. -> n-7, 3.. -> n-3, 1.. -> n-1, else 0 */
        const s32 n = (s32)guest_call(ctx, K_AI_Sim_GetPlayerField224LowNibble, active_p1d(ctx, view), 0xFFFFFFFFu);
        s32 pos = 0;
        if (n >= 7) pos = n - 7;
        else if (n >= 3) pos = n - 3;
        else if (n >= 1) pos = n - 1;
        const s32 kind = (s8)g_u32(ctx, record_p1d(ctx, view) + REC_KIND);
        const s32 seat = own_seat_p1d(ctx, view);
        g_w32(ctx, view + VIEW_YESNO_WINDOW,
              guest_call(ctx, K_TWindowMessageYesNoTaskShare_Create, g_u32(ctx, view + VIEW_TASK_PARENT), (u32)seat, (u32)kind));
        guest_call(ctx, K_Vec2_Copy, sp + STK_WIN_POS, sp + STK_BTN_POS);            /* window position */
        if (g_s32(ctx, K_FontModeWord) == 2)
            stfs_p1d(ctx, sp + STK_WIN_POS + 4, fsubs_p1d(lfs_p1d(ctx, sp + STK_WIN_POS + 4), lfs_p1d(ctx, F32_40_0)));
        set_fpr(ctx, 1, lfs_p1d(ctx, F32_200_0));
        guest_call(ctx, K_TWindowMenu_CreateVerticalYesNo_Thunk, g_u32(ctx, view + VIEW_YESNO_WINDOW), title,
                   sp + STK_WIN_POS, sp + STK_BTN_POS + (u32)(pos + 1) * 8, yes, no);
        guest_call(ctx, K_TWindowSub_SetMenuCursor, g_u32(ctx, view + VIEW_YESNO_WINDOW), 0);
        return 0;
    }
    s32 answer = -1;                                                    /* 0 = yes, 1 = no */
    if (guest_call(ctx, K_WindowRef_GetFlag4, window) != 0) {
        answer = 0;
    } else if (guest_call(ctx, K_WindowRef_GetFlag2, g_u32(ctx, view + VIEW_YESNO_WINDOW)) != 0) {
        guest_call(ctx, K_Window_Close_Thunk5, g_u32(ctx, view + VIEW_YESNO_WINDOW));
        answer = (s32)guest_call(ctx, K_WindowRef_GetCurrentEntry, g_u32(ctx, view + VIEW_YESNO_WINDOW)) == 1 ? 0 : 1;
    }
    if (answer < 0) return 0;
    const u32 kind = g_u32(ctx, record_p1d(ctx, view) + REC_KIND);
    g_w32(ctx, result_p1d(ctx, view) + RES_KIND, kind);
    g_w32(ctx, result_p1d(ctx, view) + RES_ANSWER, (u32)answer);
    guest_call(ctx, K_ActionList_CallActiveVf78, view);
    return 1;
}

/* recompute the screen point, second point and light of every (player, slot) */
static void update_slot_points_p1d(CPUState* ctx, u32 view, u32 sp)
{
    for (s32 player = 0; player < PLAYER_COUNT; player++) {
        const u32 prow = view + (u32)player * VIEW_PLAYER_STRIDE;
        for (s32 slot = 0; slot < SLOTS_PER_PLAYER; slot++) {
            const u32 rec = prow + (u32)slot * VIEW_SLOT_STRIDE;
            const u32 pos = rec + VIEW_SCREEN_POS, prev = rec + VIEW_PREV_POS, light = rec + VIEW_LIGHT;
            guest_call(ctx, K_Vec3_Copy, pos, K_FarPoint);
            guest_call(ctx, K_Vec3_Copy, prev, K_FarPoint);
            guest_call(ctx, K_Vec3_Copy, light, K_ZeroVec);
            if (slot < SLOT_LAST_CARD + 1) {
                const u32 card = guest_call(ctx, K_ActionPool_FindCard, view, (u32)slot, (u32)player);
                if (card) {
                    guest_call(ctx, K_TBoardViewHelpers_SetCardEffectA, view, pos, (u32)g_s16(ctx, card + CARD_HANDLE));
                    guest_call(ctx, K_TBoardViewHelpers_SetCardEffectB, view, prev, (u32)g_s16(ctx, card + CARD_HANDLE));
                    guest_call(ctx, K_TBoardViewHelpers_GetCardLightColor, view, light, (u32)g_s16(ctx, card + CARD_HANDLE));
                    /* the screen point is offset by the light vector times r2-0x47D8 (x and y) */
                    const f64 k = lfs_p1d(ctx, F32_0_5);
                    stfs_p1d(ctx, pos, fmadds_p1d(ctx, k, lfs_p1d(ctx, light), lfs_p1d(ctx, pos)));
                    stfs_p1d(ctx, pos + 4, fmadds_p1d(ctx, k, lfs_p1d(ctx, light + 4), lfs_p1d(ctx, pos + 4)));
                } else if (record_kind_p1d(ctx, view) == KIND_PLAYER_SLOT15 && slot == SLOT_LAST_CARD &&
                           guest_call(ctx, K_Battle_IsPlayerActive, (u32)player) != 0) {
                    /* kind 8: an empty slot 15 of an active player gets the board's point for it */
                    guest_call(ctx, K_TBoardViewHelpers_PlayCardSeEx, view, 5, pos, sp + STK_EMPTY_OFS_X, sp + STK_EMPTY_OFS_Y, (u32)player);
                    guest_call(ctx, K_Vec3_Copy, prev, pos);
                    copy_word_p1d(ctx, light, sp + STK_EMPTY_OFS_X);
                    copy_word_p1d(ctx, light + 4, sp + STK_EMPTY_OFS_Y);
                    copy_word_p1d(ctx, light + 8, F32_0_0);
                }
            } else if (g_s32(ctx, record_p1d(ctx, view) + REC_ALLOW_CHARACTER) != 0 &&
                       player == own_seat_p1d(ctx, view)) {
                /* slot 16 = the own character: point from the board, shifted by -(r2-0x47D8 * r2-0x47C0 * d) */
                copy_word_p1d(ctx, sp + STK_CHAR_OFS_X, F32_0_0);
                copy_word_p1d(ctx, sp + STK_CHAR_OFS_Y, F32_0_0);
                guest_call(ctx, K_TBoardViewHelpers_PlayCardSeEx, view, 1, pos, sp + STK_CHAR_OFS_X, sp + STK_CHAR_OFS_Y, (u32)player);
                const f64 scale = lfs_p1d(ctx, F32_0_3), k = lfs_p1d(ctx, F32_0_5);
                const f64 zero = lfs_p1d(ctx, F32_0_0), lscale = lfs_p1d(ctx, F32_1_3);
                f64 v = fnmsubs_p1d(ctx, k, fmuls_p1d(scale, lfs_p1d(ctx, sp + STK_CHAR_OFS_X)), lfs_p1d(ctx, pos));
                stfs_p1d(ctx, pos, v);
                stfs_p1d(ctx, prev, v);
                v = fnmsubs_p1d(ctx, k, fmuls_p1d(scale, lfs_p1d(ctx, sp + STK_CHAR_OFS_Y)), lfs_p1d(ctx, pos + 4));
                stfs_p1d(ctx, pos + 4, v);
                stfs_p1d(ctx, prev + 4, v);
                stfs_p1d(ctx, pos + 8, zero);
                stfs_p1d(ctx, prev + 8, zero);
                stfs_p1d(ctx, light, fmuls_p1d(lscale, lfs_p1d(ctx, sp + STK_CHAR_OFS_X)));
                stfs_p1d(ctx, light + 4, fmuls_p1d(lscale, lfs_p1d(ctx, sp + STK_CHAR_OFS_Y)));
                stfs_p1d(ctx, light + 8, zero);
            }
        }
    }
}

/* one pass of the direction buttons: for each of the 4 camera-facing presets whose button is pressed,
 * look for the nearest card in that direction from the current point (sp+0x34) into sp+0xC / sp+8.
 * `preset` is the frame buffer the preset is read into (its +4 = button, +0x1C = direction vector);
 * `skip_shoulder` skips the buttons 0x10 / 0x20 (yes/no question kind). */
static void move_selection_p1d(CPUState* ctx, u32 view, u32 sp, u32 preset, int skip_shoulder, u32 force)
{
    for (s32 i = 0; i < (s32)guest_call(ctx, K_Global_Return4, view); i++) {
        guest_call(ctx, K_Battle_GetCameraFacingPreset, view, (u32)i, preset);
        const u32 button = g_u32(ctx, preset + PRESET_BUTTON);
        if (skip_shoulder && (button == 0x10 || button == 0x20)) continue;
        if (is_pressed_p1d(ctx, view, button) == 0) continue;
        guest_call(ctx, K_BattlePlayer_Set21C, active_p1d(ctx, view), 1);
        guest_call(ctx, K_TBoardViewHelpers_FindNearestCardInDir, view, sp + STK_CUR_POINT, preset + PRESET_DIRECTION, force, sp + STK_NEW_SLOT, sp + STK_NEW_PLAYER);
    }
}

static void update_target_select_p1d(CPUState* ctx, u32 view, u32 sp);

/**
 * The board view's per-frame target selection (vtable slot of TBoardViewHelpers).
 * r3 = the board view. No result.
 * Original: 0x801E88B4 PSO3_TBoardViewHelpers_UpdateTargetSelect, 819 instructions, frame 0xF0.
 * Host-side effects: pad reads (vtable +0x48 IsPressedWithStick), sounds (SE_Play, PlayCardSe), window
 * creation and the window task update.
 */
void port_TBoardViewHelpers_UpdateTargetSelect(CPUState* ctx)
{
    const u32 view = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0xF0);
    update_target_select_p1d(ctx, view, sp);
    port_frame_leave(ctx, 0xF0);
}

static void update_target_select_p1d(CPUState* ctx, u32 view, u32 sp)
{
    int snap = 0;   /* the selection was re-picked this frame: the frame jumps instead of easing (r31) */

    guest_call(ctx, K_TCardRequestBase_UpdateFadeColor, view);
    const u32 hud = guest_call(ctx, K_Obj_Get61A0, active_p1d(ctx, view));
    if (hud == 0) return;
    const s32 seat0 = own_seat_p1d(ctx, view);
    if ((guest_call(ctx, K_GetU32At5de4Indexed, hud, (u32)seat0) & 0x3001Eu) == 0) return;
    if (guest_call(ctx, K_BattleHud_IsSetPhaseReady, hud, 0) != 0) return;
    g_w32(ctx, view + VIEW_FRAME_COUNT, g_u32(ctx, view + VIEW_FRAME_COUNT) + 1);
    if (g_s32(ctx, view + VIEW_FRAME_COUNT) < 1) return;

    if (record_kind_p1d(ctx, view) == KIND_YES_NO && yes_no_question_p1d(ctx, view, sp)) return;

    /* force = pick any slot, even one not marked selectable (FindNearestCardInDirection r6) */
    s32 force = (guest_call(ctx, K_Object_Get78Bit2, active_p1d(ctx, view)) != 0 || record_kind_p1d(ctx, view) == KIND_FREE) ? 1 : 0;
    if (record_kind_p1d(ctx, view) == KIND_PLAYER_SLOT15) force = 0;

    update_slot_points_p1d(ctx, view, sp);

    const s32 seat = own_seat_p1d(ctx, view);                         /* r28 */
    if (g_s32(ctx, view + VIEW_SEL_SLOT) < 0 || g_s32(ctx, view + VIEW_SEL_PLAYER) < 0) {
        /* kind 8 starts on the record's player's slot 15 */
        if (record_kind_p1d(ctx, view) == KIND_PLAYER_SLOT15 &&
            guest_call(ctx, K_Battle_IsPlayerActive, g_u32(ctx, record_p1d(ctx, view) + REC_PLAYER)) != 0) {
            g_w32(ctx, view + VIEW_SEL_PLAYER, g_u32(ctx, record_p1d(ctx, view) + REC_PLAYER));
            g_w32(ctx, view + VIEW_SEL_SLOT, SLOT_LAST_CARD);
        }
    }

    /* the selection is gone or (unless forced) off screen: take the first on-screen slot */
    int reselect = 1;
    {
        const s32 slot = g_s32(ctx, view + VIEW_SEL_SLOT);
        if (slot >= 0) {
            const s32 player = g_s32(ctx, view + VIEW_SEL_PLAYER);
            if (player >= 0 &&
                (force != 0 || guest_call(ctx, K_TBoardViewHelpers_IsCardSlotOnScreen, view, (u32)slot, (u32)player, 1) != 0))
                reselect = 0;
        }
    }
    if (reselect) {
        g_w32(ctx, view + VIEW_SEL_SLOT, 0);
        g_w32(ctx, view + VIEW_SEL_PLAYER, (u32)own_seat_p1d(ctx, view));
        int found = 0;
        for (s32 player = 0; player < PLAYER_COUNT && !found; player++) {
            for (s32 slot = 0; slot <= SLOT_CHARACTER; slot++) {
                if (guest_call(ctx, K_TBoardViewHelpers_IsCardSlotOnScreen, view, (u32)slot, (u32)player, 1) == 0) continue;
                g_w32(ctx, view + VIEW_SEL_PLAYER, (u32)player);
                g_w32(ctx, view + VIEW_SEL_SLOT, (u32)slot);
                if (slot != SLOT_CHARACTER) { found = 1; snap = 1; break; }   /* the character slot keeps looking */
            }
        }
        if (!found && record_kind_p1d(ctx, view) == KIND_ENDS_IF_EMPTY) {
            /* kind 9 with nothing on screen ends at once: on the character if allowed, else cancelled */
            if (g_s32(ctx, record_p1d(ctx, view) + REC_ALLOW_CHARACTER) != 0) finish_p1d(ctx, view, SLOT_CHARACTER, (u32)seat);
            else finish_p1d(ctx, view, 0xFFFFFFFFu, 0xFFFFFFFFu);
            return;
        }
    }

    if (g_s32(ctx, view + VIEW_SEL_SLOT) < 0 || g_s32(ctx, view + VIEW_SEL_PLAYER) < 0) {
        g_w32(ctx, view + VIEW_SEL_PLAYER, (u32)seat);
        g_w32(ctx, view + VIEW_SEL_SLOT, g_s32(ctx, record_p1d(ctx, view) + REC_ALLOW_CHARACTER) != 0 ? SLOT_CHARACTER : 0);
    }

    /* the pad moves the selection: the nearest card in the pressed direction from the current point */
    g_w32(ctx, sp + STK_NEW_SLOT, 0xFFFFFFFFu);                                  /* new slot */
    g_w32(ctx, sp + STK_NEW_PLAYER, 0xFFFFFFFFu);                                    /* new player */
    guest_call(ctx, K_Vec3_Copy, sp + STK_CUR_POINT,
               slot_rec_p1d(view, g_s32(ctx, view + VIEW_SEL_PLAYER), g_s32(ctx, view + VIEW_SEL_SLOT)) + VIEW_SCREEN_POS);
    if (record_kind_p1d(ctx, view) == KIND_YES_NO) move_selection_p1d(ctx, view, sp, sp + STK_PRESET_B, 1, (u32)force);
    else move_selection_p1d(ctx, view, sp, sp + STK_PRESET_A, 0, (u32)force);
    {
        const s32 new_slot = g_s32(ctx, sp + STK_NEW_SLOT);
        if (new_slot != -1) {
            const s32 new_player = g_s32(ctx, sp + STK_NEW_PLAYER);
            if (new_player != -1) {
                if (g_s32(ctx, view + VIEW_SEL_SLOT) != new_slot || g_s32(ctx, view + VIEW_SEL_PLAYER) != new_player)
                    guest_call(ctx, K_SE_Play, new_slot == SLOT_CHARACTER ? SE_CURSOR_TO_CHARACTER : SE_CURSOR_TO_CARD, 0, 0, 0);
                g_w32(ctx, view + VIEW_SEL_SLOT, g_u32(ctx, sp + STK_NEW_SLOT));
                g_w32(ctx, view + VIEW_SEL_PLAYER, g_u32(ctx, sp + STK_NEW_PLAYER));
            }
        }
    }

    /* cancel / timeout / confirm (not for kinds 5 and 0) */
    if (record_kind_p1d(ctx, view) != KIND_YES_NO && record_kind_p1d(ctx, view) != KIND_FREE) {
        int cancel = 0;
        if (is_pressed_p1d(ctx, view, PAD_CANCEL) != 0 && g_s32(ctx, record_p1d(ctx, view) + REC_ALLOW_CHARACTER) == 0)
            cancel = 1;
        else if (g_s32(ctx, record_p1d(ctx, view) + REC_TIMEOUT) > 0) {
            const s32 limit = g_s32(ctx, record_p1d(ctx, view) + REC_TIMEOUT);   /* re-read after the call */
            if (limit < g_s32(ctx, view + VIEW_FRAME_COUNT)) cancel = 1;
        }
        if (cancel) {
            guest_call(ctx, K_BattlePlayer_Set21C, active_p1d(ctx, view), 1);
            finish_p1d(ctx, view, 0xFFFFFFFFu, 0xFFFFFFFFu);
            guest_call(ctx, K_SE_Play, SE_CANCEL, 0, 0, 0);
            return;
        }
        /* cancel where the character may be chosen jumps to the character */
        if (is_pressed_p1d(ctx, view, PAD_CANCEL) != 0 && g_s32(ctx, record_p1d(ctx, view) + REC_ALLOW_CHARACTER) != 0) {
            guest_call(ctx, K_BattlePlayer_Set21C, active_p1d(ctx, view), 1);
            g_w32(ctx, view + VIEW_SEL_PLAYER, (u32)seat);
            g_w32(ctx, view + VIEW_SEL_SLOT, SLOT_CHARACTER);
        }
        if (is_pressed_p1d(ctx, view, PAD_CONFIRM) != 0 &&
            guest_call(ctx, K_TBoardViewHelpers_IsCardSlotOnScreen, view, g_u32(ctx, view + VIEW_SEL_SLOT),
                       g_u32(ctx, view + VIEW_SEL_PLAYER), 0) != 0) {
            finish_p1d(ctx, view, g_u32(ctx, view + VIEW_SEL_SLOT), g_u32(ctx, view + VIEW_SEL_PLAYER));
            guest_call(ctx, K_SE_Play, g_s32(ctx, view + VIEW_SEL_SLOT) == SLOT_CHARACTER ? SE_CONFIRM_CHARACTER : SE_CONFIRM_CARD, 0, 0, 0);
            return;
        }
    }

    /* the card under the cursor and the selection frame's target corners */
    g_w16(ctx, result_p1d(ctx, view) + RES_CARD, 0xFFFF);
    if (g_s32(ctx, view + VIEW_SEL_SLOT) >= 0 && g_s32(ctx, view + VIEW_SEL_PLAYER) >= 0) {
        const u32 card = guest_call(ctx, K_ActionPool_FindCard, view, g_u32(ctx, view + VIEW_SEL_SLOT), g_u32(ctx, view + VIEW_SEL_PLAYER));
        if (card) {
            const u32 handle = (u32)g_s16(ctx, card + CARD_HANDLE);
            g_w16(ctx, result_p1d(ctx, view) + RES_CARD, handle);
        }
        const u32 rec = slot_rec_p1d(view, g_s32(ctx, view + VIEW_SEL_PLAYER), g_s32(ctx, view + VIEW_SEL_SLOT));
        guest_call(ctx, K_Vec3_Copy, sp + STK_FRAME_POS, rec + (snap ? VIEW_SCREEN_POS : VIEW_PREV_POS));
        if (g_s32(ctx, view + VIEW_SEL_SLOT) == SLOT_CHARACTER)
            guest_call(ctx, K_TBoardViewHelpers_PlayCardSe, view, 1, 1, 0xFFFFFFFFu);
        /* corners: (x, y), (x+w, y), (x, y+h), (x+w, y+h) with w/h = light - r2-0x47B0 and
         * z = r2-0x47B8 + r2-0x47B4 */
        const u32 r = slot_rec_p1d(view, g_s32(ctx, view + VIEW_SEL_PLAYER), g_s32(ctx, view + VIEW_SEL_SLOT));
        const f64 zoff = lfs_p1d(ctx, F32_0_001), margin = lfs_p1d(ctx, F32_19_0);
        const f64 w = fsubs_p1d(lfs_p1d(ctx, r + VIEW_LIGHT), margin);
        copy_word_p1d(ctx, sp + STK_FRAME_POS + 8, F32_0_99);
        const f64 h = fsubs_p1d(lfs_p1d(ctx, r + VIEW_LIGHT + 4), margin);
        const u32 t = view + VIEW_FRAME_TARGET;
        copy_word_p1d(ctx, t + VEC3_X, sp + STK_FRAME_POS);
        copy_word_p1d(ctx, t + VEC3_Y, sp + STK_FRAME_POS + 4);
        stfs_p1d(ctx, t + VEC3_Z, fadds_p1d(zoff, lfs_p1d(ctx, sp + STK_FRAME_POS + 8)));
        stfs_p1d(ctx, t + VEC3_BYTES + VEC3_X, fadds_p1d(w, lfs_p1d(ctx, sp + STK_FRAME_POS)));
        copy_word_p1d(ctx, t + VEC3_BYTES + VEC3_Y, sp + STK_FRAME_POS + 4);
        stfs_p1d(ctx, t + VEC3_BYTES + VEC3_Z, fadds_p1d(zoff, lfs_p1d(ctx, sp + STK_FRAME_POS + 8)));
        copy_word_p1d(ctx, t + VEC3_BYTES * 2 + VEC3_X, sp + STK_FRAME_POS);
        stfs_p1d(ctx, t + VEC3_BYTES * 2 + VEC3_Y, fadds_p1d(h, lfs_p1d(ctx, sp + STK_FRAME_POS + 4)));
        stfs_p1d(ctx, t + VEC3_BYTES * 2 + VEC3_Z, fadds_p1d(zoff, lfs_p1d(ctx, sp + STK_FRAME_POS + 8)));
        stfs_p1d(ctx, t + VEC3_BYTES * 3 + VEC3_X, fadds_p1d(w, lfs_p1d(ctx, sp + STK_FRAME_POS)));
        stfs_p1d(ctx, t + VEC3_BYTES * 3 + VEC3_Y, fadds_p1d(h, lfs_p1d(ctx, sp + STK_FRAME_POS + 4)));
        stfs_p1d(ctx, t + VEC3_BYTES * 3 + VEC3_Z, fadds_p1d(zoff, lfs_p1d(ctx, sp + STK_FRAME_POS + 8)));
    }

    /* the drawn frame jumps to the target after a re-pick, else eases towards it */
    for (u32 c = 0; c < 4; c++) {
        const u32 now = view + VIEW_FRAME_NOW + c * VEC3_BYTES, target = view + VIEW_FRAME_TARGET + c * VEC3_BYTES;
        if (snap) guest_call(ctx, K_Vec3_Copy, now, target);
        else {
            set_fpr(ctx, 1, lfs_p1d(ctx, F32_0_5));
            guest_call(ctx, K_Vec3_LerpInPlace, now, target);
        }
    }

    if (g_u32(ctx, view + VIEW_TASK_PARENT) != 0 &&
        guest_call(ctx, K_ActionList_IsInactiveOrDone, view, 0) == 0 &&
        g_u32(ctx, active_p1d(ctx, view) + ACTIVE_STATE) > 2)
        guest_call(ctx, K_TObject_UpdateChildren, g_u32(ctx, view + VIEW_TASK_PARENT));
}
