/* online5.c - online / lobby / chat: the chat balloon (TChatBalloon) draw and update code, the chat
 * log window (TWindowChatLog) flag setters, the chat input window (TWindowChat) IME / keyboard helpers,
 * the menu icon line constructor, the online win/loss getter thunks and the lobby player motion pool.
 *
 * Every function here is a port of recompiled PowerPC code; see port.h for the rules of a port. All
 * callees go through guest_call (ported or not). Float arguments to callees are put in ctx->fpr[1..4]
 * (guest_call only carries the integer registers); float results are read back from ctx->fpr[1].
 *
 * Notes on fidelity (not run yet):
 *  - the original spills f28..f31 in its prologue and restores them in the epilogue; the ports keep those
 *    values in host locals, so the spill words in the frame and the quantised second lane of the
 *    callee-saved registers are not reproduced (the frame words the wrapper writes come from generated/ports_frames.inc).
 *  - the int->float conversion scratch words the original stores on the stack (0x4330... magic) are not
 *    written: nothing reads them.
 *  - fcmpo+branch pairs are written with the exact NaN behaviour of the branch used. */

#include "port.h"

#include <math.h>
#include <limits.h>

/* ---- prototypes ---- */
void port_TChatBalloon_EllipseEdgePoint(CPUState* ctx);
void port_TChatBalloon_ClampToScreen(CPUState* ctx);
void port_TWindowChatLog_SetFlagsAndFree(CPUState* ctx);
void port_TWindowChatLog_SetFlags(CPUState* ctx);
void port_TChatBalloon_DrawStatusIcons(CPUState* ctx);
void port_TChatBalloon_DrawNameTag(CPUState* ctx);
void port_TChatBalloon_DrawTail(CPUState* ctx);
void port_TWindowChatLog_DrawFrame(CPUState* ctx);
void port_TChatBalloon_DrawFrame(CPUState* ctx);
void port_TChatBalloon_Render(CPUState* ctx);
void port_TChatBalloon_Update(CPUState* ctx);
void port_TChatBalloon_Dtor(CPUState* ctx);
void port_TWindowChat_CycleCandidateAndResetThunk(CPUState* ctx);
void port_TWindowChat_CycleCandidateAndSubmit(CPUState* ctx);
void port_TWindowChat_CommitImeText_Thunk(CPUState* ctx);
void port_TWindowChat_HandleImeCommit(CPUState* ctx);
void port_TWindowChat_EncodeInput(CPUState* ctx);
void port_TWindowChat_ResetLists_Thunk(CPUState* ctx);
void port_TWindowChat_ResetLists(CPUState* ctx);
void port_TWindowChat_InitInputLine(CPUState* ctx);
void port_TWindowChat_DrawInputBg(CPUState* ctx);
void port_TWindowChat_UpdateImeAndKbd(CPUState* ctx);
void port_TWindowMenuIconLine_Ctor(CPUState* ctx);
void port_OnlineLosses_Get_Thunk(CPUState* ctx);
void port_OnlineWins_Get_Thunk(CPUState* ctx);
void port_NetConfig_BuildSettingsFlagsAlt_Thunk(CPUState* ctx);
void port_Lobby_GetValidMode598C_Thunk(CPUState* ctx);
void port_Lobby_GetValidMode598C_Thunk2(CPUState* ctx);
void port_PlyMotionSet_Lobby_GetMotionBuf(CPUState* ctx);
void port_PlyMotionSet_Lobby_LoadForPlayer(CPUState* ctx);
void port_PlyMotionPool_Lobby_Free(CPUState* ctx);
void port_PlyMotionPool_Lobby_Alloc(CPUState* ctx);
void port_PlyMotionSet_ShutdownLobby(CPUState* ctx);
void port_PlyMotionSet_InitLobby(CPUState* ctx);

/* ---- float helpers ---- */
/* a float of the game's constant pool: `off(r2)` */
static float C(CPUState* ctx, s32 off) { return g_f32(ctx, GUEST_R2 + (u32)off); }
static float G(CPUState* ctx, u32 a) { return g_f32(ctx, a); }
static void wf(CPUState* ctx, u32 a, float v) { union { float f; u32 u; } x; x.f = v; g_w32(ctx, a, x.u); }
static double g_f64(CPUState* ctx, u32 a) {
    union { u64 u; double d; } x;
    x.u = ((u64)g_u32(ctx, a) << 32) | g_u32(ctx, a + 4);
    return x.d;
}
/* float registers as the game sets them with lfs (both lanes) */
static void setf(CPUState* ctx, u32 r, float v) { ctx->fpr[r] = (f64)v; ctx->ps1[r] = (f64)v; }
static float rf(CPUState* ctx, u32 r) { return (float)ctx->fpr[r]; }
/* fctiwz: round toward zero with saturation; NaN gives the most negative value */
static u32 fctiwz(double v) {
    if (v != v) return 0x80000000u;
    if (v >= 2147483648.0) return 0x7FFFFFFFu;
    if (v <= -2147483649.0) return 0x80000000u;
    return (u32)(s32)v;
}

/* ---- names for offsets, flags and constants (see the doc comments of the functions) ---- */
/* TChatBalloon / TWindowChatLog (window base) fields */
enum {
    BALLOON_VTABLE = 0x18,
    BALLOON_SLOT = 0x20,
    BALLOON_PARTS = 0x24,
    BALLOON_FLAGS = 0x30,
    BALLOON_TARGET_X = 0x34,
    BALLOON_TARGET_Y = 0x38,
    BALLOON_SIZE_W = 0x3c,
    BALLOON_SIZE_H = 0x40,
    BALLOON_EASED_W = 0x4c,
    BALLOON_EASED_H = 0x50,
    BALLOON_POS_X = 0x44,
    BALLOON_POS_Y = 0x48,
    BALLOON_EASE_STEPS = 0x54,
    BALLOON_TIMER = 0x60,
    BALLOON_ANCHOR_SLOT = 0x76,
    BALLOON_SPEAKER_ID = 0x7c,
    BALLOON_SCALE = 0x88,
    BALLOON_SPEAKER_X = 0x98,
    BALLOON_DEPTH = 0x58,
    BALLOON_FADE = 0x5c,
    BALLOON_STATE = 0x74,
    BALLOON_INIT_DONE = 0x75,
    BALLOON_FLAGS78 = 0x78,
    BALLOON_COUNTDOWN = 0x7a,
    BALLOON_SPRITE = 0x80,
    BALLOON_COLOR = 0x8c,
    BALLOON_SMOOTH_X = 0x90,
    BALLOON_SMOOTH_Y = 0x94
};
/* balloon record (r4 of DrawStatusIcons / DrawNameTag) and the style / draw-params record (BuildDrawParamsScrolled) */
enum { BREC_AGE = 0x30, BREC_SCALE = 0x38, BSTYLE_ANCHOR_X = 0x20, BSTYLE_ANCHOR_Y = 0x24, BSTYLE_SCALE_X = 0x28, BSTYLE_SCALE_Y = 0x2c };
/* TWindowChat fields */
enum {
    CHAT_SIZE_W = 0x3c,
    CHAT_SIZE_H = 0x40,
    CHAT_FRAME_W = 0x4c,
    CHAT_FRAME_H = 0x50,
    CHAT_STATE = 0x64,
    CHAT_CUR_LIST = 0x6c,
    CHAT_INPUT_LIST = 0x70,
    CHAT_ALT_LIST = 0x88,
    CHAT_INPUT_FLAGS = 0xb8
};
enum { LIST_COUNT = 4, LIST_HEAD = 0x10 };                   /* input list: entry count, first entry */
/* TChatBalloon state byte (BALLOON_STATE), see port_TChatBalloon_Update */
enum { BST_START = 0, BST_SHOW_INIT = 1, BST_GROW = 2, BST_SHOWN_INIT = 3, BST_SHOWN = 4, BST_HIDE_INIT = 5, BST_SHRINK = 6, BST_FADE_INIT = 7, BST_FADE = 8, BST_DELETE = 9 };
#define BALLOON_FLAG_COUNTDOWN 8u        /* BALLOON_FLAGS78 bit: the display countdown runs */
#define BALLOON_ICON_MASK 0x780u         /* BALLOON_FLAGS78 bits 0x80..0x400: the four status icons */
#define CHATSTATE_CANDIDATES 4u          /* CHAT_STATE: candidate list open */
#define CHATSTATE_ALT_LIST 2u            /* CHAT_STATE: the second list (CHAT_ALT_LIST) is in use */
#define CHATSTATE_EMPTY 0x20u            /* CHAT_STATE: the list was empty */
#define CHATIN_ASCII_ONLY 0x10u          /* CHAT_INPUT_FLAGS: ASCII characters only */
#define CHATIN_CAPS_ONLY 0x80u           /* CHAT_INPUT_FLAGS: capital letters only */
#define CHATIN_ALNUM 0x100u              /* CHAT_INPUT_FLAGS: letters and digits only */
#define CHATIN_DIGITS 0x200u             /* CHAT_INPUT_FLAGS: digits only */
#define ANGLE_QUARTER 0x4000u            /* 90 degrees in the game's 16-bit angle units */
#define ANGLE_HALF 0x8000u               /* 180 degrees */
#define ANGLE_EIGHTH 0x2000              /* 45 degrees */
#define FADE_IN_FRAMES 6                 /* a balloon record's age below this fades the alpha in */
#define BALLOON_ICON_MASKS G_BALLOON_ICON_MASKS   /* u16[4]: BALLOON_FLAGS78 mask of each status icon */
#define BALLOON_ICON_RECTS G_BALLOON_ICON_RECTS   /* {f32 u, f32 v}[4] texture offsets of the status icons (40,0) (40,22) (40,44) (40,66) */
#define BALLOON_ANGLE_SCALE G_BALLOON_ANGLE_SCALE  /* f64: radians to Ninja angle units */
#define BALLOON_VTABLE_ADDR G_BALLOON_VTABLE_ADDR  /* TChatBalloon vtable */
#define COLOR_BLACK_OPAQUE 0xFF000000u   /* ARGB: the outline colour */
#define LOBBY_MOTION_POOL_SIZE 0x1C0000u /* bytes of the lobby player motion pool */
/* constants of the game's r2 constant pool (offset from r2): value in the comment */
#define POOL_1             (-0x6070) /* f32 1.0 */
#define POOL_0_1           (-0x6064) /* f32 0.1: fade step per frame */
#define POOL_20            (-0x605c) /* f32 20.0 */
#define POOL_1000          (-0x6050) /* f32 1000.0 */
#define POOL_0_5           (-0x604c) /* f32 0.5 */
#define POOL_19            (-0x6048) /* f32 19.0 */
#define POOL_14            (-0x6040) /* f32 14.0 */
#define POOL_10            (-0x603c) /* f32 10.0 */
#define POOL_3             (-0x6030) /* f32 3.0 */
#define POOL_0             (-0x6028) /* f32 0.0 */
#define POOL_40            (-0x6014) /* f32 40.0 */
#define POOL_M1            (-0x600c) /* f32 -1.0 */
#define POOL_1000000       (-0x6004) /* f32 1000000.0 */
#define POOL_10000         (-0x6000) /* f32 10000.0 */
#define POOL_ONE_SIXTH     (-0x5ffc) /* f32 0.16667: alpha step of the 6-frame fade-in */
#define POOL_16            (-0x5ff8) /* f32 16.0 */
#define POOL_12            (-0x5ff4) /* f32 12.0 */
#define POOL_11            (-0x5ff0) /* f32 11.0 */
#define POOL_0_0598        (-0x5fec) /* f32 0.0598 */
#define POOL_22            (-0x5fe8) /* f32 22.0 */
#define POOL_1_256         (-0x5fd0) /* f32 0.0039 = 1/256: pixel to texture coordinate */
#define POOL_0_5664        (-0x5fc8) /* f32 0.5664 */
#define POOL_0_9258        (-0x5fc4) /* f32 0.9258 */
#define POOL_0_6289        (-0x5fc0) /* f32 0.6289 */
#define POOL_0_6914        (-0x5fbc) /* f32 0.6914 */
#define POOL_0_7539        (-0x5fb8) /* f32 0.7539 */
#define POOL_6             (-0x5fb4) /* f32 6.0 */
#define POOL_0_07475       (-0x5fb0) /* f32 0.07475 */
#define POOL_100000        (-0x5fac) /* f32 100000.0 */
#define POOL_0_04485       (-0x5fa8) /* f32 0.04485: depth bias */
#define POOL_32            (-0x5fa4) /* f32 32.0 */
#define POOL_64            (-0x5fa0) /* f32 64.0 */
#define POOL_0_342         (-0x5f9c) /* f32 0.342 */
#define POOL_0_3828        (-0x5f98) /* f32 0.3828 */
#define POOL_194           (-0x5f94) /* f32 194.0 */
#define POOL_0_5078        (-0x5f90) /* f32 0.5078 */
#define POOL_96            (-0x5f8c) /* f32 96.0 */
#define POOL_0_125         (-0x5f88) /* f32 0.125 */
#define POOL_2_5           (-0x5f84) /* f32 2.5 */
#define POOL_0_0299        (-0x5f80) /* f32 0.0299 */
#define POOL_0_01495       (-0x5f7c) /* f32 0.01495 */

