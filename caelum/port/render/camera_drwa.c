/* camera_drwa.c - render: 2 port(s), split out of hand_drwa.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

static const u32 K_DrawLineCtrl_GetInstance = PSO3_TAdDrawLineCtrl_GetInstance;

static const u32 K_Gfx_DrawColoredStrip2D = PSO3_Gfx_DrawColoredStrip2D_800FC024;

static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;

static const u32 K_CameraCtrl_ApplyLookAt = PSO3_TCameraCtrl_ApplyLookAt;

static const u32 K_Gx_ResetFullScreenView = PSO3_Gx_ResetFullScreenView_8001E7A8;

static const u32 K_Gx_ApplyScreenShift = PSO3_Gx_ApplyScreenShift_8001E674;

static const u32 K_Nj_ColorBlendingMode = PSO3_Nj_ColorBlendingMode_8038B390;

/* ---- skipped functions ----
 * 0x8002ABD0 PSO3_MemCardError_ShowBlocking (152 ins): a blocking per-frame loop (Pad_Update, ObjList_Draw,
 *            Disc_PollError, Frame_End until a frame count / disc error) - not portable as a one-shot.
 * Items worth a second look when proving: 0x80018288 (TAdDrawLineTask_Ctor: bias doubles assumed to be
 * 2^52+2^31 only through ints in -255..255), 0x80018618 / 0x80018A6C (end-text: per-glyph tables), 0x8003C8B4
 * (lightning bolt: reads f24/f25 left over from the caller when the point count is 0), 0x800334F8, 0x80032C04.
 * The brief's frame replay (generated/ports_frames.inc) is needed for every port that calls port_frame_enter here. */

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("drwa: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* TCameraCtrl field */
enum { CAMCTRL_APPLIED_FLAG = 0x1c };  /* byte: look-at already applied this frame */

/* TCineCtrl fields, constant-pool floats and stack slots of the letterbox render */
enum { CINE_FADE = 0x1c, CINE_BAR_HEIGHT = 0x20, CINE_COLOR = 0x24, CINE_FADE_BYTE = 0x27 };
enum { STK_COLORS = 0x08, STK_STRIP_DESC = 0x18, STK_VERTS = 0x28, STK_CTIWZ_TMP = 0x48 };
#define CP_F32_0   CONST_POOL(-0x7d08)  /* f32 0.0 */
#define CP_F32_640 CONST_POOL(-0x7d04)  /* f32 640.0: screen width */
#define CP_F32_M10 CONST_POOL(-0x7d00)  /* f32 -10.0: strip depth */
#define CP_F32_480 CONST_POOL(-0x7cfc)  /* f32 480.0: screen height */

/* PSO3_TCameraCtrl_Render(this) (original: 0x800202D0, 24 ins): unless the split screen is active
 * or the draw-line control reports instance 1: applies the look-at (this, 0) when the byte at
 * +0x1c is 0; then clears that byte. */
void port_TCameraCtrl_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (guest_call(ctx, K_SplitScreen_IsActive) != 0) return;
    if (guest_call(ctx, K_DrawLineCtrl_GetInstance) == 1) return;
    if (g_u8(ctx, self + CAMCTRL_APPLIED_FLAG) == 0) guest_call(ctx, K_CameraCtrl_ApplyLookAt, self, 0);
    g_w8(ctx, self + CAMCTRL_APPLIED_FLAG, 0);
}

/* PSO3_TCineCtrl_Render(this) (original: 0x800262E0, 113 ins): the cinema letterbox bars.  While the
 * fade value (+0x1c) exceeds the pool limit: resets the full-screen view, sets colour blending
 * (0,8) and (1,6), stores the fade as a byte at +0x27 (fctiwz) and draws two coloured 2D strips
 * (top and bottom bar: 4 vertices of x,y from the pool constants and +0x20, colour word +0x24
 * for each), then applies the screen shift.  The strip descriptor (vertex ptr, colour ptr, 0, 4)
 * lives at sp+0x18 as in the original.  Host-side effect: draws. */
