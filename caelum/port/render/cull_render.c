/* cull_render.c - draft ports of two render functions that gate their drawing on a screen test.
 *
 *   0x802D04CC PSO3_TDrawCallbackHolder_Render   projects a world point and parks a UI object on it
 *   0x802D2184 PSO3_TCFigureEffect_Render        the card-figure wipe effect: a grid of quads
 *
 * SKIPPED (already ported): 0x800703C0 PSO3_TItemMagSub_Render (93 ins) exists as port_TItemMagSub_Render
 * in port/render/item.c (row in item.rows); a second port would only duplicate it.
 * For the record, its cull: PSO3_TItem_IsSphereOnScreen(owner + 0x2FC, 400.0, 20.0) must be nonzero
 * and the model (+0x24) present, otherwise NOTHING is drawn and nothing is cleared.
 *
 * NOTE on the task text: neither PSO3_TCFigureEffect_Render nor PSO3_TDrawCallbackHolder_Render calls
 * PSO3_TCFigureCreatureBase_IsOnScreen (0x800C5EA0); both use PSO3_Camera_ProjectAndTestFront
 * (0x8022841C) on a point instead. How each one uses the result is written in its doc comment.
 *
 * Addressing: r2 = 0x80587340 (float constant pool), r13 = 0x80581F20 (small data). The int -> float
 * conversions of the original go through the 2^52 double trick on the stack; the port keeps those
 * stack words (they are leftovers other code may read) with i2f_signed / i2f_unsigned.
 */
#include "port.h"

/* ---- callees (recompiled or ported game functions, reached through guest_call) ---- */
static const u32 K_Vec3_Copy                    = PSO3_Vec3_Copy_8000EF4C; /* (dst, src): copy 3 floats */
static const u32 K_sqrtf                        = PSO3_sqrtf_80015100; /* f1 = sqrt(f1) */
static const u32 K_Camera_ProjectAndTestFront   = PSO3_Camera_ProjectAndTestFront_8022841C; /* (vec3*): world -> screen in place; nonzero when in front of the camera */
static const u32 K_CardObj_SetXY18              = PSO3_CardObj_SetXY18_8024F2E0; /* (obj, f1 = x, f2 = y): obj +0x18 / +0x1C */
static const u32 K_Ae_SetF20                    = PSO3_Ae_SetF20_8024F264; /* (obj, f1): obj +0x20 */
static const u32 K_BattleUi_QueueFx12           = PSO3_BattleUi_QueueFx12_80226B48; /* (obj): queue the object for the battle UI */
static const u32 K_Gfx_ResetRenderStateForEffect = PSO3_Gfx_ResetRenderStateForEffect; /* (mode): fog off, Z reset, tex list, blend, 2D screen matrix  -- writes the GX pipe */
static const u32 K_Gx_ApplyBlendFogAlphaZ       = PSO3_Gx_ApplyBlendFogAlphaZ; /* (): blend src alpha, fog on, alpha/Z state              -- writes the GX pipe */
static const u32 K_TCFigureEffect_DrawQuad      = PSO3_TCFigureEffect_DrawQuad; /* (vec3* centre, f1 half-w, f2 half-h, argb)              -- draws */
static const u32 K_TCFigureEffect_DrawGradientQuad = PSO3_TCFigureEffect_DrawGradientQuad; /* (vec3* centre, f1 half-w, f2 half-h, argb)           -- draws */
static const u32 K_cvt_fp2unsigned              = SDK___cvt_fp2unsigned; /* (f1) -> r3 = (u32) f1, saturating */

/* ---- small helpers ---- */
static inline u32 f32_to_bits(f32 f) { union { f32 f; u32 u; } x; x.f = f; return x.u; }
static inline void put_f32(CPUState* ctx, u32 a, f32 v) { g_w32(ctx, a, f32_to_bits(v)); }
static inline void set_f(CPUState* ctx, int n, f32 v) { ctx->fpr[n] = (f64)v; ctx->ps1[n] = (f64)v; }

/* the original's `xoris r,n,0x8000; stw r,lo(sp); stw 0x43300000,hi(sp); lfd; fsubs bias` for a signed int:
 * the stack pair at `hi_at` (hi word, then the low word at hi_at + 4) keeps the 2^52 magic double, the
 * value is (f32)n */
