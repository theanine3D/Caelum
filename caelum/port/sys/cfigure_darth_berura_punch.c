/* rp1e.c - region-dependent functions, readable ports of the PAL code:
 *   801CB2B8 PSO3_TYesNoDialog_Update                    (the memory-card screenshot yes/no dialog state machine)
 *   801FA970 PSO3_TCFigureDarthBeruraPunch_StateReturn   (Darth Berura's flying punch: the "fly on" state)
 *   801FAA1C PSO3_TCFigureDarthBeruraPunch_Create        (Darth Berura's flying punch: launch)
 *
 * All offsets are the PAL layout (the PAL punch object has an extra Vec3 at +0x15C, so its fields from
 * +0x15C on sit 0xC higher than on the USA / Japan discs). */
#include "port.h"

/* ---- callees ---- */
static const u32 K_MemCard_ProbeForScreenshot    = PSO3_MemCard_ProbeForScreenshot;
static const u32 K_TYesNo_SetModeAndShowMessage  = PSO3_TYesNoDialog_SetModeAndShowMessage;   /* (dialog, message mode, has-default-no) */
static const u32 K_TYesNo_ShowYesNoWindow        = PSO3_TYesNoDialog_ShowYesNoWindow;   /* (dialog, text, has-default-no) */
static const u32 K_Text_GetString                = PSO3_Text_GetString_8008DBDC;   /* (collection, id) -> text */
static const u32 K_WindowRef_GetFlag4            = PSO3_WindowRef_GetFlag4;   /* window cancelled */
static const u32 K_WindowRef_GetFlag2            = PSO3_WindowRef_GetFlag2;   /* window confirmed */
static const u32 K_WindowRef_GetCurrentEntry     = PSO3_WindowRef_GetCurrentEntry;   /* 0 = "yes" */
static const u32 K_Pad_IsPressed                 = PSO3_Pad_IsPressed;
static const u32 K_Pad_IsPressedWithStick        = PSO3_Pad_IsPressedWithStick;
static const u32 K_SE_Play                       = PSO3_SE_Play_80130608;
static const u32 K_ScreenShot_SaveToMemCard      = PSO3_ScreenShot_SaveToMemCard;
static const u32 K_DownloadData_VerifyAndClose   = PSO3_DownloadData_VerifyAndClose;
static const u32 K_MemCard_DeleteScreenshot      = PSO3_MemCard_DeleteScreenshot;
static const u32 K_MemCard_GetLastStatus         = PSO3_MemCard_GetLastStatus;
static const u32 K_MemCard_Format                = PSO3_MemCard_Format;
static const u32 K_MemCard_FinishAndClose        = PSO3_MemCard_FinishAndClose;
static const u32 K_TObjFieldBase_GetPosPtr       = PSO3_TObjFieldBase_GetPosPtr;
static const u32 K_Nj_Vec3_Distance              = PSO3_Nj_Vec3_Distance_803906A8;   /* (a, b) -> f1 */
static const u32 K_Vec3_Copy                     = PSO3_Vec3_Copy_8000EF4C;   /* (dst, src) */
static const u32 K_DarthPunch_SnapToGround       = PSO3_TCFigureDarthBeruraPunch_SnapToGround;
static const u32 K_FieldObj_FindById             = PSO3_FieldObj_FindById_800B0D30;
static const u32 K_Nj_Sin                        = PSO3_Nj_Sin_80384780;   /* (angle) -> f1 */
static const u32 K_Nj_Cos                        = PSO3_Nj_Cos_8038479C;   /* (angle) -> f1 */
static const u32 K_DarthPunch_ResetTimers        = PSO3_TCFigureDarthBeruraPunch_ResetTimers;

/* ---- data ---- */
static const u32 K_YesNoCooldown      = 0x80581F20u - 0x49E0u;  /* s32 frame counter: >0 forces probe status -4, counts down */
static const u32 K_YesNoJumpTable2    = G_YES_NO_JUMP_TABLE2;            /* the mode switch's jump table (r3 left at its address) */
static const u32 K_PadPlain           = G_BATTLE_CARD_TABLE + 0x20u;    /* pad record read by Pad_IsPressed */
static const u32 K_PadStick           = G_BATTLE_CARD_TABLE + 0x160u;   /* pad record read by Pad_IsPressedWithStick */
static const u32 K_PadButtonOk        = 6;
static const u32 K_SeCursorOk         = 0x51426u;               /* menu "decide" sound */