/* ---- callees ---- */
static const u32 K_Nj_Cos              = PSO3_Nj_Cos_8038479C;
static const u32 K_Nj_Sin              = PSO3_Nj_Sin_80384780;
static const u32 K_Nj_Begin2D          = PSO3_Nj_Begin2D_8038D610;
static const u32 K_Nj_End2D            = PSO3_Nj_End2D_8038D650;
static const u32 K_Nj_Draw2DSprite     = PSO3_Nj_DrawSpriteQuad_8038D670;
static const u32 K_Nj_SetColour2D      = PSO3_Nj_SetSpriteTexAndColor_8038D904;
static const u32 K_Nj_DrawFrameQuad    = 0x8038D7B0u;
static const u32 K_Nj_SetTexture       = PSO3_Nj_SetTexList_80388E20;
static const u32 K_Gfx_DrawPolys       = PSO3_Gfx_DrawColoredStrip2D_800FC024;
static const u32 K_Balloon_DrawFrameChatLog = PSO3_TWindowChatLog_DrawFrame;
static const u32 K_Balloon_DrawFrame   = PSO3_TChatBalloon_DrawFrame;
static const u32 K_Balloon_DrawTail    = PSO3_TChatBalloon_DrawTail;
static const u32 K_Balloon_DrawNameTag = PSO3_TChatBalloon_DrawNameTag;
static const u32 K_Balloon_DrawIcons   = PSO3_TChatBalloon_DrawStatusIcons;
static const u32 K_Balloon_SetFlags    = PSO3_TWindowChatLog_SetFlags;

/* =====================================================================================
 * 0x8015B120  PSO3_TChatBalloon_EllipseEdgePoint  (82 instructions)
 * this = r3, angle (a Ninja angle, 65536 per turn) = r4, out = r5 (two floats).
 * Finds the point of an ellipse (half sizes this+0x3c / this+0x40, scaled by r2-0x604c and offset by
 * r2-0x6040 / r2-0x603c) in the direction of `angle`: the first estimate is (a cos, b sin); then,
 * depending on which octant the angle is in, a correction term of ratio tan/cotan is added.
 * ===================================================================================== */
void port_TChatBalloon_EllipseEdgePoint(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], ang = ctx->gpr[4], out = ctx->gpr[5];
    float f4 = C(ctx, POOL_0_5), f3 = G(ctx, self + BALLOON_SIZE_W), f2 = C(ctx, POOL_14), f1 = G(ctx, self + BALLOON_SIZE_H);
    float f0 = C(ctx, POOL_10);
    f2 = fmaf(f4, f3, f2);
    f0 = fmaf(f4, f1, f0);
    const float f30 = f4 * f2, f29 = f4 * f0;
    float f28, f31;

    /* first estimate: (a cos, b sin) */
    guest_call(ctx, K_Nj_Cos, ang);
    f1 = rf(ctx, 1);
    wf(ctx, out, f30 * f1);
    guest_call(ctx, K_Nj_Sin, ang);
    f1 = rf(ctx, 1);
    wf(ctx, out + 4, f29 * f1);

    /* pick the octant: the correction is tan or cotan of the angle */
    const u32 r3 = ang + ANGLE_EIGHTH;
    if (r3 & ANGLE_QUARTER) {
        guest_call(ctx, K_Nj_Cos, ang - ANGLE_QUARTER);
        f31 = rf(ctx, 1);
        guest_call(ctx, K_Nj_Sin, ang - ANGLE_QUARTER);
        f1 = rf(ctx, 1);
        f28 = f1 / f31;
        const u32 r0 = ang & ANGLE_HALF;
        if (r0 == 0) f28 = -f28;
        f1 = r0 ? C(ctx, POOL_M1) : C(ctx, POOL_1);
    } else {
        const u32 r31 = r3 & ANGLE_HALF;
        f28 = r31 ? C(ctx, POOL_M1) : C(ctx, POOL_1);
        guest_call(ctx, K_Nj_Cos, ang);
        f31 = rf(ctx, 1);
        guest_call(ctx, K_Nj_Sin, ang);
        f1 = rf(ctx, 1) / f31;
        if (r31 != 0) f1 = -f1;
    }
    /* add the correction term to both coordinates */
    f0 = G(ctx, out);
    wf(ctx, out, fmaf(f30, f28, f0));
    f0 = G(ctx, out + 4);
    wf(ctx, out + 4, fmaf(f29, f1, f0));
}

/* =====================================================================================
 * 0x8015B2DC  PSO3_TChatBalloon_ClampToScreen  (58 instructions)
 * this = r3, point (2 floats) = r4, f1 = scale. Pushes the point inside the screen rectangle given by
 * four screen-edge getters (they take this+0x20, the window's screen id): left = edge + r2-0x605c,
 * right = edge - r2-0x605c - this[0x4c] * scale, top = edge + r2-0x6014, bottom = edge - r2-0x6014 -
 * this[0x50] * scale. Returns 1 in r3 if the point was moved.
 * ===================================================================================== */
void port_TChatBalloon_ClampToScreen(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], pt = ctx->gpr[4];
    const float scale = rf(ctx, 1);
    u32 moved = 0;
    float f1, f0, lim;

    /* left edge */
    guest_call(ctx, PSO3_ChatLog_GetBlock_ThunkB, (u32)g_s16(ctx, self + BALLOON_SLOT));
    f1 = rf(ctx, 1);
    lim = C(ctx, POOL_20) + f1;
    f0 = G(ctx, pt);
    if (f0 < lim) { wf(ctx, pt, lim); moved = 1; }

    /* right edge (minus the balloon width) */
    guest_call(ctx, PSO3_ChatLog_GetBlock_ThunkD, (u32)g_s16(ctx, self + BALLOON_SLOT));
    f1 = rf(ctx, 1);
    f1 = f1 - C(ctx, POOL_20);
    f1 = fmaf(-G(ctx, self + BALLOON_EASED_W), scale, f1);            /* fnmsubs */
    f0 = G(ctx, pt);
    if (f0 > f1) { wf(ctx, pt, f1); moved = 1; }

    /* top edge */
    guest_call(ctx, PSO3_ChatLog_GetBlock_ThunkC, (u32)g_s16(ctx, self + BALLOON_SLOT));
    f1 = rf(ctx, 1);
    lim = C(ctx, POOL_40) + f1;
    f0 = G(ctx, pt + 4);
    if (f0 < lim) { wf(ctx, pt + 4, lim); moved = 1; }

    /* bottom edge (minus the balloon height) */
    guest_call(ctx, PSO3_ChatLog_GetBlock_ThunkE, (u32)g_s16(ctx, self + BALLOON_SLOT));
    f1 = rf(ctx, 1);
    f1 = f1 - C(ctx, POOL_40);
    f1 = fmaf(-G(ctx, self + BALLOON_EASED_H), scale, f1);
    f0 = G(ctx, pt + 4);
    if (f0 > f1) { wf(ctx, pt + 4, f1); moved = 1; }

    ctx->gpr[3] = moved;
}

/* =====================================================================================
 * 0x8015B660  PSO3_TWindowChatLog_SetFlags  (110 instructions)
 * this = r3, flags = r4. Resets the window's fade (this+0x5c = r2-0x6028), re-inserts it at priority
 * r2-0x6000, and rebuilds the u16 state flags at this+0x78 from the request flags:
 *   req 0x02 -> 0x08, req 0x20 -> 0x02 (+ two helper calls, this[0x76] = 4), req 0x100/0x200/0x400/
 *   0x800 -> 0x80/0x100/0x200/0x400. When one of the four 0x780 flags is set and every player slot
 *   0..3 whose bit (0x80 << slot) is not set reports a connected player (0x802EA3A4 != 0), the 0x780
 *   flags are cleared again. Finally the bit (0x80 << this[0x7c]) is cleared.
 * ===================================================================================== */
void port_TWindowChatLog_SetFlags(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], req = ctx->gpr[4];

    /* reset the fade and re-insert the window with the new priority */
    wf(ctx, self + BALLOON_FADE, C(ctx, POOL_0));
    setf(ctx, 1, C(ctx, POOL_10000));
    guest_call(ctx, PSO3_TWindowBase_SetPriorityAndReinsert, self, req);
    if (guest_call(ctx, PSO3_Object_CheckBit0Of30Clear, self) != 0)
        g_w32(ctx, self + BALLOON_FLAGS, g_u32(ctx, self + BALLOON_FLAGS) | 1u);

    /* rebuild the state flags from the request flags */
    u32 h = g_u16(ctx, self + BALLOON_FLAGS78) & 0xFFFFFFAFu;
    g_w16(ctx, self + BALLOON_FLAGS78, h);
    if (req & 2u) {
        g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) | 8u);
    } else {
        g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) & ~8u);
    }
    if (req & 0x20u) {
        g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) | 2u);
        guest_call(ctx, PSO3_TChatBalloon_SetAnchored, self);
        guest_call(ctx, PSO3_TChatBalloon_SetFlag30_200, self);
        g_w8(ctx, self + BALLOON_ANCHOR_SLOT, 4);
    } else {
        g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) & ~2u);
    }
    h = g_u16(ctx, self + BALLOON_FLAGS78);
    g_w16(ctx, self + BALLOON_FLAGS78, h & ~BALLOON_ICON_MASK);
    if (req & 0x100u) g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) | 0x80u);
    if (req & 0x200u) g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) | 0x100u);
    if (req & 0x400u) g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) | 0x200u);
    if (req & 0x800u) g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) | 0x400u);

    h = g_u16(ctx, self + BALLOON_FLAGS78);
    if ((h & 0x80u) || (h & 0x100u) || (h & 0x200u) || (h & 0x400u)) {
        u32 all = 1;
        for (u32 i = 0; i < 4; i++) {
            if ((g_u16(ctx, self + BALLOON_FLAGS78) & (1u << (i + 7))) == 0) {
                if (guest_call(ctx, PSO3_PlayerBattleCtx_GetIfNotInBattle, i) != 0) all = 0;
            }
        }
        if (all != 0)
            g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) & ~BALLOON_ICON_MASK);
    }
    {
        const u32 sh = (g_u16(ctx, self + BALLOON_SPEAKER_ID) + 7u) & 0x3Fu;       /* slw: shifts of 32 and more give 0 */
        const u32 bit = sh >= 32 ? 0u : (1u << sh);
        g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) & ~bit);
    }
}

/* =====================================================================================
 * 0x8015B3C4  PSO3_TWindowChatLog_SetFlagsAndFree  (56 instructions)
 * this = r3, ptr = r4 (a record whose first word holds a sound id in bits 5..8), flags = r5.
 * Applies SetFlags(this, flags); on the first call (this[0x75] != 1) sets it and runs the two helpers on
 * the sub-object this+0x24; when the state byte this[0x74] is neither 0 nor 4 (or, first time, nonzero)
 * it becomes 5, the fade resets if the screen's value is above r2-0x6028, then the record is handed to the
 * sub-object, a sound plays and the countdown this[0x7a] = 0x5A.
 * ===================================================================================== */
void port_TWindowChatLog_SetFlagsAndFree(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4], flags = ctx->gpr[5];
    u32 changed = 0;

    /* apply the flags; the first call also rebuilds the parts */
    guest_call(ctx, K_Balloon_SetFlags, self, flags);
    if (g_u8(ctx, self + BALLOON_INIT_DONE) != 1) {
        g_w8(ctx, self + BALLOON_INIT_DONE, 1);
        guest_call(ctx, PSO3_WEntryArray_Free, self + BALLOON_PARTS);
        guest_call(ctx, PSO3_WinEntries_BuildFromDescViaThunk, self + BALLOON_PARTS, (u32)g_s16(ctx, self + BALLOON_SLOT));
        if (g_u8(ctx, self + BALLOON_STATE) != 0) changed = 1;
    } else {
        const u32 st = g_u8(ctx, self + BALLOON_STATE);
        if (st != 0 && st != 4) changed = 1;
    }
    /* restart the show animation */
    if (changed != 0) {
        g_w8(ctx, self + BALLOON_STATE, BST_HIDE_INIT);
        guest_call(ctx, PSO3_TWindowFukidasi_ClearFlag78_4, self);
        guest_call(ctx, PSO3_Video_GetAspectScale, (u32)g_s16(ctx, self + BALLOON_SLOT));
        const float f1 = rf(ctx, 1);
        if (f1 > C(ctx, POOL_0))
            g_w32(ctx, self + BALLOON_TIMER, 0);
    }
    /* hand the record to the parts, play the sound, start the display countdown */
    guest_call(ctx, PSO3_TWindowPart_SetRectAndFlag, self + BALLOON_PARTS, rec);
    guest_call(ctx, PSO3_SE_Play_Thunk3, (g_u32(ctx, rec) >> 5) & 0xFu);
    g_w16(ctx, self + BALLOON_COUNTDOWN, 0x5A);
}