static inline f32 i2f_signed(CPUState* ctx, u32 hi_at, s32 n) {
    g_w32(ctx, hi_at, 0x43300000u);
    g_w32(ctx, hi_at + 4, (u32)n ^ 0x80000000u);
    return (f32)n;
}
/* the same for an unsigned int (the low word is stored as is, bias 2^52 only) */
static inline f32 i2f_unsigned(CPUState* ctx, u32 hi_at, u32 n) {
    g_w32(ctx, hi_at, 0x43300000u);
    g_w32(ctx, hi_at + 4, n);
    return (f32)n;
}

/* fmadds: a * c + b with one rounding to single (the same helper the other render ports use) */
static inline f32 fmadds_f(CPUState* ctx, f32 a, f32 c, f32 b) {
    f64 r = 0;
    if (!ppc_fma(ctx, (f64)a, (f64)c, (f64)b, true, false, false, &r)) r = (f64)(f32)((f64)a * (f64)c + (f64)b);
    return (f32)r;
}

/* constant-pool floats (r2 - x), named by value */
#define POOL_F32_310_0 CONST_POOL(-0x34DC)  /* f32 310.0 */
#define POOL_F32_240_0 CONST_POOL(-0x34D8)  /* f32 240.0 */
#define POOL_F32_0_995 CONST_POOL(-0x34D4)  /* f32 0.995 */
#define POOL_F32_580_0 CONST_POOL(-0x34EC)  /* f32 580.0 */
#define POOL_F32_60_0 CONST_POOL(-0x34E8)  /* f32 60.0 */
#define POOL_F32_50_0 CONST_POOL(-0x34E4)  /* f32 50.0 */
#define POOL_F32_430_0 CONST_POOL(-0x34E0)  /* f32 430.0 */
#define POOL_F32_0_0 G_POOL_F32_0_0  /* f32 0.0 */
#define POOL_F32_320_0 G_POOL_F32_320_0  /* f32 320.0 */
#define POOL_F32_200_0 G_POOL_F32_200_0  /* f32 200.0 */
#define POOL_F32_0_98 G_POOL_F32_0_98  /* f32 0.98 */
#define POOL_F32_255_0 G_POOL_F32_255_0  /* f32 255.0 */
#define POOL_F32_10_0 CONST_POOL(-0x3550)  /* f32 10.0 */
#define POOL_F32_1_0 G_POOL_F32_1_0  /* f32 1.0 */
#define POOL_F32_0_99 CONST_POOL(-0x34FC)  /* f32 0.99 */
#define POOL_F32_0_5 G_POOL_F32_0_5  /* f32 0.5 */
#define POOL_F32_5_0 CONST_POOL(-0x34F8)  /* f32 5.0 */
/* sp slots used as scratch doubles for the int -> float conversions and fctiwz */
enum { FE_STK_CVT0 = 0x38, FE_STK_CVT1 = 0x40, FE_STK_CVT2 = 0x48, FE_STK_CVT3 = 0x50 };

/* ===================================================================================== */
/* PSO3_TDrawCallbackHolder_Render                                                        */
/* ===================================================================================== */

/* TDrawCallbackHolder field offsets */
enum {
    DCH_WORLD_POS   = 0x20,   /* vec3 float: world position the UI object follows */
    DCH_FIXED_X     = 0x2C,   /* float: fixed screen x, used when the world point is not on screen */
    DCH_FIXED_Y     = 0x30,   /* float: fixed screen y */
    DCH_FIXED_GATE  = 0x34,   /* float: the fixed fallback position is used only when this is >= 0.0 */
    DCH_DISABLED    = 0x3C,   /* int: nonzero = draw nothing */
    DCH_UI_OBJ      = 0x48    /* pointer: the 2D UI/card object that gets positioned and queued */
};
#define DCH_FRAME 0x20u
#define DCH_TMP   8u          /* sp + 8: vec3 scratch for the projected point */

/* queue the holder's UI object at screen (x, y): CardObj_SetXY18(x - 310, y - 240), Ae_SetF20(0.995),
 * BattleUi_QueueFx12 (the screen offsets 310 / 240 are r2-0x34DC / r2-0x34D8, the value 0.995 r2-0x34D4) */