/* TYesNoDialog fields */
enum {
    YN_MODE   = 0x1C,   /* state machine mode, 0..16 */
    YN_FLAGS  = 0x20,   /* bit 0 = busy with a memory-card job (skips the probe), bit 1 = window open */
    YN_RESULT = 0x24,   /* outcome when mode reaches 16: 1 = probe OK, 2 = no / cancelled, 3 = yes */
    YN_MSG    = 0x28,   /* current message mode (SetModeAndShowMessage skips a repeat) */
    YN_WINDOW = 0x2C,   /* the yes/no window reference */
};
enum { YN_BUSY = 1u, YN_WINDOW_OPEN = 2u };
enum { YN_MODE_DONE = 0x10 };
/* YN_RESULT values (written when the mode reaches YN_MODE_DONE) */
enum { YN_RESULT_PENDING = 0, YN_RESULT_PROBE_OK = 1, YN_RESULT_NO = 2, YN_RESULT_YES = 3 };
/* message mode 0x13 (YN_MSG) = the "format the card?" yes/no window is showing */
enum { YN_MSG_FORMAT_WINDOW = 0x13 };
/* status codes returned by MemCard_ProbeForScreenshot that the dialog reacts to */
enum { YN_STATUS_COOLDOWN = -4 };

static void yn_finish(CPUState* ctx, u32 self, u32 result)
{
    g_w32(ctx, self + YN_RESULT, result);
    g_w32(ctx, self + YN_MODE, YN_MODE_DONE);
}
static void yn_flags_set(CPUState* ctx, u32 self, u32 bits) { g_w32(ctx, self + YN_FLAGS, g_u32(ctx, self + YN_FLAGS) | bits); }
static void yn_flags_clear(CPUState* ctx, u32 self, u32 bits) { g_w32(ctx, self + YN_FLAGS, g_u32(ctx, self + YN_FLAGS) & ~bits); }
static void yn_message(CPUState* ctx, u32 self, u32 msg, u32 default_no)
{
    guest_call(ctx, K_TYesNo_SetModeAndShowMessage, self, msg, default_no);
}
/* the "OK" button (plain, or with the stick) - plays the decide sound when pressed */
static int yn_ok_pressed(CPUState* ctx)
{
    if (!guest_call(ctx, K_Pad_IsPressed, K_PadPlain, K_PadButtonOk) &&
        !guest_call(ctx, K_Pad_IsPressedWithStick, K_PadStick, K_PadButtonOk))
        return 0;
    guest_call(ctx, K_SE_Play, K_SeCursorOk, 0, 0, 0);
    return 1;
}

/* TYesNoDialog_Update - one frame of the memory-card screenshot dialog.
 *   r3 = the dialog.
 * Part 1 (only while no card job runs, flag bit 0 clear): probe the card for a screenshot slot
 * (status -4 while the cooldown counter is non-zero) and, while the dialog idles in mode 4 (or 0 for
 * -9), pick the message for that status. Part 2: the mode state machine - open windows, read yes/no,
 * save / delete / format, wait for the OK button. Most paths end by counting the cooldown down; a
 * cancelled window (GetFlag4) returns at once without it.
 * Result r3: the cooldown value before the decrement, or 2 on the cancelled-window return.
 * Original: 801CB2B8 PSO3_TYesNoDialog_Update, 420 instructions (two jump tables, 8046AA5C / 8046AA18). */