/* =====================================================================================
 * 0x8015B900  PSO3_TChatBalloon_DrawStatusIcons  (163 instructions)
 * this = r3, balloon record = r4 (position floats at +0 / +4, scale at +0x38, age at +0x30).
 * Draws up to four small status icons (flags 0x80..0x400 of this[0x78], table of u16 masks at
 * 0x803F2D50 and (x, y) float pairs at 0x803F2D58) below the balloon. Does nothing without
 * the sprite (this[0x80]), with a negative age, or without any of the four flags. The alpha is
 * min(age, 6) * 255 * r2-0x5ffc as an int when the age is below 6, else 255. Frame 0x90, the sprite
 * rectangle is built at sp+8. Draws.
 * ===================================================================================== */
void port_TChatBalloon_DrawStatusIcons(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x90);

    if (g_u32(ctx, self + BALLOON_SPRITE) == 0 || (s32)g_u32(ctx, rec + BREC_AGE) < 0 || (g_u16(ctx, self + BALLOON_FLAGS78) & BALLOON_ICON_MASK) == 0) {
        port_frame_leave(ctx, 0x90);
        return;
    }
    /* width of the name text, at least 20 */
    const u32 r3 = guest_call(ctx, PSO3_FontSmall_MeasureTextWidth_Thunk, g_u32(ctx, self + BALLOON_SPRITE));
    float f0 = C(ctx, POOL_20);
    float f7 = (float)r3;
    if (f7 < f0) f7 = f0;

    /* alpha: fades in over the first FADE_IN_FRAMES frames of the balloon */
    u32 alpha;
    const s32 age = (s32)g_u32(ctx, rec + BREC_AGE);
    if (age < FADE_IN_FRAMES) {
        float t = (float)(s32)((u32)age * 0xFFu);
        t = C(ctx, POOL_ONE_SIXTH) * t;
        alpha = fctiwz((double)t);
    } else {
        alpha = 0xFF;
    }

    float f1 = C(ctx, POOL_0_0598);
    f0 = G(ctx, rec + BREC_SCALE);
    float f2 = C(ctx, POOL_M1);
    f0 = f1 + f0;
    float f4 = G(ctx, rec);
    float f3 = C(ctx, POOL_11);
    const float f5 = C(ctx, POOL_12);
    const float f29 = f2 / f0;
    const float f6 = C(ctx, POOL_16);
    f2 = C(ctx, POOL_19);
    f1 = G(ctx, rec + 4);
    f0 = C(ctx, POOL_10);
    f3 = f4 - f3;
    const float f30 = f1 - f0;
    f0 = f3 + f7;
    f0 = f5 + f0;
    f0 = f6 + f0;
    float f31 = f0 - f2;

    /* draw the first sprite (the icon backing) */
    guest_call(ctx, K_Nj_Begin2D, 1);
    guest_call(ctx, K_Nj_SetTexture, g_u32(ctx, G_GAME_WINICON_TEXLIST));
    guest_call(ctx, K_Nj_SetColour2D, 0, ((alpha & 0xFFu) << 24) | 0x00FFFFFFu);

    f1 = C(ctx, POOL_1);
    f0 = C(ctx, POOL_22);
    float g6 = f30 - f1;
    f3 = C(ctx, -0x5fe4);
    float g5 = f0 + f31;
    f2 = C(ctx, -0x5fe0);
    f1 = C(ctx, -0x5fdc);
    f4 = f0 + g6;
    f0 = C(ctx, -0x5fd8);
    wf(ctx, sp + 8, f31);
    wf(ctx, sp + 0xc, g6);
    wf(ctx, sp + 0x10, g5);
    wf(ctx, sp + 0x14, f4);
    wf(ctx, sp + 0x18, f3);
    wf(ctx, sp + 0x1c, f2);
    wf(ctx, sp + 0x20, f1);
    wf(ctx, sp + 0x24, f0);
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, rec, sp + 8);
    setf(ctx, 1, f29);
    guest_call(ctx, K_Nj_Draw2DSprite, sp + 8);

    f0 = C(ctx, POOL_22);
    f31 = f31 + f0;
    /* one sprite per set status flag */
    for (u32 i = 0; i < 4; i++) {
        if (g_u16(ctx, self + BALLOON_FLAGS78) & g_u16(ctx, BALLOON_ICON_MASKS + 2 * i)) {
            const u32 ent = BALLOON_ICON_RECTS + 8 * i;
            f0 = C(ctx, POOL_19);
            const float c7 = C(ctx, -0x5fd4);
            const float h6 = f31;
            f3 = G(ctx, ent);
            const float h5 = f0 + f30;
            f2 = G(ctx, ent + 4);
            f1 = c7 + f3;
            f4 = C(ctx, POOL_1_256);
            f0 = f0 + f2;
            const float k6 = c7 + h6;
            wf(ctx, sp + 8, f31);
            f3 = f3 * f4;
            f2 = f2 * f4;
            wf(ctx, sp + 0xc, f30);
            f1 = f1 * f4;
            f0 = f0 * f4;
            wf(ctx, sp + 0x14, h5);
            wf(ctx, sp + 0x10, k6);
            wf(ctx, sp + 0x18, f3);
            wf(ctx, sp + 0x1c, f2);
            wf(ctx, sp + 0x20, f1);
            wf(ctx, sp + 0x24, f0);
            guest_call(ctx, PSO3_Window_ScaleRect_801585A0, rec, sp + 8);
            setf(ctx, 1, f29);
            guest_call(ctx, K_Nj_Draw2DSprite, sp + 8);
            f31 = f31 + C(ctx, -0x5fcc);
        }
    }
    guest_call(ctx, K_Nj_End2D);
    port_frame_leave(ctx, 0x90);
}

/* =====================================================================================
 * 0x8015BB8C  PSO3_TChatBalloon_DrawNameTag  (200 instructions)
 * this = r3, balloon record = r4, colour (low 24 bits) = r5. Draws the name tag under the balloon:
 * three sprite pieces (left cap, stretched middle, right cap) whose width comes from the text width
 * (this[0x80] sprite size via 0x800524B4, f30), then a text line through 0x801599CC / 0x80159440.
 * Alpha as in DrawStatusIcons (age < 6 fades in). Frame 0x80, rectangles at sp+8 (position) and sp+0x10.
 * Draws.
 * ===================================================================================== */
void port_TChatBalloon_DrawNameTag(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], rec = ctx->gpr[4], col = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x80);

    if (g_u32(ctx, self + BALLOON_SPRITE) == 0 || (s32)g_u32(ctx, rec + BREC_AGE) < 0) {
        port_frame_leave(ctx, 0x80);
        return;
    }
    /* text width of the name */
    const u32 r3 = guest_call(ctx, PSO3_FontSmall_MeasureTextWidth_Thunk, g_u32(ctx, self + BALLOON_SPRITE));
    const float f30 = (float)r3;
    const s32 age = (s32)g_u32(ctx, rec + BREC_AGE);
    u32 r0;
    if (age < FADE_IN_FRAMES) {
        float t = (float)(s32)((u32)age * 0xFFu);
        t = C(ctx, POOL_ONE_SIXTH) * t;
        r0 = fctiwz((double)t);
    } else {
        r0 = 0xFF;
    }
    float f2 = G(ctx, rec);
    const u32 r31 = (r0 & 0xFFu) << 24;
    float f1 = C(ctx, POOL_11);
    float f0 = C(ctx, POOL_10);
    const u32 r30 = r31 | (col & 0x00FFFFFFu);
    float f3 = f2 - f1;
    f1 = C(ctx, POOL_0_0598);
    f2 = C(ctx, POOL_M1);
    wf(ctx, sp + 8, f3);
    f3 = G(ctx, rec + 4);
    f0 = f3 - f0;
    wf(ctx, sp + 0xc, f0);
    f0 = G(ctx, rec + BREC_SCALE);
    f0 = f1 + f0;
    const float f31 = f2 / f0;

    /* left cap */
    guest_call(ctx, K_Nj_Begin2D, 1);
    guest_call(ctx, PSO3_Nj_SetTexListViaThunk2);
    guest_call(ctx, K_Nj_SetColour2D, 0, r30);

    float f7 = G(ctx, sp + 8);
    float f6 = G(ctx, sp + 0xc);
    f1 = C(ctx, POOL_16);
    f0 = C(ctx, POOL_19);
    float f5 = f1 + f7;
    f3 = C(ctx, POOL_0_5664);
    float f4 = f0 + f6;
    f2 = C(ctx, POOL_0_9258);
    f1 = C(ctx, POOL_0_6289);
    f0 = C(ctx, POOL_1);
    wf(ctx, sp + 0x10, f7);
    wf(ctx, sp + 0x14, f6);
    wf(ctx, sp + 0x18, f5);
    wf(ctx, sp + 0x1c, f4);
    wf(ctx, sp + 0x20, f3);
    wf(ctx, sp + 0x24, f2);
    wf(ctx, sp + 0x28, f1);
    wf(ctx, sp + 0x2c, f0);
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, rec, sp + 0x10);
    setf(ctx, 1, f31);
    guest_call(ctx, K_Nj_Draw2DSprite, sp + 0x10);

    /* stretched middle piece */
    f2 = C(ctx, POOL_20);
    if (f30 < f2) {
        f1 = G(ctx, sp + 8);
        f0 = C(ctx, POOL_16);
        f1 = f2 + f1;
        f2 = C(ctx, POOL_12);
        f0 = f1 - f0;
        f7 = f2 + f0;
    } else {
        f1 = G(ctx, sp + 8);
        f0 = C(ctx, POOL_16);
        f1 = f1 + f30;
        f2 = C(ctx, POOL_12);
        f0 = f1 - f0;
        f7 = f2 + f0;
    }
    f1 = f7;
    f6 = G(ctx, sp + 0xc);
    f2 = C(ctx, POOL_16);
    f0 = C(ctx, POOL_19);
    f5 = f2 + f1;
    f3 = C(ctx, POOL_0_6914);
    f4 = f0 + f6;
    f2 = C(ctx, POOL_0_9258);
    f1 = C(ctx, POOL_0_7539);
    f0 = C(ctx, POOL_1);
    wf(ctx, sp + 0x10, f7);
    wf(ctx, sp + 0x14, f6);
    wf(ctx, sp + 0x18, f5);
    wf(ctx, sp + 0x1c, f4);
    wf(ctx, sp + 0x20, f3);
    wf(ctx, sp + 0x24, f2);
    wf(ctx, sp + 0x28, f1);
    wf(ctx, sp + 0x2c, f0);
    guest_call(ctx, PSO3_Window_ScaleRect_801585A0, rec, sp + 0x10);
    setf(ctx, 1, f31);
    guest_call(ctx, K_Nj_Draw2DSprite, sp + 0x10);

    /* right cap (only when the text is wider than 20) */
    f0 = C(ctx, POOL_20);
    if (f30 > f0) {
        f3 = G(ctx, sp + 8);
        f2 = C(ctx, POOL_16);
        f1 = f3 + f30;
        f6 = G(ctx, sp + 0xc);
        f0 = C(ctx, POOL_19);
        f7 = f2 + f3;
        f3 = C(ctx, POOL_0_6289);
        f1 = f1 - f2;
        f5 = C(ctx, POOL_12);
        f4 = f0 + f6;
        f2 = C(ctx, POOL_0_9258);
        f5 = f5 + f1;
        f1 = C(ctx, POOL_0_6914);
        f0 = C(ctx, POOL_1);
        wf(ctx, sp + 0x10, f7);
        wf(ctx, sp + 0x14, f6);
        wf(ctx, sp + 0x18, f5);
        wf(ctx, sp + 0x1c, f4);
        wf(ctx, sp + 0x20, f3);
        wf(ctx, sp + 0x24, f2);
        wf(ctx, sp + 0x28, f1);
        wf(ctx, sp + 0x2c, f0);
        guest_call(ctx, PSO3_Window_ScaleRect_801585A0, rec, sp + 0x10);
        setf(ctx, 1, f31);
        guest_call(ctx, K_Nj_Draw2DSprite, sp + 0x10);
    }
    guest_call(ctx, K_Nj_End2D);

    /* the name text itself */
    f2 = G(ctx, sp + 8);
    f1 = C(ctx, POOL_6);
    f0 = C(ctx, POOL_20);
    f2 = f2 + f1;
    wf(ctx, sp + 8, f2);
    if (f30 < f0) {
        f0 = f0 - f30;
        f1 = C(ctx, POOL_0_5);
        f0 = fmaf(f1, f0, f2);
        wf(ctx, sp + 8, f0);
    }
    f2 = G(ctx, sp + 0xc);
    f0 = C(ctx, POOL_3);
    f1 = C(ctx, POOL_0_07475);
    f0 = f2 + f0;
    f3 = C(ctx, POOL_M1);
    f2 = C(ctx, POOL_100000);
    wf(ctx, sp + 0xc, f0);
    f0 = G(ctx, rec + BREC_SCALE);
    f0 = f1 + f0;
    f1 = f3 / f0;
    setf(ctx, 1, f1);
    setf(ctx, 2, f2);
    guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, rec, 0, 1);
    setf(ctx, 1, C(ctx, POOL_1000000));
    guest_call(ctx, PSO3_Font_DrawClippedGlyphSprite_80159440, sp + 8, g_u32(ctx, self + BALLOON_SPRITE), r31);
    port_frame_leave(ctx, 0x80);
}