void port_TCineCtrl_Render(CPUState* ctx) {
    enum { FRAME = 0x60 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);
    if (!(lfs(ctx, self + CINE_FADE) <= lfs(ctx, CP_F32_0))) {
        const u32 V = sp + STK_VERTS, C = sp + STK_COLORS;
        /* set up the 2D state: full-screen view, colour blending modes */
        guest_call(ctx, K_Gx_ResetFullScreenView);
        guest_call(ctx, K_Nj_ColorBlendingMode, 0, 8);
        guest_call(ctx, K_Nj_ColorBlendingMode, 1, 6);
        g_w32(ctx, sp + STK_STRIP_DESC, V);
        g_w32(ctx, sp + STK_STRIP_DESC + 4, C);
        g_w32(ctx, sp + STK_STRIP_DESC + 8, 0);
        g_w32(ctx, sp + STK_STRIP_DESC + 12, 4);
        /* top bar: rectangle (0,0)-(640,bar height) */
        const f64 f2 = lfs(ctx, CP_F32_0), f0 = lfs(ctx, CP_F32_640);
        g_w8(ctx, self + CINE_FADE_BYTE, ctiwz(ctx, lfs(ctx, self + CINE_FADE), sp + STK_CTIWZ_TMP));
        stfs(ctx, V + 0x00, f2);
        stfs(ctx, V + 0x04, f2);
        g_w32(ctx, C + 0x00, g_u32(ctx, self + CINE_COLOR));
        stfs(ctx, V + 0x08, f0);
        stfs(ctx, V + 0x0c, f2);
        g_w32(ctx, C + 0x04, g_u32(ctx, self + CINE_COLOR));
        stfs(ctx, V + 0x10, f0);
        stfs(ctx, V + 0x14, lfs(ctx, self + CINE_BAR_HEIGHT));
        g_w32(ctx, C + 0x08, g_u32(ctx, self + CINE_COLOR));
        stfs(ctx, V + 0x18, f2);
        stfs(ctx, V + 0x1c, lfs(ctx, self + CINE_BAR_HEIGHT));
        g_w32(ctx, C + 0x0c, g_u32(ctx, self + CINE_COLOR));
        setf(ctx, 1, lfs(ctx, CP_F32_M10));
        guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + STK_STRIP_DESC, 4, 0x16);
        {
            /* bottom bar: rectangle (0,480-bar height)-(640,480) */
            const f64 g4 = lfs(ctx, CP_F32_0), g3 = lfs(ctx, CP_F32_480), g2 = lfs(ctx, CP_F32_640);
            stfs(ctx, V + 0x00, g4);
            stfs(ctx, V + 0x04, fsubs(g3, lfs(ctx, self + CINE_BAR_HEIGHT)));
            g_w32(ctx, C + 0x00, g_u32(ctx, self + CINE_COLOR));
            stfs(ctx, V + 0x08, g2);
            stfs(ctx, V + 0x0c, fsubs(g3, lfs(ctx, self + CINE_BAR_HEIGHT)));
            g_w32(ctx, C + 0x04, g_u32(ctx, self + CINE_COLOR));
            stfs(ctx, V + 0x10, g2);
            stfs(ctx, V + 0x14, g3);
            g_w32(ctx, C + 0x08, g_u32(ctx, self + CINE_COLOR));
            stfs(ctx, V + 0x18, g4);
            stfs(ctx, V + 0x1c, g3);
            g_w32(ctx, C + 0x0c, g_u32(ctx, self + CINE_COLOR));
            setf(ctx, 1, lfs(ctx, CP_F32_M10));
            guest_call(ctx, K_Gfx_DrawColoredStrip2D, sp + STK_STRIP_DESC, 4, 0x16);
        }
        /* restore the screen shift */
        guest_call(ctx, K_Gx_ApplyScreenShift);
    }
    port_frame_leave(ctx, FRAME);
}