static void yesno_update_body(CPUState* ctx, u32 self)
{
    /* Part 1: no card job running -> probe the card and react to its status */
    if (!(g_u32(ctx, self + YN_FLAGS) & YN_BUSY)) {
        s32 status = (s32)guest_call(ctx, K_MemCard_ProbeForScreenshot, self);
        if (g_u32(ctx, K_YesNoCooldown) != 0) status = YN_STATUS_COOLDOWN;
        const u32 mode = g_u32(ctx, self + YN_MODE);
        switch (status) {
        case -9:
            if (mode == 4 || mode == 0) { yn_message(ctx, self, 7, 1); g_w32(ctx, self + YN_MODE, 9); }
            break;
        case -8:
            if (mode == 4 && g_u32(ctx, self + YN_MSG) != YN_MSG_FORMAT_WINDOW) {
                g_w32(ctx, self + YN_MSG, YN_MSG_FORMAT_WINDOW);
                const u32 text = guest_call(ctx, K_Text_GetString, 0xE, 5);
                guest_call(ctx, K_TYesNo_ShowYesNoWindow, self, text, 0);
            }
            break;
        case -7:
            if (mode == 4) { yn_message(ctx, self, 5, 1); g_w32(ctx, self + YN_MODE, 7); }
            break;
        case -6:
            if (mode == 4) yn_message(ctx, self, 0xB, 0);
            break;
        case -5:
            break;
        case YN_STATUS_COOLDOWN:
            if (g_u32(ctx, self + YN_FLAGS) & YN_WINDOW_OPEN) {
                g_w32(ctx, self + YN_RESULT, YN_RESULT_PENDING);
                g_w32(ctx, self + YN_MODE, 3);
            }
            if (g_u32(ctx, self + YN_MODE) == 4) yn_message(ctx, self, 1, 0);
            break;
        case -3:
            if (mode == 4) { yn_message(ctx, self, 2, 1); g_w32(ctx, self + YN_MODE, 0xB); }
            break;
        case -2:
            if (mode == 4) yn_message(ctx, self, 3, 0);
            break;
        case -1:
            if (mode == 4) { yn_message(ctx, self, 4, 1); g_w32(ctx, self + YN_MODE, 7); }
            break;
        case 0:
            if (mode == 4) { yn_message(ctx, self, 6, 0); g_w32(ctx, self + YN_MODE, 5); }
            break;
        case 1:
            yn_flags_set(ctx, self, YN_WINDOW_OPEN);
            g_w32(ctx, self + YN_RESULT, YN_RESULT_PROBE_OK);
            g_w32(ctx, self + YN_MODE, YN_MODE_DONE);
            break;
        default:
            break;
        }
    }

    /* Part 2: the mode state machine */
    const u32 win_ref = self + YN_WINDOW;
    switch (g_u32(ctx, self + YN_MODE)) {
    case 0: case 1:                                       /* show the first question */
        yn_message(ctx, self, 0, 1);
        g_w32(ctx, self + YN_MODE, 2);
        /* fall through */
    case 2:                                               /* wait for its answer */
        if (guest_call(ctx, K_WindowRef_GetFlag4, g_u32(ctx, win_ref))) {
            yn_finish(ctx, self, YN_RESULT_NO);
            ctx->gpr[3] = 2;
            return;
        }
        if (guest_call(ctx, K_WindowRef_GetFlag2, g_u32(ctx, win_ref))) {
            if (guest_call(ctx, K_WindowRef_GetCurrentEntry, g_u32(ctx, win_ref)) == 0)
                g_w32(ctx, self + YN_MODE, 3);
            else
                yn_finish(ctx, self, YN_RESULT_NO);
        }
        break;
    case 3:                                               /* close the window, idle */
        yn_flags_clear(ctx, self, YN_WINDOW_OPEN);
        g_w32(ctx, self + YN_MODE, 4);
        /* fall through */
    case 4:                                               /* idle: OK backs out */
        if (yn_ok_pressed(ctx)) {
            yn_flags_clear(ctx, self, YN_WINDOW_OPEN);
            yn_finish(ctx, self, YN_RESULT_NO);
        }
        break;
    case 5:                                               /* save the screenshot */
        yn_flags_set(ctx, self, YN_BUSY);
        guest_call(ctx, K_ScreenShot_SaveToMemCard, K_YesNoJumpTable2);
        g_w32(ctx, self + YN_MODE, 6);
        /* fall through */
    case 6:                                               /* wait for the card write */
        if (guest_call(ctx, K_DownloadData_VerifyAndClose)) {
            yn_flags_clear(ctx, self, YN_BUSY);
            g_w32(ctx, self + YN_MODE, 3);
        }
        break;
    case 7:
        yn_flags_set(ctx, self, YN_WINDOW_OPEN);
        g_w32(ctx, self + YN_MODE, 8);
        /* fall through */
    case 8:                                               /* yes -> result 3, no -> result 2 */
        if (guest_call(ctx, K_WindowRef_GetFlag4, g_u32(ctx, win_ref))) {
            yn_flags_clear(ctx, self, YN_WINDOW_OPEN);
            yn_finish(ctx, self, YN_RESULT_NO);
            ctx->gpr[3] = 2;
            return;
        }
        if (guest_call(ctx, K_WindowRef_GetFlag2, g_u32(ctx, win_ref))) {
            yn_flags_clear(ctx, self, YN_WINDOW_OPEN);
            if (guest_call(ctx, K_WindowRef_GetCurrentEntry, g_u32(ctx, win_ref)) == 0)
                yn_finish(ctx, self, YN_RESULT_YES);
            else
                yn_finish(ctx, self, YN_RESULT_NO);
        }
        break;
    case 9:
        yn_flags_set(ctx, self, YN_WINDOW_OPEN);
        g_w32(ctx, self + YN_MODE, 0xA);
        /* fall through */
    case 0xA:                                             /* yes -> delete the screenshot */
        if (guest_call(ctx, K_WindowRef_GetFlag4, g_u32(ctx, win_ref))) {
            yn_flags_clear(ctx, self, YN_WINDOW_OPEN);
            yn_finish(ctx, self, YN_RESULT_NO);
            ctx->gpr[3] = 2;
            return;
        }
        if (guest_call(ctx, K_WindowRef_GetFlag2, g_u32(ctx, win_ref))) {
            yn_flags_clear(ctx, self, YN_WINDOW_OPEN);
            const u32 entry = guest_call(ctx, K_WindowRef_GetCurrentEntry, g_u32(ctx, win_ref));
            if (entry == 0) {
                guest_call(ctx, K_MemCard_DeleteScreenshot, entry);
                if ((s32)guest_call(ctx, K_MemCard_GetLastStatus, 1) == -246) {
                    yn_message(ctx, self, 0xA, 0);
                    g_w32(ctx, self + YN_MODE, 0xF);
                } else {
                    yn_finish(ctx, self, YN_RESULT_NO);
                }
            } else {
                yn_finish(ctx, self, YN_RESULT_NO);
            }
        }
        break;
    case 0xB:
        yn_flags_set(ctx, self, YN_WINDOW_OPEN);
        g_w32(ctx, self + YN_MODE, 0xC);
        /* fall through */
    case 0xC:                                             /* yes -> format the card */
        if (guest_call(ctx, K_WindowRef_GetFlag4, g_u32(ctx, win_ref))) {
            yn_flags_clear(ctx, self, YN_WINDOW_OPEN);
            yn_finish(ctx, self, YN_RESULT_NO);
            ctx->gpr[3] = 2;
            return;
        }
        if (guest_call(ctx, K_WindowRef_GetFlag2, g_u32(ctx, win_ref))) {
            yn_flags_clear(ctx, self, YN_WINDOW_OPEN);
            if (guest_call(ctx, K_WindowRef_GetCurrentEntry, g_u32(ctx, win_ref)) == 0)
                g_w32(ctx, self + YN_MODE, 0xD);
            else
                yn_finish(ctx, self, YN_RESULT_NO);
        }
        break;
    case 0xD:                                             /* start the format */
        if (guest_call(ctx, K_MemCard_Format, 1, 0, 0, 0, 0) == 0) {
            yn_message(ctx, self, 8, 0);
            yn_flags_set(ctx, self, YN_BUSY);
            g_w32(ctx, self + YN_MODE, 0xE);
        } else {
            yn_message(ctx, self, 9, 0);
            g_w32(ctx, self + YN_MODE, 0xF);
        }
        break;
    case 0xE:                                             /* wait for the format */
        if (guest_call(ctx, K_MemCard_FinishAndClose, 1) == 0) {
            if ((s32)guest_call(ctx, K_MemCard_GetLastStatus, 1) == -127) {
                yn_message(ctx, self, 9, 0);
                g_w32(ctx, self + YN_MODE, 0xF);
            } else {
                yn_flags_clear(ctx, self, YN_BUSY);
                g_w32(ctx, self + YN_MODE, 0);
            }
        }
        break;
    case 0xF:                                             /* error message: OK returns to idle */
        if (yn_ok_pressed(ctx)) g_w32(ctx, self + YN_MODE, 3);
        break;
    default:                                              /* 16 = done, others: nothing */
        break;
    }

    /* count the cooldown down; the result is its value before the decrement */
    const u32 cooldown = g_u32(ctx, K_YesNoCooldown);
    if (cooldown != 0) g_w32(ctx, K_YesNoCooldown, cooldown - 1);
    ctx->gpr[3] = cooldown;
}