/* =====================================================================================
 * 0x8015BEAC  PSO3_TChatBalloon_DrawTail  (121 instructions)
 * this = r3, (r4 unused), colour = r5, offset (2 floats) = r6, f1 = depth. If the balloon has a tail
 * (0x8015C090), takes the anchor from 0x8015AB40 (a point at sp+8, a second at sp+0x2c), the direction
 * from the anchor to the balloon centre (this+0x90 / +0x94) as an angle (0x8001594C(dy, dx) times the
 * double at 0x803F2DD0, to an int), the tail length from 0x803906A8, and draws a triangle: 3 vertices
 * at sp+0x38.. (the tip at anchor + length * (cos, sin), the base corners at +-0x4000 from the angle,
 * this[0x88] away from the centre). The polygon record is built at sp+0x1c. Frame 0xB0. Draws.
 * ===================================================================================== */
void port_TChatBalloon_DrawTail(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], col = ctx->gpr[5], off = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0xB0);

    if (guest_call(ctx, PSO3_Object_Get78Bit4, self) == 0) {
        port_frame_leave(ctx, 0xB0);
        return;
    }
    /* anchor of the speaker on screen, angle from there to the balloon centre */
    guest_call(ctx, PSO3_TChatBalloon_GetSpeakerScreenPos, self, sp + 0x2c, sp + 8);
    const float f31 = G(ctx, self + BALLOON_SMOOTH_X);
    float f0 = G(ctx, sp + 8);
    const float f30 = G(ctx, self + BALLOON_SMOOTH_Y);
    float f1 = G(ctx, sp + 0xc);
    const float f2 = f31 - f0;
    f1 = f30 - f1;
    setf(ctx, 1, f1);
    setf(ctx, 2, f2);
    guest_call(ctx, PSO3_atan2f_8001594C);
    const double dd = g_f64(ctx, BALLOON_ANGLE_SCALE);
    const double prod = dd * ctx->fpr[1];                      /* fmul (double) */
    const u32 ang = fctiwz(prod);
    guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, g_u32(ctx, G_GAME_CAMERA_OBJ) + 0x178u, sp + 0x2c);
    const float f28 = C(ctx, POOL_1000) / rf(ctx, 1);
    guest_call(ctx, K_Nj_Cos, ang);
    f1 = rf(ctx, 1);
    f0 = G(ctx, sp + 8);
    const float f29 = fmaf(f28, f1, f0);
    guest_call(ctx, K_Nj_Sin, ang);
    f1 = rf(ctx, 1);
    f0 = G(ctx, sp + 0xc);
    /* build the 3-vertex polygon: tip, then the two base corners */
    const u32 rc = (col << 8) | (col >> 24);
    f0 = fmaf(f28, f1, f0);
    g_w32(ctx, sp + 0x24, 0);
    g_w32(ctx, sp + 0x1c, sp + 0x38);
    g_w32(ctx, sp + 0x20, sp + 0x10);
    g_w32(ctx, sp + 0x28, 3);
    g_w32(ctx, sp + 0x10, rc);
    g_w32(ctx, sp + 0x14, rc);
    g_w32(ctx, sp + 0x18, rc);
    wf(ctx, sp + 0x38, f29);
    wf(ctx, sp + 0x3c, f0);

    guest_call(ctx, K_Nj_Cos, ang + ANGLE_QUARTER);
    f1 = rf(ctx, 1);
    f0 = C(ctx, POOL_12);
    float f2b = G(ctx, self + BALLOON_SCALE);
    f1 = f0 * f1;
    f0 = G(ctx, off);
    f1 = fmaf(f2b, f1, f31);
    f0 = f0 + f1;
    wf(ctx, sp + 0x40, f0);

    guest_call(ctx, K_Nj_Sin, ang + ANGLE_QUARTER);
    f1 = rf(ctx, 1);
    f0 = C(ctx, POOL_12);
    f2b = G(ctx, self + BALLOON_SCALE);
    f1 = f0 * f1;
    f0 = G(ctx, off + 4);
    f1 = fmaf(f2b, f1, f30);
    f0 = f0 + f1;
    wf(ctx, sp + 0x44, f0);

    guest_call(ctx, K_Nj_Cos, ang - ANGLE_QUARTER);
    f1 = rf(ctx, 1);
    f0 = C(ctx, POOL_12);
    f2b = G(ctx, self + BALLOON_SCALE);
    f1 = f0 * f1;
    f0 = G(ctx, off);
    f1 = fmaf(f2b, f1, f31);
    f0 = f0 + f1;
    wf(ctx, sp + 0x48, f0);

    guest_call(ctx, K_Nj_Sin, ang - ANGLE_QUARTER);
    f0 = C(ctx, POOL_12);
    f2b = G(ctx, self + BALLOON_SCALE);
    const float f3 = f0 * rf(ctx, 1);
    f0 = G(ctx, off + 4);
    f1 = C(ctx, POOL_0_04485);
    const float f2c = fmaf(f2b, f3, f30);
    f0 = f0 + f2c;
    wf(ctx, sp + 0x4c, f0);
    f0 = G(ctx, self + BALLOON_DEPTH);
    f1 = f1 + f0;
    setf(ctx, 1, f1);
    /* draw the tail */
    guest_call(ctx, K_Gfx_DrawPolys, sp + 0x1c, 3, 2);
    port_frame_leave(ctx, 0xB0);
}

/* TWindowChatLog fields (named in readability round 3). */
enum {
    FRAMEQUAD_EDGE1_X = 0xC,   /* f32 first edge x (quad width) */
    FRAMEQUAD_EDGE2_X = 0x14,   /* f32 second edge x (quad height shear) */
    FRAMEQUAD_U = 0x20,   /* f32 texture u of the first corner */
    FRAMEQUAD_U_EDGE1 = 0x28,   /* f32 u extent along the first edge */
};

/* =====================================================================================
 * 0x8015C09C  PSO3_TWindowChatLog_DrawFrame  (99 instructions)
 * this = r3, rect buffer = r4 (written: floats at +0, +0xC, +0x14, +0x20, +0x28), style record = r5
 * (+0x20 / +0x28 floats), f1 = x, f2 = y, f3 = width, f4 = height. Draws the window frame in up to three
 * pieces through 0x8038D7B0(buf): the left cap, the middle stretched by the width, and (when the height
 * is not negative) the bottom part. Values are blended toward the style record's anchor (+0x20) by its
 * scale (+0x28). Draws.
 * ===================================================================================== */
void port_TWindowChatLog_DrawFrame(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], buf = ctx->gpr[4], sty = ctx->gpr[5];
    const float a1 = rf(ctx, 1), a2 = rf(ctx, 2), a4 = rf(ctx, 4);
    const float f29 = rf(ctx, 3);
    float f0 = C(ctx, POOL_64);
    float f30;
    if (f29 < f0) {
        f0 = C(ctx, POOL_0_5);
        f30 = f0 * f29;
    } else {
        f30 = C(ctx, POOL_32);
    }
    /* left cap rectangle */
    const float f5 = G(ctx, self + BALLOON_POS_X);
    float f3 = -a4;
    const float f6 = C(ctx, POOL_0_342);
    f0 = C(ctx, POOL_1_256);
    float f4 = fmaf(-f6, a2, f5);                          /* fnmsubs */
    float f2 = C(ctx, POOL_0_3828);
    f3 = f6 * f3;
    f0 = f30 * f0;
    const float f31 = a1 + f4;
    wf(ctx, buf, f31);
    wf(ctx, buf + FRAMEQUAD_EDGE1_X, f30);
    wf(ctx, buf + FRAMEQUAD_EDGE2_X, f3);
    wf(ctx, buf + FRAMEQUAD_U, f2);
    wf(ctx, buf + FRAMEQUAD_U_EDGE1, f0);

    f2 = G(ctx, sty + BSTYLE_ANCHOR_X);
    f0 = G(ctx, buf);
    float f1 = G(ctx, sty + BSTYLE_SCALE_X);
    f0 = f0 - f2;
    f0 = fmaf(f1, f0, f2);
    wf(ctx, buf, f0);
    f1 = G(ctx, buf + FRAMEQUAD_EDGE1_X);
    f0 = G(ctx, sty + BSTYLE_SCALE_X);
    wf(ctx, buf + FRAMEQUAD_EDGE1_X, f1 * f0);
    f1 = G(ctx, buf + FRAMEQUAD_EDGE2_X);
    f0 = G(ctx, sty + BSTYLE_SCALE_X);
    wf(ctx, buf + FRAMEQUAD_EDGE2_X, f1 * f0);
    guest_call(ctx, K_Nj_DrawFrameQuad, buf);

    /* right cap */
    f2 = f31 + f29;
    f1 = C(ctx, POOL_194);
    f0 = C(ctx, POOL_1_256);
    f1 = f1 - f30;
    f2 = f2 - f30;
    f0 = f1 * f0;
    wf(ctx, buf, f2);
    f3 = G(ctx, sty + BSTYLE_ANCHOR_X);
    f1 = G(ctx, buf);
    f2 = G(ctx, sty + BSTYLE_SCALE_X);
    f1 = f1 - f3;
    f1 = fmaf(f2, f1, f3);
    wf(ctx, buf, f1);
    wf(ctx, buf + FRAMEQUAD_U, f0);
    guest_call(ctx, K_Nj_DrawFrameQuad, buf);

    /* bottom part (when tall enough) */
    f0 = C(ctx, POOL_64);
    f1 = G(ctx, sty + BSTYLE_SCALE_X);
    f2 = f29 - f0;
    f0 = C(ctx, POOL_0);
    f4 = f2 * f1;
    if (f4 >= f0) {
        f1 = C(ctx, POOL_32);
        f0 = C(ctx, POOL_0_5078);
        f1 = f1 + f31;
        wf(ctx, buf, f1);
        f3 = G(ctx, sty + BSTYLE_ANCHOR_X);
        f1 = G(ctx, buf);
        f2 = G(ctx, sty + BSTYLE_SCALE_X);
        f1 = f1 - f3;
        f1 = fmaf(f2, f1, f3);
        wf(ctx, buf, f1);
        wf(ctx, buf + FRAMEQUAD_EDGE1_X, f4);
        wf(ctx, buf + FRAMEQUAD_U, f0);
        guest_call(ctx, K_Nj_DrawFrameQuad, buf);
    }
}

/* =====================================================================================
 * 0x8015C228  PSO3_TChatBalloon_DrawFrame  (131 instructions)
 * this = r3, f1 = scale, style record = r4 (+0x24 / +0x2c floats), colour = r5, offset (2 floats) = r6.
 * Draws the balloon outline: sets up the 2D state (begin, texture r13-0x4fd0, colour), then calls
 * ChatLog_DrawFrame for the top strip, the bottom strip and (when the balloon is taller than the
 * limit r2-0x5fa0) the middle strip, each with its own (x, y, width, height) in f1..f4 and the rect
 * buffer at sp+8. Frame 0x90. Draws.
 * ===================================================================================== */