static void dch_place(CPUState* ctx, u32 obj, f32 x, f32 y) {
    const f32 cx = g_f32(ctx, POOL_F32_310_0), cy = g_f32(ctx, POOL_F32_240_0);
    set_f(ctx, 1, (f32)(x - cx)); set_f(ctx, 2, (f32)(y - cy));
    guest_call(ctx, K_CardObj_SetXY18, obj);
    set_f(ctx, 1, g_f32(ctx, POOL_F32_0_995));
    guest_call(ctx, K_Ae_SetF20, obj);
    guest_call(ctx, K_BattleUi_QueueFx12, obj);
}

/* PSO3_TDrawCallbackHolder_Render(this) (original: 0x802D04CC, 70 instr): positions the holder's UI
 * object (+0x48) and queues it for the battle UI. It draws nothing itself (the queue draws later).
 *
 * ON-SCREEN TEST (where the gate is): the world point +0x20 is copied to a scratch vec3, projected in
 * place by Camera_ProjectAndTestFront. The point counts as on screen when the camera call returns
 * nonzero AND the projected screen position lies inside the HARD-CODED 640x480 box
 *     60.0 < x < 580.0  and  50.0 < y < 430.0     (r2-0x34E8, -0x34EC, -0x34E4, -0x34E0)
 * (a NaN fails). On screen: the object is placed at (x - 310, y - 240) with value 0.995 and queued.
 * Off screen (or behind the camera): if the holder's float +0x34 is >= 0.0 the object is placed at the
 * fixed screen position (+0x2C, +0x30) the same way and queued, otherwise nothing is queued. For
 * widescreen the 60..580 / 50..430 box and the 310 / 240 offsets are the numbers to change.
 * Does nothing when +0x3C != 0 or +0x48 == 0.
 * Host-side effects: BattleUi_QueueFx12 queues UI work (no GX call here). */
void port_TDrawCallbackHolder_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, DCH_FRAME);

    if (g_s32(ctx, self + DCH_DISABLED) == 0 && g_u32(ctx, self + DCH_UI_OBJ) != 0) {
        const u32 obj = g_u32(ctx, self + DCH_UI_OBJ);
        put_f32(ctx, sp + DCH_TMP + 0, g_f32(ctx, self + DCH_WORLD_POS + 0));
        put_f32(ctx, sp + DCH_TMP + 4, g_f32(ctx, self + DCH_WORLD_POS + 4));
        put_f32(ctx, sp + DCH_TMP + 8, g_f32(ctx, self + DCH_WORLD_POS + 8));
        int placed = 0;
        if (guest_call(ctx, K_Camera_ProjectAndTestFront, sp + DCH_TMP) != 0) {
            const f32 x = g_f32(ctx, sp + DCH_TMP + 0), y = g_f32(ctx, sp + DCH_TMP + 4);
            if (x < g_f32(ctx, POOL_F32_580_0) && x > g_f32(ctx, POOL_F32_60_0) &&
                y > g_f32(ctx, POOL_F32_50_0) && y < g_f32(ctx, POOL_F32_430_0)) {
                dch_place(ctx, obj, x, y);
                placed = 1;
            }
        }
        if (!placed && g_f32(ctx, self + DCH_FIXED_GATE) >= g_f32(ctx, POOL_F32_0_0))
            dch_place(ctx, obj, g_f32(ctx, self + DCH_FIXED_X), g_f32(ctx, self + DCH_FIXED_Y));
    }
    port_frame_leave(ctx, DCH_FRAME);
}

/* ===================================================================================== */
/* PSO3_TCFigureEffect_Render                                                             */
/* ===================================================================================== */

/* TCFigureEffect field offsets */
enum {
    FE_GRID_N     = 0x1C,   /* int: the effect is a N x N grid of quads */
    FE_STEPS      = 0x20,   /* int: number of animation steps the elapsed/duration ratio is scaled to */
    FE_DELAYS     = 0x24,   /* pointer to N*N delay bytes (NULL = the whole render is skipped) */
    FE_TIME       = 0x28,   /* u32: elapsed frames */
    FE_CENTRE     = 0x2C,   /* vec3 float: world position of the effect centre */
    FE_DURATION   = 0x38    /* int: total frames */
};
#define FE_FRAME 0xF0u
/* stack offsets inside the original's frame (vec3 scratch areas handed to callees) */
enum { FE_V_CELL2 = 0x08, FE_V_FADE = 0x14, FE_V_CELL1 = 0x20, FE_V_CENTRE = 0x2C };