void port_TYesNoDialog_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = self;                                  /* the original keeps the dialog in r31 (callees spill it) */
    yesno_update_body(ctx, self);
    ctx->gpr[31] = s31;
}

/* ================= TCFigureDarthBeruraPunch (PAL layout) ================= */
enum {
    DP_POS        = 0x38,    /* Vec3 position (x +0x38, y +0x3C, z +0x40) */
    DP_ANGLE      = 0x60,    /* s32 heading */
    DP_OWNER_ID   = 0x100,   /* u16 id of the figure that threw the punch */
    DP_STATE      = 0x120,   /* DP_STATE_FLYING / DP_STATE_RETURNED */
    DP_TARGET     = 0x124,   /* creation argument 2 */
    DP_DIR        = 0x128,   /* Vec3 direction (sin, 0, cos) */
    DP_SPEED      = 0x134,   /* f32 */
    DP_POS2       = 0x144,   /* Vec3 copy of the position */
    DP_START      = 0x15C,   /* Vec3 launch point (PAL-only field) */
    DP_SCALE      = 0x168,   /* f32 grows by 0.15 per frame up to 2.0 */
    DP_DIST       = 0x16C,   /* f32 distance travelled, +10 per frame */
};

enum { DP_STATE_FLYING = 1, DP_STATE_RETURNED = 2 };