void port_TChatBalloon_DrawFrame(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], sty = ctx->gpr[4], col = ctx->gpr[5], q = ctx->gpr[6];
    const float f29 = rf(ctx, 1);
    const u32 sp = port_frame_enter(ctx, 0x90);

    /* set up the 2D state and the rect buffer */
    float f3 = C(ctx, POOL_0_342);
    float f2 = G(ctx, self + BALLOON_EASED_H);
    float f1 = G(ctx, self + BALLOON_EASED_W);
    const float f31 = fmaf(f3, f2, f1);
    float f0 = C(ctx, POOL_0);
    wf(ctx, sp + 0x18, f0);
    wf(ctx, sp + 0x34, f0);
    wf(ctx, sp + 0x38, f0);
    guest_call(ctx, K_Nj_Begin2D, 1);
    guest_call(ctx, K_Nj_SetTexture, g_u32(ctx, G_GAME_WINICON_TEXLIST));
    guest_call(ctx, K_Nj_SetColour2D, 1, col);

    /* top strip */
    f1 = G(ctx, self + BALLOON_EASED_H);
    f0 = C(ctx, POOL_64);
    float f30;
    if (f1 < f0) {
        f0 = C(ctx, POOL_0_5);
        f30 = f0 * f1;
    } else {
        f30 = C(ctx, POOL_32);
    }
    f2 = C(ctx, POOL_M1);
    f0 = f30;
    f1 = C(ctx, POOL_1_256);
    f3 = f31;
    float f4 = f2 / f29;
    f2 = C(ctx, POOL_0);
    wf(ctx, sp + 0x10, f4);
    f1 = f30 * f1;
    float f6 = G(ctx, self + BALLOON_POS_Y);
    f4 = f30;
    float f5 = G(ctx, q + 4);
    f6 = f6 + f5;
    wf(ctx, sp + 0x20, f30);
    wf(ctx, sp + 0x2c, f2);
    wf(ctx, sp + 0xc, f6);
    wf(ctx, sp + 0x3c, f1);
    float f7 = G(ctx, sty + BSTYLE_ANCHOR_Y);
    f5 = G(ctx, sty + BSTYLE_SCALE_Y);
    f1 = f6 - f7;
    f0 = f0 * f5;
    f1 = fmaf(f5, f1, f7);
    wf(ctx, sp + 0x20, f0);
    wf(ctx, sp + 0xc, f1);
    setf(ctx, 1, G(ctx, q));
    setf(ctx, 2, f2);
    setf(ctx, 3, f3);
    setf(ctx, 4, f4);
    guest_call(ctx, K_Balloon_DrawFrameChatLog, self, sp + 8, sty);

    /* bottom strip */
    f1 = G(ctx, self + BALLOON_POS_Y);
    f3 = f31;
    f0 = G(ctx, q + 4);
    f4 = f30;
    f6 = G(ctx, self + BALLOON_EASED_H);
    f5 = f1 + f0;
    f1 = C(ctx, POOL_96);
    f2 = f6 - f30;
    f0 = C(ctx, POOL_1_256);
    f5 = f6 + f5;
    f1 = f1 - f30;
    f6 = f5 - f30;
    f0 = f1 * f0;
    wf(ctx, sp + 0xc, f6);
    f7 = G(ctx, sty + BSTYLE_ANCHOR_Y);
    f5 = G(ctx, sty + BSTYLE_SCALE_Y);
    f1 = f6 - f7;
    wf(ctx, sp + 0x2c, f0);
    f0 = fmaf(f5, f1, f7);
    wf(ctx, sp + 0xc, f0);
    setf(ctx, 1, G(ctx, q));
    setf(ctx, 2, f2);
    setf(ctx, 3, f3);
    setf(ctx, 4, f4);
    guest_call(ctx, K_Balloon_DrawFrameChatLog, self, sp + 8, sty);

    /* middle strip (only when the balloon is taller than 64) */
    f1 = G(ctx, self + BALLOON_EASED_H);
    f0 = C(ctx, POOL_64);
    f6 = G(ctx, sty + BSTYLE_SCALE_Y);
    f4 = f1 - f0;
    f0 = C(ctx, POOL_0);
    f7 = f4 * f6;
    if (f7 >= f0) {
        f2 = C(ctx, POOL_32);
        f3 = f31;
        f0 = G(ctx, self + BALLOON_POS_Y);
        f1 = G(ctx, q + 4);
        f5 = f2 + f0;
        f0 = C(ctx, POOL_0_125);
        f1 = f5 + f1;
        wf(ctx, sp + 0xc, f1);
        f5 = G(ctx, sty + BSTYLE_ANCHOR_Y);
        f1 = f1 - f5;
        wf(ctx, sp + 0x2c, f0);
        wf(ctx, sp + 0x20, f7);
        f0 = fmaf(f6, f1, f5);
        wf(ctx, sp + 0xc, f0);
        setf(ctx, 1, G(ctx, q));
        setf(ctx, 2, f2);
        setf(ctx, 3, f3);
        setf(ctx, 4, f4);
        guest_call(ctx, K_Balloon_DrawFrameChatLog, self, sp + 8, sty);
    }
    guest_call(ctx, K_Nj_End2D);
    port_frame_leave(ctx, 0x90);
}

/* =====================================================================================
 * 0x8015C434  PSO3_TChatBalloon_Render  (113 instructions)
 * this = r3. Draw method (vtable +0x10 of the balloon). Switch on the state byte this[0x74] (jump
 * table at 0x8045B080, states above 9 do nothing): state 0 sets the anchor (0x8015AB40, 0x80159DCC) and
 * the centre this[0x90/0x94] = this[0x34/0x38] + r2-0x604c * this[0x3c/0x40], state becomes 1; states
 * 2, 4, 6 run 0x8015A97C; state 8 runs 0x80159DCC. Then the common part: 0x8015AE8C, the screen
 * object (0x8014E718) has its scale fields divided by the screen scale getters, and the frame is drawn
 * (DrawFrame twice, DrawTail twice - black outline first, the balloon colour this[0x8c] after). If
 * 0x8015B114 says the balloon has text, the text, name tag and status icons are drawn too. Frame 0x20,
 * rect at sp+8. Draws.
 * ===================================================================================== */
void port_TChatBalloon_Render(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const u32 st = g_u8(ctx, self + BALLOON_STATE);

    if (st <= 9) {
        /* per-state placement of the balloon */
        switch (st) {
        case BST_START: {
            guest_call(ctx, PSO3_TChatBalloon_GetSpeakerScreenPos, self, 0, self + BALLOON_SPEAKER_X);
            guest_call(ctx, PSO3_TChatBalloon_UpdatePositionSimple, self);
            const float f2 = C(ctx, POOL_0_5);
            float f1 = G(ctx, self + BALLOON_SIZE_W);
            float f0 = G(ctx, self + BALLOON_TARGET_X);
            wf(ctx, self + BALLOON_SMOOTH_X, fmaf(f2, f1, f0));
            f1 = G(ctx, self + BALLOON_SIZE_H);
            f0 = G(ctx, self + BALLOON_TARGET_Y);
            wf(ctx, self + BALLOON_SMOOTH_Y, fmaf(f2, f1, f0));
            g_w8(ctx, self + BALLOON_STATE, BST_SHOW_INIT);
            break;
        }
        case BST_GROW:
        case BST_SHOWN:
        case BST_SHRINK:
            guest_call(ctx, PSO3_TChatBalloon_UpdatePositionAvoid, self);
            break;
        case BST_FADE:
            guest_call(ctx, PSO3_TChatBalloon_UpdatePositionSimple, self);
            break;
        default:
            break;
        }
    }

    /* common part: smooth the position, build the screen params and scale them */
    guest_call(ctx, PSO3_TChatBalloon_SmoothMove, self);
    const u32 scr = guest_call(ctx, PSO3_TWindow_BuildDrawParamsScrolled, self);
    guest_call(ctx, PSO3_GetGlobal5DA4OrZeroB);
    float f0 = G(ctx, scr + BSTYLE_SCALE_X);
    f0 = f0 / rf(ctx, 1);
    wf(ctx, scr + BSTYLE_SCALE_X, f0);
    guest_call(ctx, PSO3_GetGlobal5DA4OrZeroA);
    f0 = G(ctx, scr + BSTYLE_SCALE_Y);
    float f2 = C(ctx, POOL_3);
    float f3 = f0 / rf(ctx, 1);
    f0 = C(ctx, POOL_2_5);
    float f1 = C(ctx, POOL_0_0299);
    wf(ctx, scr + BSTYLE_SCALE_Y, f3);
    f3 = G(ctx, self + BALLOON_SCALE);
    f2 = f2 * f3;
    f0 = f0 * f3;
    wf(ctx, sp + 8, f2);
    wf(ctx, sp + 0xc, f0);
    f0 = G(ctx, self + BALLOON_DEPTH);
    f1 = f1 + f0;
    setf(ctx, 1, f1);
    /* black outline: frame and tail, shifted by an offset */
    guest_call(ctx, K_Balloon_DrawFrame, self, scr, COLOR_BLACK_OPAQUE, sp + 8);

    f1 = C(ctx, POOL_0_01495);
    f0 = G(ctx, self + BALLOON_DEPTH);
    f1 = f1 + f0;
    setf(ctx, 1, f1);
    guest_call(ctx, K_Balloon_DrawTail, self, scr, COLOR_BLACK_OPAQUE, sp + 8);

    /* the balloon itself in its colour, no offset */
    f0 = C(ctx, POOL_0);
    f1 = C(ctx, POOL_0_01495);
    wf(ctx, sp + 8, f0);
    wf(ctx, sp + 0xc, f0);
    f0 = G(ctx, self + BALLOON_DEPTH);
    const u32 col = g_u32(ctx, self + BALLOON_COLOR);
    f1 = f1 + f0;
    setf(ctx, 1, f1);
    guest_call(ctx, K_Balloon_DrawFrame, self, scr, col, sp + 8);

    f1 = C(ctx, POOL_0_04485);
    f0 = G(ctx, self + BALLOON_DEPTH);
    f1 = f1 + f0;
    setf(ctx, 1, f1);
    guest_call(ctx, K_Balloon_DrawTail, self, scr, g_u32(ctx, self + BALLOON_COLOR), sp + 8);

    /* text, name tag and status icons */
    if (guest_call(ctx, PSO3_TChatBalloon_IsTimerRunning, self) != 0) {
        guest_call(ctx, PSO3_WinParts_UpdateAll, self, self + BALLOON_PARTS, scr);
        guest_call(ctx, K_Balloon_DrawNameTag, self, scr, g_u32(ctx, self + BALLOON_COLOR));
        guest_call(ctx, K_Balloon_DrawIcons, self, scr);
    }
    port_frame_leave(ctx, 0x20);
}

/* =====================================================================================
 * 0x8015C5F8  PSO3_TChatBalloon_Update  (114 instructions)
 * this = r3. Update method (vtable +0xC of the balloon), a state machine on this[0x74] (jump table at
 * 0x8045B0A8; states 0 and above 9 do nothing):
 *   1: start the show animation (0x80159C8C with this+0x3c, this[0x54] = 6, 0x8015B4A4, 0x80159A88) -> 2,
 *      then the grow step (0x80159D28 with r2-0x6070, done -> 3) and 0x80159D14;
 *   2: the same grow step only;
 *   3: 0x80159A98, 0x80159A88, state 4, then the display countdown (this[0x7a]-- while flag 8 of
 *      this[0x78]; fades this[0x5c] and this[0x1c] by r2-0x6064; below zero -> 7);
 *   4: the countdown only;
 *   5: the hide animation (0x80159C20 with this+0x3c, ...) -> 6, shrink step (r2-0x604c, done -> 1);
 *   6: the shrink step only;
 *   7: 0x8015B4A4, 0x8015B8F0, clears bit 0 of this[0x30], sets flag 0x10, state 8, the fade-out step
 *      (r2-0x6028, done -> 9) and 0x80159D14;
 *   8: the fade-out step only;
 *   9: marks the object for deletion (0x80017B74).
 * Common tail: 0x8015B088, and when 0x8015B114 says so 0x8015EDF4(this, this+0x24).
 * ===================================================================================== */