/* small-data words: three function-local statics of the original with their init guards */
#define FE_STAT_THRESH        SMALL_DATA(-0x402C)   /* int, initial 100: age (steps) at which a cell is fully grown */
#define FE_STAT_THRESH_INIT   SMALL_DATA(-0x4028)   /* byte guard */
#define FE_STAT_GLOW_SCALE    SMALL_DATA(-0x4024)   /* float, initial 5.0 (r2-0x34F8) */
#define FE_STAT_GLOW_INIT     SMALL_DATA(-0x4020)   /* byte guard */
#define FE_STAT_GLOW_RGB      SMALL_DATA(-0x401C)   /* int, initial 0x0000FF00: colour of the second-pass cells */
#define FE_STAT_GLOW_RGB_INIT SMALL_DATA(-0x4018)   /* byte guard */
#define FE_CELL_SIZE          SMALL_DATA(-0x6958)   /* float 16.0: the pitch of a grid cell on screen */
#define FE_HALF_PITCH         SMALL_DATA(-0x695C)   /* float 8.0: half pitch (grid origin offset per cell) */
#define FE_QUAD_HALF_W        SMALL_DATA(-0x6954)   /* float 8.0: quad half width */
#define FE_QUAD_HALF_H        SMALL_DATA(-0x6950)   /* float 8.0: quad half height */

/* fctiwz exactly as the recompiler does it (FPSCR and all); stores the result double at store_at
 * (the original's stfd f0,0x50(r1)) and returns its low word */
static s32 fctiwz_trunc(CPUState* ctx, f32 v, u32 store_at) {
    u64 out = 0;
    if (!ppc_fctiw(ctx, (f64)v, true, &out)) out = 0;
    g_w32(ctx, store_at, (u32)(out >> 32));
    g_w32(ctx, store_at + 4, (u32)out);
    return (s32)(u32)out;
}

/* colour word: alpha = (u32)a (__cvt_fp2unsigned) in the top byte, white below */
static u32 white_with_alpha(CPUState* ctx, f32 a) {
    set_f(ctx, 1, a);
    return (guest_call(ctx, K_cvt_fp2unsigned) << 24) | 0x00FFFFFFu;
}

/* PSO3_TCFigureEffect_Render(this) (original: 0x802D2184, 369 instr): the card-figure appear/vanish
 * effect, drawn in 2D screen space as an N x N grid of 16-pixel quads around a screen centre.
 * Does nothing when the delay table (+0x24) is NULL.
 *
 * ON-SCREEN TEST (where the gate is): there is NO per-object cull. The effect centre (+0x2C, world)
 * is projected by Camera_ProjectAndTestFront; only when that succeeds the grid is centred on the
 * projected (x, y); when the point is behind the camera the grid is centred on the fixed screen
 * point (320, 200) (r2-0x352C / r2-0x3524) and STILL drawn. Nothing here skips drawing because the
 * effect is off screen; quads are skipped only by their age (below) and are never clipped against the
 * screen on the CPU side. 320 / 200 / 240 are hard-coded 640x480 values.
 *
 * Phases (delay bytes d[i] at +0x24, i = row * N + col, running index across the grid):
 *   step  k = trunc((u32)time / (s32)duration * steps), k = steps - 1 when k >= steps, then k mod steps
 *   pass 1 (render state mode 0): cell age a = k - d[i] - (i >> 1); a > 0 draws a white quad at
 *        (col*16 + cx - N*8, row*16 + cy - N*8, z 0.98), half size 8 x 8, alpha 255 * a / T while
 *        a < T (T = static threshold, 100), opaque white from then on.
 *   fade-out: while time > duration - 10 a quad covering the screen (centre 320 / 240, half size
 *        320 x 240, z 0.99) with alpha 255 * clamp((time - (duration - 10)) / 10, 0, 1).
 *   pass 2 (render state mode 1, after Gx_ApplyBlendFogAlphaZ): the same grid; cells with 0 < a + 30 < T
 *        get a gradient quad of the static glow colour (0xFF00, green) whose alpha and size follow a
 *        falloff with the distance of the cell from the grid centre (radius = hypot(N/2, N/2)).
 * The three function-local statics of the original (threshold 100, glow scale 5.0, glow colour
 * 0xFF00) are initialised on first use in the small-data area exactly as the original does.
 * Host-side effects: draws through DrawQuad / DrawGradientQuad and sets the GX render state
 * (Gfx_ResetRenderStateForEffect, Gx_ApplyBlendFogAlphaZ); loops over N*N cells (N = this+0x1C read
 * from guest memory each iteration: a corrupt N means a long loop). */