/* store a float into guest memory (f64 -> f32, round to single) */
static void w_f32(CPUState* ctx, u32 a, f64 v)
{
    union { f32 f; u32 u; } x;
    x.f = (f32)v;
    g_w32(ctx, a, x.u);
}
/* constant-pool slots, as offsets below GUEST_R2 (read with c_r2(ctx, -OFFSET)) */
enum {
    POOL_F32_0_0     = 0x46A0,   /* f32 0.0 */
    POOL_F32_10_0    = 0x4694,   /* f32 10.0: punch step per frame, distance step per frame */
    POOL_F32_0_15    = 0x4690,   /* f32 0.15: scale growth per frame */
    POOL_F32_2_0     = 0x468C,   /* f32 2.0: maximum scale */
    POOL_F32_2000_0  = 0x4688,   /* f32 2000.0: maximum flight distance from the launch point */
    POOL_F32_300_0   = 0x4684,   /* f32 300.0: launch speed */
};
static f64 c_r2(CPUState* ctx, s32 off) { return (f64)g_f32(ctx, GUEST_R2 + (u32)off); }

/* fmadds as the recompiler does it: a * c + b with one single-precision rounding; on an
 * FP exception ppc_fma fails and the destination keeps its old value */
static f64 fmadds_or(CPUState* ctx, f64 a, f64 c, f64 b, f64 old)
{
    f64 r;
    return ppc_fma(ctx, a, c, b, true, false, false, &r) ? r : old;
}

/* TCFigureDarthBeruraPunch_StateReturn - one frame of the flying punch: the scale grows by 0.15 (capped
 * at 2.0), it moves 10 units along its direction (position and its copy), the travelled distance grows by
 * 10; once it is more than 2000 units from the launch point the state becomes 2.
 *   r3 = the punch.  Result: f1 = the distance (from Nj_Vec3_Distance).
 * Original: 801FA970 PSO3_TCFigureDarthBeruraPunch_StateReturn, 43 instructions. */