void port_TChatBalloon_Update(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    u32 pc;                                                   /* the entry label inside the original */

    /* entry label from the state byte */
    switch (g_u8(ctx, self + BALLOON_STATE) <= 9 ? g_u8(ctx, self + BALLOON_STATE) : 0u) {
    case BST_SHOW_INIT:  pc = BST_SHOW_INIT; break;
    case BST_GROW:  pc = BST_GROW; break;
    case BST_SHOWN_INIT:  pc = BST_SHOWN_INIT; break;
    case BST_SHOWN:  pc = BST_SHOWN; break;
    case BST_HIDE_INIT:  pc = BST_HIDE_INIT; break;
    case BST_SHRINK:  pc = BST_SHRINK; break;
    case BST_FADE_INIT:  pc = BST_FADE_INIT; break;
    case BST_FADE:  pc = BST_FADE; break;
    case BST_DELETE:  pc = BST_DELETE; break;
    default: pc = BST_START; break;
    }

    /* state 1: start the show animation */
    if (pc == BST_SHOW_INIT) {
        guest_call(ctx, PSO3_TChatBalloon_GetContentSize, self, self + BALLOON_SIZE_W);
        g_w32(ctx, self + BALLOON_EASE_STEPS, 6);
        guest_call(ctx, PSO3_TWindowFukidasi_ClearFlag78_4, self);
        guest_call(ctx, PSO3_TChatBalloon_SetFlag30_100, self);
        g_w8(ctx, self + BALLOON_STATE, BST_GROW);
        pc = BST_GROW;
    }
    /* grow step */
    if (pc == BST_GROW) {
        setf(ctx, 1, C(ctx, POOL_1));
        if (guest_call(ctx, PSO3_TChatBalloon_StepScaleTo, self) != 0)
            g_w8(ctx, self + BALLOON_STATE, BST_SHOWN_INIT);
        guest_call(ctx, PSO3_TChatBalloon_SyncScale, self);
    /* states 3 and 4: shown, with the display countdown */
    } else if (pc == BST_SHOWN_INIT || pc == BST_SHOWN) {
        if (pc == BST_SHOWN_INIT) {
            guest_call(ctx, PSO3_TChatBalloon_SetFlag78_4, self);
            guest_call(ctx, PSO3_TChatBalloon_SetFlag30_100, self);
            g_w8(ctx, self + BALLOON_STATE, BST_SHOWN);
        }
        if (g_u16(ctx, self + BALLOON_FLAGS78) & BALLOON_FLAG_COUNTDOWN) {
            const s32 r3 = g_s16(ctx, self + BALLOON_COUNTDOWN);
            g_w16(ctx, self + BALLOON_COUNTDOWN, (u32)(r3 - 1));
            const float f1 = C(ctx, POOL_0_1);
            float f0 = G(ctx, self + BALLOON_FADE);
            f0 = f0 + f1;
            wf(ctx, self + BALLOON_FADE, f0);
            f0 = G(ctx, self + 0x1c);
            f0 = f0 + f1;
            wf(ctx, self + 0x1c, f0);
            if (g_s16(ctx, self + BALLOON_COUNTDOWN) < 0)
                g_w8(ctx, self + BALLOON_STATE, BST_FADE_INIT);
        }
    /* states 5 and 6: hide animation, shrink step */
    } else if (pc == BST_HIDE_INIT || pc == BST_SHRINK) {
        if (pc == BST_HIDE_INIT) {
            guest_call(ctx, PSO3_TChatBalloon_ClampToContentSize, self, self + BALLOON_SIZE_W);
            g_w32(ctx, self + BALLOON_EASE_STEPS, 6);
            guest_call(ctx, PSO3_TWindowFukidasi_ClearFlag78_4, self);
            guest_call(ctx, PSO3_TChatBalloon_SetFlag30_100, self);
            g_w8(ctx, self + BALLOON_STATE, BST_SHRINK);
        }
        setf(ctx, 1, C(ctx, POOL_0_5));
        if (guest_call(ctx, PSO3_TChatBalloon_StepScaleTo, self) != 0)
            g_w8(ctx, self + BALLOON_STATE, BST_SHOW_INIT);
        guest_call(ctx, PSO3_TChatBalloon_SyncScale, self);
    /* states 7 and 8: fade out */
    } else if (pc == BST_FADE_INIT || pc == BST_FADE) {
        if (pc == BST_FADE_INIT) {
            guest_call(ctx, PSO3_TWindowFukidasi_ClearFlag78_4, self);
            guest_call(ctx, PSO3_TWindowFukidasi_ClearFlag30_100, self);
            g_w32(ctx, self + BALLOON_FLAGS, g_u32(ctx, self + BALLOON_FLAGS) & 0xFFFFFFFEu);
            g_w16(ctx, self + BALLOON_FLAGS78, g_u16(ctx, self + BALLOON_FLAGS78) | 0x10u);
            g_w8(ctx, self + BALLOON_STATE, BST_FADE);
        }
        setf(ctx, 1, C(ctx, POOL_0));
        if (guest_call(ctx, PSO3_TChatBalloon_StepScaleTo, self) != 0)
            g_w8(ctx, self + BALLOON_STATE, BST_DELETE);
        guest_call(ctx, PSO3_TChatBalloon_SyncScale, self);
    } else if (pc == BST_DELETE) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }

    /* common tail */
    guest_call(ctx, PSO3_TChatBalloon_TickTimer, self);
    if (guest_call(ctx, PSO3_TChatBalloon_IsTimerRunning, self) != 0)
        guest_call(ctx, PSO3_WinParts_DrawAll, self, self + BALLOON_PARTS);
}

/* =====================================================================================
 * 0x8015C7C0  PSO3_TChatBalloon_Dtor  (36 instructions)
 * this = r3, flags = r4. When this != 0: puts the vtable (0x8045B068) back, if 0x8015AE70 says so runs
 * 0x80159EE4 and 0x80155AB8 (this+0x76); frees the sprite this[0x80] (0x800A546C) and clears it, runs the
 * base destructor 0x8014E7A4(this, 0) and, when (s16)flags > 0, the delete 0x801344EC. Returns this.
 * ===================================================================================== */
void port_TChatBalloon_Dtor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];

    if (self != 0) {
        g_w32(ctx, self + BALLOON_VTABLE, BALLOON_VTABLE_ADDR);
        if (guest_call(ctx, PSO3_TChatBalloon_IsAnchored, self) != 0) {
            guest_call(ctx, PSO3_TChatBalloon_ClearAnchored, self);
            guest_call(ctx, PSO3_TChatBalloon_ReleaseShortcutAnchor, self + BALLOON_ANCHOR_SLOT);
        }
        /* free the sprite */
        const u32 spr = g_u32(ctx, self + BALLOON_SPRITE);
        if (spr != 0) {
            guest_call(ctx, PSO3_OperatorDelete_800A546C, spr);
            g_w32(ctx, self + BALLOON_SPRITE, 0);
        }
        guest_call(ctx, PSO3_TChatBalloonBase_Dtor, self, 0);
        if ((s32)(int16_t)(flags & 0xFFFFu) > 0)
            guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
}

/* TWindowKeyBoardBase fields (named in readability round 3). */
enum {
    KB_VISIBLE_FLAGS = 0x66,   /* u16 flag halfword (bit 0 cycles candidates, bit 2 rejects all-space text) */
};

/* =====================================================================================
 * 0x80163230  PSO3_TWindowChat_CycleCandidateAndResetThunk  (41 instructions)
 * this = r3. u16 state this[0x64] (0x4 = candidate list open, 0x2 = list +0x88 in use, 0x20 = list empty).
 * With the candidate list open: if this[0x66] bit 0 is set run 0x80164A94(this), else just clear the
 * flag 0x4. Otherwise step the current list (this[0x6c]): an empty list (count at +4 == 0) sets the flag
 * 0x20; else the count goes down by one, 0x8002EDE0(list) runs, and with flag 0x2 and an empty
 * list head (+0x10 == 0) 0x801637A0(this) runs.
 * ===================================================================================== */
void port_TWindowChat_CycleCandidateAndResetThunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 st = g_u16(ctx, self + CHAT_STATE);

    if (st & CHATSTATE_CANDIDATES) {
        if (g_u16(ctx, self + KB_VISIBLE_FLAGS) & 1u) {
            guest_call(ctx, PSO3_TWindowChat_CycleCandidate, self);
        } else {
            g_w16(ctx, self + CHAT_STATE, st & ~CHATSTATE_CANDIDATES);
        }
    } else {
        const u32 list = g_u32(ctx, self + CHAT_CUR_LIST);
        const u32 cnt = g_u32(ctx, list + LIST_COUNT);
        if (cnt == 0) {
            g_w16(ctx, self + CHAT_STATE, st | CHATSTATE_EMPTY);
        } else {
            g_w32(ctx, list + LIST_COUNT, cnt - 1);
            guest_call(ctx, PSO3_Text_DeleteLast, g_u32(ctx, self + CHAT_CUR_LIST));
            if (g_u16(ctx, self + CHAT_STATE) & CHATSTATE_ALT_LIST) {
                if (g_u32(ctx, g_u32(ctx, self + CHAT_CUR_LIST) + LIST_HEAD) == 0)
                    guest_call(ctx, PSO3_TTextEntryWidgetE_ResetState, self);
            }
        }
    }
}

/* =====================================================================================
 * 0x801633D0  PSO3_TWindowChat_CycleCandidateAndSubmit  (20 instructions)
 * this = r3. With the candidate list open (this[0x64] & 4): if this[0xB8] bit 0x20 run 0x80164A94(this),
 * else 0x80164A10(this). Otherwise, with the list in use (& 2), 0x80164B14(this).
 * ===================================================================================== */
void port_TWindowChat_CycleCandidateAndSubmit(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 st = g_u16(ctx, self + CHAT_STATE);

    if (st & CHATSTATE_CANDIDATES) {
        if (g_u32(ctx, self + CHAT_INPUT_FLAGS) & 0x20u)
            guest_call(ctx, PSO3_TWindowChat_CycleCandidate, self);
        else
            guest_call(ctx, PSO3_TWindowChat_NextCandidate, self);
    } else if (st & CHATSTATE_ALT_LIST) {
        guest_call(ctx, PSO3_TWindowChat_SubmitInput, self);
    }
}

/* =====================================================================================
 * 0x8016349C  PSO3_TWindowChat_CommitImeText_Thunk  (25 instructions)
 * this = r3. When the list is not in use (this[0x64] & 2 clear): if this[0x66] bit 4 is set and
 * 0x8002EB88(this+0x70) returns nonzero nothing more happens, else flag 1 is set in this[0x64]. When the
 * list is in use: 0x801637E8(this).
 * ===================================================================================== */
void port_TWindowChat_CommitImeText_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];

    if ((g_u16(ctx, self + CHAT_STATE) & CHATSTATE_ALT_LIST) == 0) {
        if (g_u16(ctx, self + KB_VISIBLE_FLAGS) & 4u) {
            if (guest_call(ctx, PSO3_Text_IsAllSpaces, self + CHAT_INPUT_LIST) != 0) return;
        }
        g_w16(ctx, self + CHAT_STATE, g_u16(ctx, self + CHAT_STATE) | 1u);
    } else {
        guest_call(ctx, PSO3_TWindowChat_CommitImeText, self);
    }
}

/* TWindowKeyBoardBase fields (named in readability round 3). */
enum {
    KB_PAGE = 0x68,   /* s8 key page / input mode set by the keyboard step (0 = none) */
};

/* =====================================================================================
 * 0x801635FC  PSO3_TWindowChat_HandleImeCommit  (105 instructions)
 * this = r3, character code = r4 (low 16 bits used; > 0xFF is a two-byte code). Filters the character
 * by the window's input flags (this[0xB8]: 0x10 ASCII only, 0x80 capital letters only, 0x100 accepted by
 * 0x80162840, 0x200 digits only) and adds it to the current list (0x8002EAC4); single-byte katakana
 * (0x80..0xFF) are dropped while the language flag r13-0x5A04 is 0. Also runs the candidate-list logic
 * around it (0x80164C58 with 1 or 0, 0x801637E8 closes the list).
 * ===================================================================================== */
void port_TWindowChat_HandleImeCommit(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], ch = ctx->gpr[4];
    const u32 c16 = ch & 0xFFFFu;

    if (g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0 && c16 >= 0x80u && c16 < 0x100u) return;

    if ((g_u16(ctx, self + CHAT_STATE) & 0x80u) == 0 && g_u8(ctx, self + KB_PAGE) >= 1u) {
        guest_call(ctx, PSO3_Ime_ConvertTrailingKana, self, 1);
        if (g_u8(ctx, self + KB_PAGE) == 2)
            g_w16(ctx, self + CHAT_STATE, g_u16(ctx, self + CHAT_STATE) | 0x80u);
        if (g_u8(ctx, self + KB_PAGE) == 3) {
            if (g_u16(ctx, self + CHAT_STATE) & CHATSTATE_ALT_LIST)
                guest_call(ctx, PSO3_TWindowChat_CommitImeText, self);
        }
    }
    if ((g_u16(ctx, self + CHAT_STATE) & CHATSTATE_CANDIDATES) || (g_u32(ctx, self + CHAT_INPUT_FLAGS) & 0x40u))
        guest_call(ctx, PSO3_TWindowChat_CommitImeText, self);

    /* filter the character by the input flags */
    u32 fl = g_u32(ctx, self + CHAT_INPUT_FLAGS);
    if (fl & CHATIN_ASCII_ONLY) {
        if (c16 >= 0x80u) return;
    }
    if (fl & CHATIN_CAPS_ONLY) {
        if ((s32)c16 < 'A') return;
        if ((s32)c16 > 'Z') return;
    }
    if (fl & CHATIN_ALNUM) {
        if (guest_call(ctx, PSO3_Text_IsAsciiAlnum, ch) == 0) return;
    }
    fl = g_u32(ctx, self + CHAT_INPUT_FLAGS);
    if (fl & CHATIN_DIGITS) {
        if ((s32)c16 < '0') return;
        if ((s32)c16 > '9') return;
    }
    if ((fl & 1u) == 0) {
        guest_call(ctx, PSO3_TextBox_AdvanceGlyph_Thunk3, g_u32(ctx, self + CHAT_CUR_LIST), ch);
        return;
    }
    if ((g_u16(ctx, self + CHAT_STATE) & CHATSTATE_ALT_LIST) == 0) {
        g_w32(ctx, self + CHAT_CUR_LIST, self + CHAT_ALT_LIST);
        g_w16(ctx, self + CHAT_STATE, g_u16(ctx, self + CHAT_STATE) | 2u);
    }
    guest_call(ctx, PSO3_TextBox_AdvanceGlyph_Thunk3, g_u32(ctx, self + CHAT_CUR_LIST), ch);
    if (g_u8(ctx, self + KB_PAGE) == 0 && (g_u16(ctx, self + CHAT_STATE) & 0x80u) == 0)
        guest_call(ctx, PSO3_Ime_ConvertTrailingKana, self, 0);
}