void port_TCFigureEffect_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FE_FRAME);

    if (g_u32(ctx, self + FE_DELAYS) == 0) { port_frame_leave(ctx, FE_FRAME); return; }

    /* ---- which animation step are we in ---- */
    const u32 elapsed = g_u32(ctx, self + FE_TIME);
    const s32 steps = g_s32(ctx, self + FE_STEPS);
    const s32 dur = g_s32(ctx, self + FE_DURATION);
    const f32 f_time = i2f_unsigned(ctx, sp + FE_STK_CVT0, elapsed);
    const f32 f_dur = i2f_signed(ctx, sp + FE_STK_CVT1, dur);
    const f32 f_steps = i2f_signed(ctx, sp + FE_STK_CVT2, steps);
    const f32 ratio = (f32)(f_time / f_dur);
    s32 step = fctiwz_trunc(ctx, (f32)(ratio * f_steps), sp + FE_STK_CVT3);
    if (!(step < steps)) step = steps - 1;
    const s32 cur = step - port_div(step, steps) * steps;           /* step mod steps (divw, mullw, subf) */

    /* ---- the screen centre of the grid ---- */
    f32 cx = g_f32(ctx, POOL_F32_320_0), cy = g_f32(ctx, POOL_F32_200_0);  /* 320, 200 when the centre is not projectable */
    guest_call(ctx, K_Vec3_Copy, sp + FE_V_CENTRE, self + FE_CENTRE);
    if (guest_call(ctx, K_Camera_ProjectAndTestFront, sp + FE_V_CENTRE) != 0) {
        cx = g_f32(ctx, sp + FE_V_CENTRE + 0);
        cy = g_f32(ctx, sp + FE_V_CENTRE + 4);
    }

    if ((s32)(s8)g_u8(ctx, FE_STAT_THRESH_INIT) == 0) {              /* static int threshold = 100 */
        g_w32(ctx, FE_STAT_THRESH, 100);
        g_w8(ctx, FE_STAT_THRESH_INIT, 1);
    }

    /* grid origin: -N * 8 (half the grid width, 16 px per cell) from the centre */
    const s32 n0 = g_s32(ctx, self + FE_GRID_N);
    const f32 half_pitch = g_f32(ctx, FE_HALF_PITCH);
    const f32 origin = (f32)(i2f_signed(ctx, sp + FE_STK_CVT3, -n0) * half_pitch);

    /* ---- pass 1: white cells ---- */
    guest_call(ctx, K_Gfx_ResetRenderStateForEffect, 0);
    const f32 left = (f32)(cx + origin), top = (f32)(cy + origin);
    {
        s32 idx = 0;
        for (s32 row = 0; row < g_s32(ctx, self + FE_GRID_N); row++) {
            for (s32 col = 0; col < g_s32(ctx, self + FE_GRID_N); col++, idx++) {
                const u32 delays = g_u32(ctx, self + FE_DELAYS);
                const s32 thresh = g_s32(ctx, FE_STAT_THRESH);
                const s32 age = (cur - (s32)g_u8(ctx, delays + (u32)idx)) - (idx >> 1);
                if (!(age > 0)) continue;
                const f32 pitch = g_f32(ctx, FE_CELL_SIZE);
                const f32 fx = i2f_signed(ctx, sp + FE_STK_CVT3, col), fy = i2f_signed(ctx, sp + FE_STK_CVT2, row);
                put_f32(ctx, sp + FE_V_CELL1 + 8, g_f32(ctx, POOL_F32_0_98));            /* z = 0.98 */
                put_f32(ctx, sp + FE_V_CELL1 + 0, (f32)((f32)(fx * pitch) + left));
                put_f32(ctx, sp + FE_V_CELL1 + 4, (f32)((f32)(fy * pitch) + top));
                if (age < thresh) {                                                   /* still growing: alpha = 255 * age / threshold */
                    const f32 f_age = i2f_signed(ctx, sp + FE_STK_CVT3, age);
                    const f32 f_th = i2f_signed(ctx, sp + FE_STK_CVT2, thresh);
                    const f32 alpha = (f32)(g_f32(ctx, POOL_F32_255_0) * (f32)(f_age / f_th));
                    const u32 argb = white_with_alpha(ctx, alpha);
                    set_f(ctx, 1, g_f32(ctx, FE_QUAD_HALF_W)); set_f(ctx, 2, g_f32(ctx, FE_QUAD_HALF_H));
                    guest_call(ctx, K_TCFigureEffect_DrawQuad, sp + FE_V_CELL1, argb);
                } else {                                                              /* fully grown: opaque white */
                    set_f(ctx, 1, g_f32(ctx, FE_QUAD_HALF_W)); set_f(ctx, 2, g_f32(ctx, FE_QUAD_HALF_H));
                    guest_call(ctx, K_TCFigureEffect_DrawQuad, sp + FE_V_CELL1, 0xFFFFFFFFu);
                }
            }
        }
    }

    /* ---- the fade-out to white over the last 10 frames: a quad covering the 640x480 screen ---- */
    {
        const u32 time2 = g_u32(ctx, self + FE_TIME);
        const u32 start = g_u32(ctx, self + FE_DURATION) - 10u;
        if (time2 > start) {
            const f32 f_over = i2f_unsigned(ctx, sp + FE_STK_CVT3, time2 - start);
            f32 t = (f32)(f_over / g_f32(ctx, POOL_F32_10_0));                          /* / 10.0 */
            if (t < g_f32(ctx, POOL_F32_0_0)) t = g_f32(ctx, POOL_F32_0_0);            /* clamp 0.0 .. 1.0 */
            if (t > g_f32(ctx, POOL_F32_1_0)) t = g_f32(ctx, POOL_F32_1_0);
            const f32 alpha = (f32)(g_f32(ctx, POOL_F32_255_0) * t);
            put_f32(ctx, sp + FE_V_FADE + 0, g_f32(ctx, POOL_F32_320_0));               /* centre 320, 240, z 0.99 */
            put_f32(ctx, sp + FE_V_FADE + 4, g_f32(ctx, POOL_F32_240_0));
            put_f32(ctx, sp + FE_V_FADE + 8, g_f32(ctx, POOL_F32_0_99));
            const u32 argb = white_with_alpha(ctx, alpha);
            set_f(ctx, 1, g_f32(ctx, POOL_F32_320_0)); set_f(ctx, 2, g_f32(ctx, POOL_F32_240_0));
            guest_call(ctx, K_TCFigureEffect_DrawQuad, sp + FE_V_FADE, argb);
        }
    }

    /* ---- pass 2: the glowing rim ---- */
    guest_call(ctx, K_Gx_ApplyBlendFogAlphaZ);
    guest_call(ctx, K_Gfx_ResetRenderStateForEffect, 1);
    {
        const s32 n = g_s32(ctx, self + FE_GRID_N);
        const f32 half_a = (f32)(i2f_signed(ctx, sp + FE_STK_CVT2, n) * g_f32(ctx, POOL_F32_0_5));   /* N / 2 (f25) */
        const f32 half_b = (f32)(i2f_signed(ctx, sp + FE_STK_CVT3, n) * g_f32(ctx, POOL_F32_0_5));   /* N / 2 (f26) */
        const f32 sq = (f32)(half_a * half_a);
        set_f(ctx, 1, fmadds_f(ctx, half_b, half_b, sq));
        guest_call(ctx, K_sqrtf);
        const f32 radius = (f32)ctx->fpr[1];                                                 /* grid centre to corner */

        s32 idx = 0;
        for (s32 row = 0; row < g_s32(ctx, self + FE_GRID_N); row++) {
            const f32 dy = (f32)(i2f_signed(ctx, sp + FE_STK_CVT3, row) - half_a);                  /* row - N/2 */
            for (s32 col = 0; col < g_s32(ctx, self + FE_GRID_N); col++, idx++) {
                const u32 delays = g_u32(ctx, self + FE_DELAYS);
                const s32 thresh = g_s32(ctx, FE_STAT_THRESH);
                const s32 age = ((cur - (s32)g_u8(ctx, delays + (u32)idx)) - (idx >> 1)) + 30;
                if (!(age > 0)) continue;
                const f32 pitch = g_f32(ctx, FE_CELL_SIZE);
                const f32 fx = i2f_signed(ctx, sp + FE_STK_CVT3, col), fy = i2f_signed(ctx, sp + FE_STK_CVT2, row);
                put_f32(ctx, sp + FE_V_CELL2 + 8, g_f32(ctx, POOL_F32_0_98));              /* z = 0.98 */
                put_f32(ctx, sp + FE_V_CELL2 + 0, (f32)((f32)(fx * pitch) + left));
                put_f32(ctx, sp + FE_V_CELL2 + 4, (f32)((f32)(fy * pitch) + top));
                if (!(age < thresh)) continue;                                           /* only cells in their rim phase */

                const f32 f_age = i2f_signed(ctx, sp + FE_STK_CVT3, age);
                const f32 f_th = i2f_signed(ctx, sp + FE_STK_CVT2, thresh);
                const f32 sq_y = (f32)(dy * dy);
                f32 grow = (f32)(f_age / f_th);                                          /* 0..1 over the phase */
                const f32 f_col = i2f_signed(ctx, sp + FE_STK_CVT1, col);
                const f32 dx = (f32)(f_col - half_b);                                    /* col - N/2 */
                set_f(ctx, 1, fmadds_f(ctx, dx, dx, sq_y));
                guest_call(ctx, K_sqrtf);
                f32 fall = (f32)(g_f32(ctx, POOL_F32_1_0) - (f32)((f32)ctx->fpr[1] / radius)); /* 1 - dist / radius */
                if (fall > g_f32(ctx, POOL_F32_1_0)) fall = g_f32(ctx, POOL_F32_1_0);       /* clamp 0.0 .. 1.0 */
                if (fall < g_f32(ctx, POOL_F32_0_0)) fall = g_f32(ctx, POOL_F32_0_0);
                fall = (f32)(fall * fall);
                grow = (f32)(grow * fall);
                if (grow > g_f32(ctx, POOL_F32_1_0)) grow = g_f32(ctx, POOL_F32_1_0);

                if ((s32)(s8)g_u8(ctx, FE_STAT_GLOW_INIT) == 0) {                         /* static float glow scale = 5.0 */
                    const f32 five = g_f32(ctx, POOL_F32_5_0);
                    g_w8(ctx, FE_STAT_GLOW_INIT, 1);
                    put_f32(ctx, FE_STAT_GLOW_SCALE, five);
                }
                const f32 inv = (f32)(g_f32(ctx, POOL_F32_1_0) - grow);
                const f32 glow = g_f32(ctx, FE_STAT_GLOW_SCALE);
                const f32 a255 = (f32)(g_f32(ctx, POOL_F32_255_0) * grow);
                const f32 size_add = (f32)(inv * glow);                                   /* quad grows by (1 - grow) * 5 */
                set_f(ctx, 1, a255);
                const u32 alpha_byte = guest_call(ctx, K_cvt_fp2unsigned);
                if ((s32)(s8)g_u8(ctx, FE_STAT_GLOW_RGB_INIT) == 0) {                     /* static int glow colour = 0xFF00 */
                    g_w8(ctx, FE_STAT_GLOW_RGB_INIT, 1);
                    g_w32(ctx, FE_STAT_GLOW_RGB, 0x10000u - 0x100u);
                }
                const u32 argb = g_u32(ctx, FE_STAT_GLOW_RGB) | (alpha_byte << 24);
                set_f(ctx, 1, (f32)(g_f32(ctx, FE_QUAD_HALF_W) + size_add));
                set_f(ctx, 2, (f32)(g_f32(ctx, FE_QUAD_HALF_H) + size_add));
                guest_call(ctx, K_TCFigureEffect_DrawGradientQuad, sp + FE_V_CELL2, argb);
            }
        }
    }
    guest_call(ctx, K_Gx_ApplyBlendFogAlphaZ);
    port_frame_leave(ctx, FE_FRAME);
}