void port_TCFigureDarthBeruraPunch_StateReturn(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = self;

    /* grow the scale by 0.15 per frame, capped at 2.0 */
    const f64 grow = c_r2(ctx, -POOL_F32_0_15);
    const f64 max_scale = c_r2(ctx, -POOL_F32_2_0);
    w_f32(ctx, self + DP_SCALE, (f32)((f64)g_f32(ctx, self + DP_SCALE) + grow));
    if ((f64)g_f32(ctx, self + DP_SCALE) > max_scale)
        w_f32(ctx, self + DP_SCALE, max_scale);

    /* the travelled distance grows by one step */
    const f64 step = c_r2(ctx, -POOL_F32_10_0);
    w_f32(ctx, self + DP_DIST, (f32)((f64)g_f32(ctx, self + DP_DIST) + step));

    /* move one step along the direction (x and z), updating the position and its copy;
     * nz's "old" value is dir_x, as the recompiled original leaves it on a FP exception */
    const f64 dir_x = g_f32(ctx, self + DP_DIR + 0), pos_x = g_f32(ctx, self + DP_POS + 0);
    const f64 dir_z = g_f32(ctx, self + DP_DIR + 8), pos_z = g_f32(ctx, self + DP_POS + 8);
    const f64 nx = fmadds_or(ctx, step, dir_x, pos_x, pos_x);
    const f64 nz = fmadds_or(ctx, step, dir_z, pos_z, dir_x);
    w_f32(ctx, self + DP_POS + 0, nx);
    w_f32(ctx, self + DP_POS2 + 0, nx);
    w_f32(ctx, self + DP_POS + 8, nz);
    w_f32(ctx, self + DP_POS2 + 8, nz);

    /* leave the flight once farther than 2000 units from the launch point */
    const u32 owner_pos = guest_call(ctx, K_TObjFieldBase_GetPosPtr, self);
    guest_call(ctx, K_Nj_Vec3_Distance, self + DP_START, owner_pos);   /* f1 = distance, left as the result */
    if (ctx->fpr[1] > c_r2(ctx, -POOL_F32_2000_0))
        g_w32(ctx, self + DP_STATE, DP_STATE_RETURNED);

    ctx->gpr[31] = s31;
}

/* TCFigureDarthBeruraPunch_Create - launch the punch.
 *   r3 = the punch, r4 = target value (stored at +0x124), r5 = start position (Vec3*), r7 = heading.
 * Copies the start to the position, its copy and the launch point, snaps to the ground, takes the
 * owner figure's heading (0 if not found), then sets direction (sin, 0, cos) of r7, speed 300, heading = r7,
 * resets the timers and enters state 1.  Result: f1 = cos(heading) (Nj_Cos), r3 from ResetTimers.
 * Original: 801FAA1C PSO3_TCFigureDarthBeruraPunch_Create, 48 instructions. */
void port_TCFigureDarthBeruraPunch_Create(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], target = ctx->gpr[4], start = ctx->gpr[5], heading = ctx->gpr[7];
    const u32 s29 = ctx->gpr[29], s30 = ctx->gpr[30], s31 = ctx->gpr[31];
    ctx->gpr[29] = self; ctx->gpr[30] = start; ctx->gpr[31] = heading;   /* as the original holds them */

    /* copy the start into the position, its copy and the launch point, then snap to the ground */
    g_w32(ctx, self + DP_TARGET, target);
    guest_call(ctx, K_Vec3_Copy, self + DP_POS2, start);
    guest_call(ctx, K_Vec3_Copy, self + DP_POS, start);
    guest_call(ctx, K_Vec3_Copy, self + DP_START, start);
    guest_call(ctx, K_DarthPunch_SnapToGround, self);

    /* take the owner figure's heading (0 if it is gone); overwritten below with r7 */
    const u32 owner = guest_call(ctx, K_FieldObj_FindById, g_u16(ctx, self + DP_OWNER_ID));
    g_w32(ctx, self + DP_ANGLE, owner != 0 ? g_u32(ctx, owner + DP_ANGLE) : 0);

    /* direction = (sin, 0, cos) of the heading, speed 300, heading = r7, reset timers, enter the flying state */
    guest_call(ctx, K_Nj_Sin, heading);
    w_f32(ctx, self + DP_DIR + 0, ctx->fpr[1]);
    w_f32(ctx, self + DP_DIR + 4, c_r2(ctx, -POOL_F32_0_0));
    guest_call(ctx, K_Nj_Cos, heading);
    w_f32(ctx, self + DP_DIR + 8, ctx->fpr[1]);
    w_f32(ctx, self + DP_SPEED, c_r2(ctx, -POOL_F32_300_0));
    g_w32(ctx, self + DP_ANGLE, heading);
    guest_call(ctx, K_DarthPunch_ResetTimers, self);
    g_w32(ctx, self + DP_STATE, DP_STATE_FLYING);

    ctx->gpr[29] = s29; ctx->gpr[30] = s30; ctx->gpr[31] = s31;
}