/* =====================================================================================
 * 0x80163958  PSO3_TWindowChat_EncodeInput  (63 instructions)
 * this = r3, out = r4 (byte buffer). Encodes the typed text (u16 characters at this[0x70]) into the
 * game's byte string: unless the window is in plain mode (this[0xB8] & 0x10) and the text is not empty,
 * it starts with the language tag (0x09, then 'J' (0x4A) when r13-0x5A04 is 0, else 'E' (0x45)); then each
 * character goes through 0x800A2700 / 0x800A2678 and the lookup 0x8002EEE4(this+0x70, ch, sp+0x10,
 * sp+0xC, sp+8): a hit ends the string with a 0 byte at once; otherwise a two-byte code writes its high
 * byte first. Ends with a 0 byte. Frame 0x30 (three zeroed words at sp+8..sp+0x10).
 * ===================================================================================== */
void port_TWindowChat_EncodeInput(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    u32 out = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);

    g_w32(ctx, sp + 0x10, 0);
    g_w32(ctx, sp + 0xc, 0);
    g_w32(ctx, sp + 8, 0);
    u32 text = g_u32(ctx, self + CHAT_INPUT_LIST);

    if ((g_u32(ctx, self + CHAT_INPUT_FLAGS) & 0x10u) == 0 && g_u16(ctx, text) != 0) {
        g_w8(ctx, out, 9);
        if (g_s32(ctx, G_GAME_FONT_SINGLE_BYTE_OK) == 0)
            g_w8(ctx, out + 1, 'J');
        else
            g_w8(ctx, out + 1, 'E');
        out += 2;
    }
    /* encode each character (two-byte codes: high byte first) */
    while (g_u16(ctx, text) != 0) {
        const u32 ch = g_u16(ctx, text);
        text += 2;
        const u32 r = guest_call(ctx, PSO3_SJIS_ToGlyphIndex_800A2700, ch);
        const u32 r2 = guest_call(ctx, PSO3_Text_GetCharWidthClass_800A2678, r);
        (void)r2;
        if (guest_call(ctx, PSO3_TextBox_AdvanceGlyph, self + CHAT_INPUT_LIST, ch, sp + 0x10, sp + 0xc, sp + 8) != 0) {
            g_w8(ctx, out, 0);
            port_frame_leave(ctx, 0x30);
            return;
        }
        if (ch & 0xFF00u) {
            g_w8(ctx, out, (ch >> 8) & 0xFFu);
            out += 1;
        }
        g_w8(ctx, out, ch);
        out += 1;
    }
    g_w8(ctx, out, 0);
    port_frame_leave(ctx, 0x30);
}

/* =====================================================================================
 * 0x80163B18  PSO3_TWindowChat_ResetLists_Thunk  (15 instructions)
 * this = r3. If 0x80151BA0(this) returns nonzero, ResetLists(this).
 * ===================================================================================== */
void port_TWindowChat_ResetLists_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, PSO3_Object_Get64HalfBit5, self) != 0)
        guest_call(ctx, PSO3_TWindowChat_ResetLists, self);
}

/* =====================================================================================
 * 0x80163B54  PSO3_TWindowChat_ResetLists  (20 instructions)
 * this = r3. Clears the two input lists (this+0x70 and this+0x88 through 0x8002F1D4), makes +0x70 the
 * current list (this[0x6c]), clears the state word this[0x64] and the two fields this[0xA4], this[0xA8].
 * ===================================================================================== */
void port_TWindowChat_ResetLists(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_Object_ClearAndReset, self + CHAT_INPUT_LIST);
    guest_call(ctx, PSO3_Object_ClearAndReset, self + CHAT_ALT_LIST);
    g_w32(ctx, self + CHAT_CUR_LIST, self + CHAT_INPUT_LIST);
    g_w16(ctx, self + CHAT_STATE, 0);
    g_w32(ctx, self + 0xA4, 0);
    g_w32(ctx, self + 0xA8, 0);
}

/* =====================================================================================
 * 0x80163DB8  PSO3_TWindowChat_InitInputLine  (49 instructions)
 * this = r3, a = r4 (width in characters), b = r5 (line count). Sets the window size floats
 * this[0x3c] / this[0x40]: with b <= 0 the constants r2-0x5d50 / r2-0x5d4c, otherwise
 * (r2-0x5d48 + r2-0x5d44 + (float)a) and (r2-0x5d40 + (float)(b * 20)). Copies them to this[0x4c] /
 * this[0x50], clears the list 0x8002F1F4(this+0x70), makes it the current list and clears this[0x64].
 * ===================================================================================== */
void port_TWindowChat_InitInputLine(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const s32 a = (s32)ctx->gpr[4], b = (s32)ctx->gpr[5];

    if (b <= 0) {
        wf(ctx, self + CHAT_SIZE_W, C(ctx, -0x5d50));
        wf(ctx, self + CHAT_SIZE_H, C(ctx, -0x5d4c));
    } else {
        float f2 = C(ctx, -0x5d44);
        const float f4 = C(ctx, -0x5d48);
        const float f1 = C(ctx, -0x5d40);
        float f0 = (float)a;
        f2 = f2 + f0;
        f0 = (float)(s32)((u32)b * 0x14u);
        f2 = f4 + f2;
        f0 = f1 + f0;
        wf(ctx, self + CHAT_SIZE_W, f2);
        wf(ctx, self + CHAT_SIZE_H, f0);
    }
    /* the frame starts at the same size */
    g_w32(ctx, self + CHAT_FRAME_W, g_u32(ctx, self + CHAT_SIZE_W));
    g_w32(ctx, self + CHAT_FRAME_H, g_u32(ctx, self + CHAT_SIZE_H));
    guest_call(ctx, PSO3_TextLine_Alloc, self + CHAT_INPUT_LIST);
    g_w32(ctx, self + CHAT_CUR_LIST, self + CHAT_INPUT_LIST);
    g_w16(ctx, self + CHAT_STATE, 0);
}

/* window rect fields (named in readability round 3). */
enum {
    RECT_SCALE = 0x38,   /* f32 window scale added to the strip scale base */
};

/* =====================================================================================
 * 0x80164E8C  PSO3_TWindowChat_DrawInputBg  (47 instructions)
 * this = r3, position (2 floats) = r4. Unless r13-0x5BB4 has bit 0x10 set, draws the input line
 * background as one quad: a polygon record at sp+0x18 {verts sp+0x28, colours sp+8, 0, 4}, the four
 * colours 0x00FF0080 at sp+8..sp+0x14, the vertices (x, y), (x, y+h') ... around the position with the
 * offsets r2-0x5d38 / r2-0x5d34; drawn through 0x800FC024(rec, 4, 6) with f1 = r2-0x5d3c + this[0x38].
 * Frame 0x50. Draws.
 * ===================================================================================== */
void port_TWindowChat_DrawInputBg(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], pos = ctx->gpr[4];
    if (g_u32(ctx, G_GAME_FIGURE_TICK) & 0x10u) return;
    const u32 sp = port_frame_enter(ctx, 0x50);

    float f0 = G(ctx, self + RECT_SCALE);
    const u32 r0 = 0x00FF0000u + 0x80u;
    g_w32(ctx, sp + 0x1c, sp + 8);
    g_w32(ctx, sp + 0x18, sp + 0x28);
    float f1 = C(ctx, -0x5d3c);
    g_w32(ctx, sp + 0x24, 4);
    f1 = f1 + f0;
    g_w32(ctx, sp + 0x20, 0);
    float f2 = C(ctx, -0x5d38);
    g_w32(ctx, sp + 8, r0);
    f0 = C(ctx, -0x5d34);
    g_w32(ctx, sp + 0xc, r0);
    g_w32(ctx, g_u32(ctx, sp + 0x1c) + 8, r0);
    g_w32(ctx, g_u32(ctx, sp + 0x1c) + 0xc, r0);
    const float f4 = G(ctx, pos);
    wf(ctx, sp + 0x28, f4);
    f2 = f2 + f4;
    const float f3 = G(ctx, pos + 4);
    f0 = f0 + f3;
    wf(ctx, sp + 0x2c, f3);
    wf(ctx, sp + 0x30, f2);
    wf(ctx, sp + 0x34, f3);
    wf(ctx, sp + 0x38, f2);
    wf(ctx, sp + 0x3c, f0);
    wf(ctx, sp + 0x40, f4);
    wf(ctx, sp + 0x44, f0);
    setf(ctx, 1, f1);
    guest_call(ctx, K_Gfx_DrawPolys, sp + 0x18, 4, 6);
    port_frame_leave(ctx, 0x50);
}

/* TWindowKeyBoardHard fields (named in readability round 3). */
enum {
    KBHARD_STATE = 0x70,   /* u32 input state; 7 = idle/cancelled (set by ctor and on cancel) */
    WINDOW_KEYBOARD_FIELD = 0x74,   /* TWindowKeyBoardHard: -> the field object (the chat window it types into) */
};

/* =====================================================================================
 * 0x80166B8C  PSO3_TWindowChat_UpdateImeAndKbd  (62 instructions)
 * this = r3, pad = r4. One input step: if 0x80166490(this) says the pad cancelled, this[0x70] = 7 and
 * done. Else reads a character with 0x80165DA4(this, pad, &ch at sp+8) (a result r31 passed on later);
 * 0x1F as the character cancels (this[0x70] = 7). When 0x8016626C(this) is below 3 the character goes
 * through the key handler 0x801663C4 (nonzero = consumed, done) and the mapper 0x801662E8. If
 * 0x80166C8C says caps are on, 'a'..'z' become upper case. Then 0x80166C84(this[0x74], r31) and
 * HandleImeCommit(this[0x74], ch). Frame 0x20.
 * ===================================================================================== */
void port_TWindowChat_UpdateImeAndKbd(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], pad = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);

    if (guest_call(ctx, PSO3_TTextEntryWidgetE_UpdateKbdLayout, self) != 0) {
        g_w32(ctx, self + KBHARD_STATE, 7);
        port_frame_leave(ctx, 0x20);
        return;
    }
    const u32 r31 = guest_call(ctx, PSO3_TTextEntryWidgetBase_UpdateKbdLayout, self, pad, sp + 8);
    if (g_u16(ctx, sp + 8) == 0x1F) {
        g_w32(ctx, self + KBHARD_STATE, 7);
        port_frame_leave(ctx, 0x20);
        return;
    }
    if (guest_call(ctx, PSO3_Kbd_GetLayoutKind_Thunk, self) < 3u) {
        if (guest_call(ctx, PSO3_Kbd_GetLayoutKind_Thunk2, self, pad, g_u16(ctx, sp + 8) & 0xFFu) != 0) {
            port_frame_leave(ctx, 0x20);
            return;
        }
        const u32 r3 = guest_call(ctx, PSO3_Keyboard_MapChar, self, g_u16(ctx, sp + 8) & 0xFFu);
        g_w16(ctx, sp + 8, r3 & 0xFFu);
    }
    if (guest_call(ctx, PSO3_Object_Get64Bit9, self) != 0) {
        const u32 ch = g_u16(ctx, sp + 8);
        if ((s32)ch >= 'a' && (s32)ch <= 'z')
            g_w16(ctx, sp + 8, ch - 0x20u);
    }
    guest_call(ctx, PSO3_Object_SetByte68, g_u32(ctx, self + WINDOW_KEYBOARD_FIELD), r31);
    guest_call(ctx, PSO3_TWindowChat_HandleImeCommit, g_u32(ctx, self + WINDOW_KEYBOARD_FIELD), g_u16(ctx, sp + 8));
    port_frame_leave(ctx, 0x20);
}

/* TWindowBase fields (named in readability round 3). */
enum {
    WINDOW_PLAYER = 0x20,   /* s16 player / owner slot passed to the ctor */
    WINDOW_ENTRY_COUNT = 0x76,   /* s16 entries added so far */
    WINDOW_CUR_INDEX = 0x78,   /* s16 current entry index */
    WINDOW_MAX_ENTRIES = 0x7A,   /* s16 entry capacity (the ctor count argument) */
    WINDOW_FLAGS = 0x74,   /* u16 window flag bits (cleared by the ctor) */
};

/* TWindowPart fields (named in readability round 3). */
enum {
    WPART_POS_Y = 0x10,   /* f32 y position of entry i (20 * i, row spacing) */
};

/* =====================================================================================
 * 0x8016E400  PSO3_TWindowMenuIconLine_Ctor  (44 instructions)
 * this = r3, count = r4, id = r5. Sets the vtable (r13-0x7708), this[0x20] = id (u16), clears the
 * fields +0x76, +0x78, +0x7C, +0x74 (u16) and +0x80, +0x84, +0x88, stores count in this[0x7A], then
 * for each i < count asks 0x80151550(this, i) for an item and stores (float)(20 * i) into its +0x10.
 * Returns the last item (or 0x803F0000 when count is 0, the register the original leaves). Frame 0x40.
 * ===================================================================================== */
void port_TWindowMenuIconLine_Ctor(CPUState* ctx)
{
    const u32 self = ctx->gpr[3], count = ctx->gpr[4], id = ctx->gpr[5];
    u32 r3 = 0x803F0000u;

    g_w32(ctx, self, g_u32(ctx, G_TWINDOWMENUICONLINE_CLASS_NAME_PTR));
    g_w16(ctx, self + WINDOW_PLAYER, id);
    g_w16(ctx, self + WINDOW_ENTRY_COUNT, 0);
    g_w16(ctx, self + WINDOW_CUR_INDEX, 0);
    g_w16(ctx, self + WINDOW_MAX_ENTRIES, count);
    g_w16(ctx, self + 0x7c, 0);
    g_w32(ctx, self + 0x80, 0);
    g_w16(ctx, self + WINDOW_FLAGS, 0);
    g_w32(ctx, self + 0x84, 0);
    g_w32(ctx, self + 0x88, 0);
    u32 off = 0;
    for (u32 i = 0; i < count; i++) {
        r3 = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, i);
        wf(ctx, r3 + WPART_POS_Y, (float)off);
        off += 0x14;
    }
    ctx->gpr[3] = r3;
}

/* =====================================================================================
 * 0x8017CBE8  PSO3_OnlineLosses_Get_Thunk  (8 instructions): returns 0x8011498C().
 * 0x8017CC28  PSO3_OnlineWins_Get_Thunk    (8 instructions): returns 0x801149C4().
 * ===================================================================================== */
void port_OnlineLosses_Get_Thunk(CPUState* ctx) { guest_call(ctx, PSO3_OnlineLosses_Get); }
void port_OnlineWins_Get_Thunk(CPUState* ctx) { guest_call(ctx, PSO3_OnlineWins_Get); }

/* =====================================================================================
 * 0x80188BCC  PSO3_NetConfig_BuildSettingsFlagsAlt_Thunk  (38 instructions)
 * this = r3. Runs 0x80188DF0() and 0x80188D64(), then copies the settings tables to the three-slot
 * config: 0x800A03A8(this[4], T) and 0x800A03A8(this[8], T + 0x140) with T = 0x804B0388, and for the
 * three entries i: 0x800A03A8(this[6 + i] (+0x18), T + 0x28 + 0x28 * this[3 + i]) and
 * 0x800A03A8(this[9 + i] (+0x24), T + 0x348 + 0x208 * this[3 + i]) where this[3 + i] (+0xC) is the index.
 * ===================================================================================== */
void port_NetConfig_BuildSettingsFlagsAlt_Thunk(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];
    const u32 t = 0x804B0000u + 0x388u;

    guest_call(ctx, PSO3_Table_ApplySlots35);
    guest_call(ctx, PSO3_Table_ApplySlots287);
    guest_call(ctx, PSO3_NetConfig_BuildSettingsFlagsAlt, g_u32(ctx, self + 4), t);
    guest_call(ctx, PSO3_NetConfig_BuildSettingsFlagsAlt, g_u32(ctx, self + 8), t + 0x140);
    for (u32 i = 0; i < 3; i++) {
        const u32 e = self + 4 * i;
        const u32 idx = g_u32(ctx, e + 0xC);
        guest_call(ctx, PSO3_NetConfig_BuildSettingsFlagsAlt, g_u32(ctx, e + 0x18), t + 0x28 + idx * 0x28u);
        guest_call(ctx, PSO3_NetConfig_BuildSettingsFlagsAlt, g_u32(ctx, e + 0x24), t + 0x348 + idx * 0x208u);
    }
}

/* =====================================================================================
 * 0x8019B380  PSO3_Lobby_GetValidMode598C_Thunk  (15 instructions)
 * r3 = 0x801D093C(); mode 9 is reported as 3 (3 stays 3, everything else is unchanged).
 * ===================================================================================== */
void port_Lobby_GetValidMode598C_Thunk(CPUState* ctx)
{
    u32 r3 = guest_call(ctx, PSO3_Lobby_GetValidMode598C);
    if ((s32)r3 == 9 || (s32)r3 == 3) r3 = 3;
    ctx->gpr[3] = r3;
}

/* Lobby fields (named in readability round 3). */
enum {
    LOBBYMODE_FLAG_COUNT = 0x8C,   /* s32 count; >= 1 sets the flag at +0xA0 */
    LOBBYMODE_FLAG = 0xA0,   /* u32 flag, 1 when the +0x8C count is >= 1 */
    LOBBYMODE_COUNT = 0x88,   /* s32 count n that selects the wanted mode */
    LOBBYMODE_WANTED = 0xA4,   /* u32 wanted mode (0/3/5/0xA), compared with GetValidMode */
    LOBBYMODE_RESULT = 0x98,   /* u32 3 when wanted mode == valid mode, else 0 */
};

/* =====================================================================================
 * 0x8019B6E8  PSO3_Lobby_GetValidMode598C_Thunk2  (47 instructions)
 * this = r3. this[0xA0] = (this[0x8C] >= 1); this[0xA4] = the mode wanted from this[0x88] (a count n):
 * n < 1 -> 0; n >= 1 -> 5 if this[0xA0] is set, else 0xA when n <= 1, else 3. Then this[0x98] = 3 when
 * this[0xA4] equals GetValidMode (0x8019B380), else 0.
 * ===================================================================================== */
void port_Lobby_GetValidMode598C_Thunk2(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];

    if ((s32)g_u32(ctx, self + LOBBYMODE_FLAG_COUNT) < 1) g_w32(ctx, self + LOBBYMODE_FLAG, 0);
    else g_w32(ctx, self + LOBBYMODE_FLAG, 1);

    const s32 n = (s32)g_u32(ctx, self + LOBBYMODE_COUNT);
    if (n < 1) {
        g_w32(ctx, self + LOBBYMODE_WANTED, 0);
    } else if (g_u32(ctx, self + LOBBYMODE_FLAG) != 0) {
        g_w32(ctx, self + LOBBYMODE_WANTED, 5);
    } else if (n <= 1) {
        g_w32(ctx, self + LOBBYMODE_WANTED, 0xA);
    } else {
        g_w32(ctx, self + LOBBYMODE_WANTED, 3);
    }
    const u32 r3 = guest_call(ctx, PSO3_Lobby_GetValidMode598C_Thunk, self);
    if (g_u32(ctx, self + LOBBYMODE_WANTED) == r3) g_w32(ctx, self + LOBBYMODE_RESULT, 3);
    else g_w32(ctx, self + LOBBYMODE_RESULT, 0);
}

/* =====================================================================================
 * 0x801B4F88  PSO3_PlyMotionSet_Lobby_GetMotionBuf  (20 instructions)
 * obj = r3, a = r4, b = r5. Returns the motion buffer of slot (a * n + b), n = the virtual call
 * obj->vtable[0x12C](obj): r13-0x4BC8 (the motion pool) + ((a * n + b) << 14).
 * ===================================================================================== */
void port_PlyMotionSet_Lobby_GetMotionBuf(CPUState* ctx)
{
    const u32 obj = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5];
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + 8) + 0x12c);
    u32 r3 = guest_call(ctx, fn, obj);
    r3 = a * r3;
    r3 = b + r3;
    r3 = r3 << 14;
    ctx->gpr[3] = g_u32(ctx, G_LOBBY_PLY_MOTION_POOL) + r3;
}

/* =====================================================================================
 * 0x801B51DC  PSO3_PlyMotionSet_Lobby_LoadForPlayer  (29 instructions)
 * this = r3. Loads the player motion sets of the lobby: if 0x801B52C8() is 0 then 0x801B52A0() and
 * 0x8019583C(this, 0, 0, 0); if 0x801B5278() is 0 then 0x801B5250() and 0x8019583C(this, 1, 1, 0).
 * Returns 1.
 * ===================================================================================== */
void port_PlyMotionSet_Lobby_LoadForPlayer(CPUState* ctx)
{
    const u32 self = ctx->gpr[3];

    if (guest_call(ctx, PSO3_TPlayerMotionCtrlA_TestGlobalBit1) == 0) {
        guest_call(ctx, PSO3_TPlayerMotionCtrlA_SetGlobalBit1);
        guest_call(ctx, PSO3_PlyMotionSet_LoadMotions, self, 0, 0, 0);
    }
    if (guest_call(ctx, PSO3_TPlayerMotionCtrlA_TestGlobalBit2) == 0) {
        guest_call(ctx, PSO3_TPlayerMotionCtrlA_SetGlobalBit2);
        guest_call(ctx, PSO3_PlyMotionSet_LoadMotions, self, 1, 1, 0);
    }
    ctx->gpr[3] = 1;
}

/* =====================================================================================
 * 0x801B52F0  PSO3_PlyMotionPool_Lobby_Free  (13 instructions)
 * Frees the motion pool r13-0x4BC8 (0x800A546C) if there is one and clears the pointer.
 * ===================================================================================== */
void port_PlyMotionPool_Lobby_Free(CPUState* ctx)
{
    const u32 pool = g_u32(ctx, G_LOBBY_PLY_MOTION_POOL);
    ctx->gpr[3] = pool;
    if (pool != 0) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, pool);
        g_w32(ctx, G_LOBBY_PLY_MOTION_POOL, 0);
    }
}

/* =====================================================================================
 * 0x801B5324  PSO3_PlyMotionPool_Lobby_Alloc  (10 instructions)
 * Allocates the motion pool (0x1C0000 bytes, 0x800A5494) into r13-0x4BC8 and returns it.
 * ===================================================================================== */
void port_PlyMotionPool_Lobby_Alloc(CPUState* ctx)
{
    const u32 r3 = guest_call(ctx, PSO3_OperatorNew_800A5494, LOBBY_MOTION_POOL_SIZE);
    g_w32(ctx, G_LOBBY_PLY_MOTION_POOL, r3);
    ctx->gpr[3] = r3;
}

/* =====================================================================================
 * 0x801B534C  PSO3_PlyMotionSet_ShutdownLobby  (12 instructions)
 * 0x801D4E8C(), PlyMotionPool_Lobby_Free, 0x8019563C(0), 0x801B537C().
 * ===================================================================================== */
void port_PlyMotionSet_ShutdownLobby(CPUState* ctx)
{
    guest_call(ctx, PSO3_TPlyPhotonChair_ReleaseModel);
    guest_call(ctx, PSO3_PlyMotionPool_Lobby_Free);
    guest_call(ctx, PSO3_PlyMotionSet_SetMode, 0);
    guest_call(ctx, PSO3_Bits32_Clear_Thunk2);
}

/* =====================================================================================
 * 0x801B53A0  PSO3_PlyMotionSet_InitLobby  (16 instructions)
 * 0x8019563C(0); allocates the pool (PlyMotionPool_Lobby_Alloc); when that failed (0) 0x8019563C(1),
 * else 0x801D4EC4().
 * ===================================================================================== */
void port_PlyMotionSet_InitLobby(CPUState* ctx)
{
    guest_call(ctx, PSO3_PlyMotionSet_SetMode, 0);
    if (guest_call(ctx, PSO3_PlyMotionPool_Lobby_Alloc) == 0)
        guest_call(ctx, PSO3_PlyMotionSet_SetMode, 1);
    else
        guest_call(ctx, PSO3_TPlyPhotonChair_LoadModel);
}
