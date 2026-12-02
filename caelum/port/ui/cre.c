/* cre.c - readable ports of PSO Ep.III staff-roll / credits screen functions
 *
 * Areas covered: the scene-27 staff-roll scene (per-frame tick, exit), the staff-roll text card
 * (render: draws the credit lines and measures their wrapped height), the rotating emblem card
 * (draw, render gate), the movie-card "finished or aborted" test, the shared tutorial-window frame
 * helper with its UI-layout setup (TestFlag1 + thunk), the wrapped-text height measurer and the
 * AE-layer render thunk.
 *
 * NOT ported: 0x802BE7D4 PSO3_TMovieCard_Update (69 ins).  It is a blocking per-frame loop that
 * runs the whole movie-card playback until the movie finishes or is aborted; it must stay the
 * recompiled original.
 *
 * Everything is written against guest memory (big-endian, by guest address); rules are in port.h.
 * Addressing: r13 = 0x80581F20 (small data) -> SMALL_DATA(off); r2 = 0x80587340 (float pool) -> CONST_POOL(off).
 */
#include "port.h"
#include "layout.h"

/* ---- float helpers: the recompiler's own semantics, on register values (doubles) ---- */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }
static f64 lfd(CPUState* c, u32 a) {                        /* lfd: a 64-bit double at a */
    union { u64 u; f64 f; } x; x.u = ((u64)g_u32(c, a) << 32) | g_u32(c, a + 4); return x.f;
}
static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }
static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }       /* a single argument */
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }
static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }
static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }
static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}
static f64 fnmsubs(CPUState* c, f64 a, f64 m, f64 b) {         /* -(a * m - b) */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, true, true, &r)) r = (f64)(f32)(-(a * m - b));
    return r;
}
/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("cre: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* ---- callee addresses ---- */
static const u32 K_Text_IsSjisLead        = PSO3_Text_IsSjisLead;   /* (byte) -> 1 for a Shift-JIS lead byte */
static const u32 K_SJIS_ToGlyphIndex      = PSO3_SJIS_ToGlyphIndex_800A2700;   /* (sjis code) -> glyph index */
static const u32 K_Text_GetCharWidthClass = PSO3_Text_GetCharWidthClass_800A2678;   /* (glyph index) -> width in the low byte */
static const u32 K_Nj_ApplyViewport       = PSO3_Nj_ApplyViewport_8038B558;
static const u32 K_Pad_Update             = PSO3_Pad_Update_800C97E8;
static const u32 K_Input_UpdateFrame      = PSO3_Input_UpdateFrame_800C9790;
static const u32 K_ObjList_PreUpdate_Stub = PSO3_ObjList_PreUpdate_Stub_80133498;   /* (objlist) */
static const u32 K_Task_UpdateWithLayerMask = PSO3_Task_UpdateWithLayerMask_80133E70; /* (objlist) */
static const u32 K_ObjList_Draw           = PSO3_ObjList_Draw_80133834;   /* (objlist) */
static const u32 K_ObjList_Present        = PSO3_ObjList_Present_80133440;   /* (objlist) */
static const u32 K_FileServer_AsyncReadUpdate = PSO3_FileServer_AsyncReadUpdate_8004DBB0;
static const u32 K_Sound_FrameUpdate      = PSO3_Sound_FrameUpdate_80130860;
static const u32 K_Disc_PollError         = PSO3_Disc_PollError_800C96DC;
static const u32 K_Scene_ReturnToSaved    = PSO3_Scene_ReturnToSaved;
static const u32 K_Loader_WaitIdleThenIsReady = PSO3_Loader_WaitIdleThenIsReady_8004D418;
static const u32 K_Scene_Request          = PSO3_Scene_Request_8000EA98;   /* (scene id) */
static const u32 K_Frame_End              = PSO3_Frame_End_800FC81C;
static const u32 K_ObjLayers_DeleteAllChildren = PSO3_ObjLayers_DeleteAllChildren;   /* (objlist) */
static const u32 K_InitTable_RunReverse   = PSO3_InitTable_RunReverse;   /* (table, byte size) */
static const u32 K_TutorialWindow_DrawFrame = PSO3_TutorialWindow_DrawFrame;
static const u32 K_Obj_SetVec3C           = PSO3_Obj_SetVec3C;   /* (obj, f1..f4) */
static const u32 K_UI_SetPending4F98      = PSO3_UI_SetPending4F98_801599CC;   /* (obj, f1, f2, r4, r5) */
static const u32 K_Font_DrawText          = PSO3_Font_DrawText_8015961C;   /* (pos*, str, -1, 0, f1, f2) */
static const u32 K_Text_MeasureWrappedHeight = PSO3_Text_MeasureWrappedHeight;
static const u32 K_CardObj_SetXY18        = PSO3_CardObj_SetXY18_8024F2E0;   /* (obj, f1 = x, f2 = y) */
static const u32 K_AeFlags4_ClearE0       = PSO3_AeFlags4_ClearE0;
static const u32 K_CardObjFlags_Set20     = PSO3_CardObjFlags_Set20_8024F244;
static const u32 K_UiLayout_TestFlag1     = PSO3_UiLayout_TestFlag1;
static const u32 K_UiLayout_GetFlag1      = PSO3_UiLayout_GetFlag1;
static const u32 K_Global_Get4fbc         = PSO3_Global_Get4fbc;
static const u32 K_Vec2_Add               = PSO3_Vec2_Add;   /* (dst vec2*, src) */
static const u32 K_UiLayout_TestFlag1_Thunk = PSO3_UiLayout_TestFlag1_Thunk;
static const u32 K_Pad_RecalibrateOnReconnect = PSO3_Pad_RecalibrateOnReconnect_800C9074;
static const u32 K_TMovie_IsPlaybackFinished = PSO3_TMovie_IsPlaybackFinished;
static const u32 K_Gfx_ResetZState        = PSO3_Gfx_ResetZState_8009EFB0;
static const u32 K_Nj_SetModel            = PSO3_Nj_SetModel_8009EDC8;
static const u32 K_Nj_SetupLight          = PSO3_Nj_SetupLight;   /* (this) */
static const u32 K_Nj_PushMatrixFrom      = PSO3_Nj_PushMatrixFrom_80387E78;
static const u32 K_Nj_UnitMatrix          = PSO3_Nj_UnitMatrix_80387358;
static const u32 K_Nj_Fn803847F8          = 0x803847F8u;   /* (ptr) unnamed */
static const u32 K_Nj_Fn80384BB4          = 0x80384BB4u;   /* (r3, f1, f2, f3) unnamed */
static const u32 K_Nj_TranslateM          = PSO3_Nj_TranslateM_80387CA8;   /* (matrix or 0, f1..f3) */
static const u32 K_Nj_SetConstantMaterial = PSO3_Nj_SetConstantMaterial_8038D528;   /* (rgba float4*) */
static const u32 K_Nj_RotateY             = PSO3_Nj_RotateY_80387898;   /* (matrix or 0, angle) */
static const u32 K_GXSetBlendMode         = SDK_GXSetBlendMode;
static const u32 K_BinModel_GetEntryAux0C = PSO3_BinModel_GetEntryAux0C_8001B69C;   /* (model, index) */
static const u32 K_BinModel_GetEntry      = PSO3_BinModel_GetEntry_8001B6B0;   /* (model, index) */
static const u32 K_Nj_SetTexList          = PSO3_Nj_SetTexList_80388E20;
static const u32 K_Nj_DrawObject          = PSO3_Nj_DrawObject_80389B50;
static const u32 K_Nj_PopMatrixN          = PSO3_Nj_PopMatrixN_80387EE0;
static const u32 K_StaffRollEmblem_Draw   = PSO3_TCardStaffRollEmblem_Draw;

/* ---- fixed guest addresses ---- */
static const u32 K_ObjList          = G_GAME_SPECIALCAM_OBJ;   /* the scene's object list (layers) */
static const u32 K_InitTable        = G_INIT_TABLE;   /* the init-function table the exit runs in reverse */
static const u32 K_NjLightBlock     = G_NJ_LIGHT_BLOCK;   /* the global block handed to Fn803847F8 / Fn80384BB4 */
static const u32 K_TextBiasDouble   = G_TEXT_BIAS_DOUBLE;   /* pool double 2^52 (int-to-float bias) */
static const u32 K_TextOrigin       = G_TEXT_ORIGIN;   /* 8 bytes: initial draw position copied to the stack */
static const u32 K_EmblemColor      = G_EMBLEM_COLOR;   /* 16-byte colour; word 0 is kept, words 1..3 replaced by the fade */
static const u32 K_FrameVecA        = G_FRAME_VEC_A;   /* three 8-byte (vec2) blocks copied by DrawFrame */
static const u32 K_FrameVecB        = G_FRAME_VEC_B;
static const u32 K_FrameVecC        = G_FRAME_VEC_C;

/* ---- names for pool constants, small-data slots and object offsets ---- */
#define POOL_F32_0_0        (-0x60b8)   /* f32 0.0 */
#define POOL_LAYOUT_MARGIN_X (-0x60b4)  /* f32 4.0: layout margin x (non-small) */
#define POOL_LAYOUT_MARGIN_Y (-0x60b0)  /* f32 10.0: layout margin y (non-small) */
#define POOL_F32_0_5        (-0x60ac)   /* f32 0.5 */
#define POOL_SCREEN_WIDTH   (-0x60a8)   /* f32 640.0: screen width, for mirroring the anchor x */
#define POOL_F32_2_0        (-0x60a4)   /* f32 2.0 */
#define POOL_FRAME_DEPTH    (-0x3b1c)   /* f32 0.8: depth (f1) of the tutorial frame */
#define POOL_ROLL_FILL_X    (-0x36c4)   /* f32 0.8: first argument of UI_SetPending4F98 */
#define POOL_ROLL_FILL_Y    (-0x36c0)   /* f32 1000.0: second argument of UI_SetPending4F98 */
#define POOL_ROLL_TEXT_SCALE (-0x36bc)  /* f32 10000.0: f1 of Font_DrawText */
#define POOL_EMBLEM_LIGHT_A (-0x36f8)   /* f32 1.1333: f1 of Nj_Fn80384BB4 */
#define POOL_F32_1_0        (-0x36f4)   /* f32 1.0 */
#define POOL_EMBLEM_LIGHT_C (-0x36f0)   /* f32 21000.0: f3 of Nj_Fn80384BB4 */
#define POOL_F32_0_0_B      (-0x36ec)   /* f32 0.0 (fade maximum, initial statics) */
#define POOL_F32_NEG_1_0    (-0x36e8)   /* f32 -1.0 (fade minimum) */
#define POOL_EMBLEM_SPIN_DEFAULT (-0x36e4)  /* f32 24.0: initial value of the spin-speed static */
#define POOL_ANGLE_PER_DEG  (-0x36e0)   /* f32 182.0444 = 65536/360: angle units per degree */

/* function-local statics of TCardStaffRollEmblem_Draw (value slot, then a guard byte) */
#define SD_EMBLEM_TX        (-0x4100)   /* f32 static: translate x */
#define SD_EMBLEM_TX_GUARD  (-0x40fc)
#define SD_EMBLEM_TY        (-0x40f8)   /* f32 static: translate y */
#define SD_EMBLEM_TY_GUARD  (-0x40f4)
#define SD_EMBLEM_TZ        (-0x40f0)   /* f32 static: translate z */
#define SD_EMBLEM_TZ_GUARD  (-0x40ec)
#define SD_EMBLEM_SPIN      (-0x40e8)   /* f32 static: spin speed */
#define SD_EMBLEM_SPIN_GUARD (-0x40e4)
#define SD_UI_LAYOUT        (-0x4fa0)   /* -> the global UI layout object */
#define SD_SCENE_RETURN_FLAG (-0x3978)  /* s8: nonzero = return to the saved scene */

/* UI layout record (see port_UiLayout_TestFlag1) */
enum {
    UILAYOUT_TOPLEFT_X = 0x00, UILAYOUT_TOPLEFT_Y = 0x04,
    UILAYOUT_SIZE_X = 0x08, UILAYOUT_SIZE_Y = 0x0C,
    UILAYOUT_INNER_X = 0x10, UILAYOUT_INNER_Y = 0x14, UILAYOUT_INNER_W = 0x18, UILAYOUT_INNER_H = 0x1C,
    UILAYOUT_ANCHOR_X = 0x20, UILAYOUT_ANCHOR_Y = 0x24,
    UILAYOUT_SCALE_X = 0x28, UILAYOUT_SCALE_Y = 0x2C,
    UILAYOUT_ZERO = 0x30, UILAYOUT_MINUS_ONE = 0x34, UILAYOUT_DEPTH = 0x38,
    UILAYOUT_OUTER_X0 = 0x3C, UILAYOUT_OUTER_Y0 = 0x40, UILAYOUT_OUTER_X1 = 0x44, UILAYOUT_OUTER_Y1 = 0x48
};
/* UiLayout_TestFlag1 flag bits */
#define UILAYOUT_FLAG_SMALL_MARGINS 0x800u
#define UILAYOUT_FLAG_IGNORE_SCALE  0x4000u
#define UILAYOUT_FLAG_GLOBAL_OFFSET 0x8000u
#define UILAYOUT_FLAG_MIRROR_X      0x10000u

/* TCardStaffRollText object */
enum {
    SROLL_SCROLL_POS = 0x1C, SROLL_X = 0x28, SROLL_Y = 0x2C, SROLL_LINE_ADVANCE = 0x24,
    SROLL_TOP = 0x20, SROLL_WIDTH = 0x30, SROLL_HEIGHT = 0x34,
    SROLL_LINES = 0x38, SROLL_LINE_COUNT = 0x100, SROLL_HIDDEN = 0x108,
    SROLL_SHOW_THRESHOLD = 0x10C, SROLL_AE = 0x114
};
/* TCardStaffRollEmblem object */
enum { EMBLEM_STATE = 0x1C, EMBLEM_MODEL = 0x20, EMBLEM_ROTATION = 0x24, EMBLEM_FADE = 0x34 };
#define NJ_RENDER_MODE_FLAG_20 0x20u   /* bit set in the render-mode global while the emblem draws */
/* TMovieCard object */
enum { MOVIECARD_MOVIE = 0x20 };

/* =====================================================================================
 *  Text measuring
 * ===================================================================================== */

/* PSO3_Text_MeasureWrappedHeight(str, maxWidth, lineAdvance) (original: 0x80293918, 64 ins):
 * the pixel height of a Shift-JIS string drawn with character-level wrapping.  Starts at 0x14; a
 * newline (0x0A) adds lineAdvance + 0x14 and resets the line width; the escape "\t C <digit>"
 * (tab, 'C', '0'..'9') is skipped; every other character adds its glyph width class to the line
 * width and when the width exceeds maxWidth (unsigned) a wrap adds lineAdvance + 0x14 and restarts
 * the line with that character's width.  A null string gives 0.  Returns the height. */
void port_Text_MeasureWrappedHeight(CPUState* ctx) {
    u32 p = ctx->gpr[3];                 /* read pointer into the string */
    const u32 maxWidth = ctx->gpr[4];
    const u32 lineAdvance = ctx->gpr[5];
    if (p == 0) { ctx->gpr[3] = 0; return; }

    u32 height = 0x14;
    u32 width = 0;
    while (g_u8(ctx, p) != 0) {
        u32 hi = g_u8(ctx, p);            /* the character (first byte) */
        p++;
        if (hi == 9 && g_u8(ctx, p) == 0x43 && g_u8(ctx, p + 1) >= 0x30 && g_u8(ctx, p + 1) <= 0x39) {
            p += 2;                       /* colour escape: skip "C<digit>" */
            continue;
        }
        if (hi == 0x0A) {
            height += lineAdvance;
            width = 0;
            height += 0x14;
            continue;
        }
        u32 lo;
        if (guest_call(ctx, K_Text_IsSjisLead, hi) != 0) {
            lo = g_u8(ctx, p);            /* two-byte character: second byte */
            p++;
        } else {
            lo = hi;
            hi = 0;
        }
        const u32 code = (lo & 0xFFu) | ((hi & 0xFFu) << 8);
        const u32 glyph = guest_call(ctx, K_SJIS_ToGlyphIndex, code);
        const u32 w = guest_call(ctx, K_Text_GetCharWidthClass, glyph) & 0xFFu;
        width += w;
        if (width > maxWidth) {
            height += lineAdvance;
            width = w;
            height += 0x14;
        }
    }
    ctx->gpr[3] = height;
}

/* =====================================================================================
 *  Staff-roll scene (scene 27)
 * ===================================================================================== */

/* PSO3_Scene27_StaffRoll_Tick() (original: 0x80316BEC, 37 ins): one frame of the staff-roll scene:
 * viewport, pad / keyboard input, the object list's update / draw / present, file-server and sound
 * ticks; a disc error (or the small-data flag at r13-0x3978) returns to the saved scene; when the
 * loader is idle and ready it requests scene 0; then ends the frame. */
void port_Scene27_StaffRoll_Tick(CPUState* ctx) {
    /* set up viewport and read input */
    guest_call(ctx, K_Nj_ApplyViewport);
    guest_call(ctx, K_Pad_Update);
    guest_call(ctx, K_Input_UpdateFrame);
    /* update, draw and present the scene's object list */
    guest_call(ctx, K_ObjList_PreUpdate_Stub, K_ObjList);
    guest_call(ctx, K_Task_UpdateWithLayerMask, K_ObjList);
    guest_call(ctx, K_ObjList_Draw, K_ObjList);
    guest_call(ctx, K_ObjList_Present, K_ObjList);
    /* background services */
    guest_call(ctx, K_FileServer_AsyncReadUpdate);
    guest_call(ctx, K_Sound_FrameUpdate);
    /* disc error or return flag: back to the saved scene */
    const u32 err = guest_call(ctx, K_Disc_PollError);
    if ((s8)err != 0 || g_s8(ctx, SMALL_DATA(SD_SCENE_RETURN_FLAG)) != 0)
        guest_call(ctx, K_Scene_ReturnToSaved);
    /* loader idle and ready: leave for scene 0 */
    if (guest_call(ctx, K_Loader_WaitIdleThenIsReady) != 0)
        guest_call(ctx, K_Scene_Request, 0);
    ctx->gpr[3] = guest_call(ctx, K_Frame_End);
}

/* PSO3_Scene27_StaffRoll_Exit() (original: 0x80316BB0, 15 ins): leaves the staff-roll scene:
 * deletes all children of the object list, runs the 0x20-byte init table in reverse (teardown),
 * ends the frame. */
void port_Scene27_StaffRoll_Exit(CPUState* ctx) {
    /* tear down: delete the layers, then run the init table backwards */
    guest_call(ctx, K_ObjLayers_DeleteAllChildren, K_ObjList);
    guest_call(ctx, K_InitTable_RunReverse, K_InitTable, 0x20);
    ctx->gpr[3] = guest_call(ctx, K_Frame_End);
}

/* =====================================================================================
 *  UI layout / tutorial window frame
 * ===================================================================================== */

/* PSO3_UiLayout_TestFlag1(layout, origin*, size*, sizeScale*, flags, f1 = depth) (original:
 * 0x80158B28, 119 ins): fills a UI layout record from its placement arguments.  Fields written:
 *   +0x08/0x0C  size (copied from `size`)        +0x28/0x2C  scale (copied from `sizeScale`)
 *   +0x20/0x24  anchor = origin + 0.5*size (*scale unless flags & 0x4000)
 *   +0x30 = 0, +0x34 = -1, +0x38 = f1
 *   +0x00/0x04  top-left = anchor - 0.5*size (anchor optionally shifted by the global 0x4fbc offset)
 *   +0x10..0x1C inner rect, +0x3C..0x48 outer rect (inset by the margins mx / my)
 * flags: 0x800 = small margins; 0x4000 = anchor ignores the scale; 0x8000 = apply the global
 * offset (if UiLayout_GetFlag1); 0x10000 = mirror the anchor x instead of adding the offset.
 * Returns the global at r13-0x4fa0. */
void port_UiLayout_TestFlag1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 aOrigin = ctx->gpr[4];
    const u32 aSize = ctx->gpr[5];
    const u32 aScale = ctx->gpr[6];
    const u32 flags = ctx->gpr[7];
    const f64 depth = ctx->fpr[1];

    /* margins: 0 when small, else 4.0 x 10.0 */
    f64 mx, my;                                      /* f31, f30: margins */
    if (flags & UILAYOUT_FLAG_SMALL_MARGINS) { mx = lfs(ctx, CONST_POOL(POOL_F32_0_0)); my = mx; }
    else { mx = lfs(ctx, CONST_POOL(POOL_LAYOUT_MARGIN_X)); my = lfs(ctx, CONST_POOL(POOL_LAYOUT_MARGIN_Y)); }

    /* copy size and scale from the arguments */
    stfs(ctx, self + UILAYOUT_SIZE_X, lfs(ctx, aSize + 0));
    stfs(ctx, self + UILAYOUT_SIZE_Y, lfs(ctx, aSize + 4));
    stfs(ctx, self + UILAYOUT_SCALE_X, lfs(ctx, aScale + 0));
    stfs(ctx, self + UILAYOUT_SCALE_Y, lfs(ctx, aScale + 4));

    /* anchor = origin + 0.5 * size (times the scale unless ignored) */
    if (flags & UILAYOUT_FLAG_IGNORE_SCALE) {
        const f64 half = lfs(ctx, CONST_POOL(POOL_F32_0_5));
        stfs(ctx, self + UILAYOUT_ANCHOR_X, fmadds(ctx, half, lfs(ctx, self + UILAYOUT_SIZE_X), lfs(ctx, aOrigin + 0)));
        stfs(ctx, self + UILAYOUT_ANCHOR_Y, fmadds(ctx, half, lfs(ctx, self + UILAYOUT_SIZE_Y), lfs(ctx, aOrigin + 4)));
    } else {
        const f64 half = lfs(ctx, CONST_POOL(POOL_F32_0_5));
        const f64 hx = fmuls(half, lfs(ctx, self + UILAYOUT_SIZE_X));
        stfs(ctx, self + UILAYOUT_ANCHOR_X, fmadds(ctx, hx, lfs(ctx, self + UILAYOUT_SCALE_X), lfs(ctx, aOrigin + 0)));
        const f64 hy = fmuls(half, lfs(ctx, self + UILAYOUT_SIZE_Y));
        stfs(ctx, self + UILAYOUT_ANCHOR_Y, fmadds(ctx, hy, lfs(ctx, self + UILAYOUT_SCALE_Y), lfs(ctx, aOrigin + 4)));
    }
    /* constant fields and the depth */
    g_w32(ctx, self + UILAYOUT_ZERO, 0);
    g_w32(ctx, self + UILAYOUT_MINUS_ONE, 0xFFFFFFFFu);
    stfs(ctx, self + UILAYOUT_DEPTH, depth);

    /* optionally shift or mirror the anchor by the global offset */
    if (flags & UILAYOUT_FLAG_GLOBAL_OFFSET) {
        if (guest_call(ctx, K_UiLayout_GetFlag1) != 0) {
            const u32 off = guest_call(ctx, K_Global_Get4fbc);
            if (flags & UILAYOUT_FLAG_MIRROR_X)
                stfs(ctx, self + UILAYOUT_ANCHOR_X, fsubs(lfs(ctx, CONST_POOL(POOL_SCREEN_WIDTH)), lfs(ctx, self + UILAYOUT_ANCHOR_X)));
            else
                guest_call(ctx, K_Vec2_Add, self + UILAYOUT_ANCHOR_X, off);
        }
    }
    /* derive top-left, inner rect and outer rect from anchor, size and margins */
    const f64 half = lfs(ctx, CONST_POOL(POOL_F32_0_5));
    const f64 inset = lfs(ctx, CONST_POOL(POOL_F32_2_0));
    stfs(ctx, self + UILAYOUT_TOPLEFT_X, fnmsubs(ctx, half, lfs(ctx, self + UILAYOUT_SIZE_X), lfs(ctx, self + UILAYOUT_ANCHOR_X)));
    stfs(ctx, self + UILAYOUT_TOPLEFT_Y, fnmsubs(ctx, half, lfs(ctx, self + UILAYOUT_SIZE_Y), lfs(ctx, self + UILAYOUT_ANCHOR_Y)));
    stfs(ctx, self + UILAYOUT_INNER_X, fadds(lfs(ctx, self + UILAYOUT_TOPLEFT_X), mx));
    stfs(ctx, self + UILAYOUT_INNER_Y, fadds(lfs(ctx, self + UILAYOUT_TOPLEFT_Y), my));
    stfs(ctx, self + UILAYOUT_INNER_W, fnmsubs(ctx, inset, mx, lfs(ctx, self + UILAYOUT_SIZE_X)));
    stfs(ctx, self + UILAYOUT_INNER_H, fnmsubs(ctx, inset, my, lfs(ctx, self + UILAYOUT_SIZE_Y)));
    stfs(ctx, self + UILAYOUT_OUTER_X0, fadds(lfs(ctx, self + UILAYOUT_TOPLEFT_X), mx));
    stfs(ctx, self + UILAYOUT_OUTER_Y0, fadds(lfs(ctx, self + UILAYOUT_TOPLEFT_Y), my));
    stfs(ctx, self + UILAYOUT_OUTER_X1, fsubs(fadds(lfs(ctx, self + UILAYOUT_TOPLEFT_X), lfs(ctx, self + UILAYOUT_SIZE_X)), mx));
    stfs(ctx, self + UILAYOUT_OUTER_Y1, fsubs(fadds(lfs(ctx, self + UILAYOUT_TOPLEFT_Y), lfs(ctx, self + UILAYOUT_SIZE_Y)), my));
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(SD_UI_LAYOUT));
}

/* PSO3_UiLayout_TestFlag1_Thunk(origin*, size*, sizeScale*, flags, f1) (original: 0x80158D84,
 * 22 ins): when the global layout object at r13-0x4fa0 exists, calls TestFlag1(layout, ...) with
 * the same arguments and f1.  Returns the global (0 if it is null). */
void port_UiLayout_TestFlag1_Thunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5], d = ctx->gpr[6];
    /* no global layout object: return 0 */
    const u32 layout = g_u32(ctx, SMALL_DATA(SD_UI_LAYOUT));
    if (layout == 0) { ctx->gpr[3] = 0; return; }
    guest_call(ctx, K_UiLayout_TestFlag1, layout, a, b, c, d);      /* f1 passes through */
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(SD_UI_LAYOUT));
}

/* PSO3_TutorialWindow_DrawFrame() (original: 0x802938A0, 30 ins): copies three constant vec2
 * blocks (0x8041E448 / E450 / E458) to the stack and calls UiLayout_TestFlag1_Thunk(&A, &B, &C, 0)
 * with f1 = pool float r2-0x3b1c.  Returns its result (the layout object). */
void port_TutorialWindow_DrawFrame(CPUState* ctx) {
    enum { FRAME = 0x20, VA = 0x18, VB = 0x10, VC = 0x08 };
    const u32 sp = port_frame_enter(ctx, FRAME);
    /* copy the three constant vec2 blocks to the stack, then lay out the frame */
    const f64 f1 = lfs(ctx, CONST_POOL(POOL_FRAME_DEPTH));
    g_w32(ctx, sp + VA, g_u32(ctx, K_FrameVecA));     g_w32(ctx, sp + VA + 4, g_u32(ctx, K_FrameVecA + 4));
    g_w32(ctx, sp + VB, g_u32(ctx, K_FrameVecB));     g_w32(ctx, sp + VB + 4, g_u32(ctx, K_FrameVecB + 4));
    g_w32(ctx, sp + VC, g_u32(ctx, K_FrameVecC));     g_w32(ctx, sp + VC + 4, g_u32(ctx, K_FrameVecC + 4));
    setf(ctx, 1, f1);
    ctx->gpr[3] = guest_call(ctx, K_UiLayout_TestFlag1_Thunk, sp + VA, sp + VB, sp + VC, 0);
    port_frame_leave(ctx, FRAME);
}

/* =====================================================================================
 *  Staff-roll text card / emblem card / movie card / AE layer
 * ===================================================================================== */

/* TAeObjLayer fields (named in readability round 3). */
enum {
    AELAYER_CARD = 0x1C,   /* embedded card object of the AE layer */
};

/* TObject fields (named in readability round 3). */
enum {
    TOBJ_VTABLE = 0x18,   /* u32 vtable pointer of TObject-derived objects */
};

/* PSO3_TCardStaffRollText_Render(this) (original: 0x802BE9E4, 108 ins): draws the credit lines.
 * Fields: +0x100 line count, +0x38.. line string pointers, +0x1C scroll position, +0x10C show
 * threshold, +0x108 hidden flag, +0x20/0x24/0x28/0x2C/0x30/0x34 layout floats (x, y, width, ...),
 * +0x114 the attached AE object.  Nothing happens when there are no lines, the scroll position is
 * below the threshold, or the hidden flag is set.  Otherwise creates the tutorial frame, sets its
 * rect, draws each line with Font_DrawText at the running y (advancing by the wrapped height of
 * the line) and finally positions / shows the attached AE object. */
void port_TCardStaffRollText_Render(CPUState* ctx) {
    enum { FRAME = 0x50, POS = 0x08, CVT_A = 0x10, CVT_B = 0x18, BIAS = 0x20 };
    const u32 self = ctx->gpr[3];

    /* nothing to draw: no lines, not yet scrolled in, or hidden */
    if (g_u32(ctx, self + SROLL_LINE_COUNT) == 0) return;
    if (lfs(ctx, self + SROLL_SCROLL_POS) < lfs(ctx, self + SROLL_SHOW_THRESHOLD)) return;
    if (g_u32(ctx, self + SROLL_HIDDEN) != 0) return;

    const u32 sp = port_frame_enter(ctx, FRAME);
    /* tutorial frame, sized to the card rect */
    const u32 win = guest_call(ctx, K_TutorialWindow_DrawFrame);
    const f64 f1 = lfs(ctx, self + SROLL_X);
    const f64 f2 = lfs(ctx, self + SROLL_Y);
    const f64 f3 = fadds(f1, lfs(ctx, self + SROLL_WIDTH));
    const f64 f4 = fadds(f2, lfs(ctx, self + SROLL_HEIGHT));
    setf(ctx, 1, f1); setf(ctx, 2, f2); setf(ctx, 3, f3); setf(ctx, 4, f4);
    guest_call(ctx, K_Obj_SetVec3C, win);

    /* frame fill parameters */
    setf(ctx, 1, lfs(ctx, CONST_POOL(POOL_ROLL_FILL_X)));
    setf(ctx, 2, lfs(ctx, CONST_POOL(POOL_ROLL_FILL_Y)));
    guest_call(ctx, K_UI_SetPending4F98, win, 1, 0);

    /* the draw position (x, y) lives at sp+8 / sp+0xC; y advances by each line's height */
    g_w32(ctx, sp + POS, g_u32(ctx, K_TextOrigin));
    g_w32(ctx, sp + POS + 4, g_u32(ctx, K_TextOrigin + 4));
    const f64 bottom = fsubs(fadds(lfs(ctx, self + SROLL_Y), lfs(ctx, self + SROLL_HEIGHT)), lfs(ctx, self + SROLL_TOP));
    const f64 bias = lfd(ctx, K_TextBiasDouble);
    stfs(ctx, sp + POS, lfs(ctx, self + SROLL_X));
    stfs(ctx, sp + POS + 4, bottom);

    /* draw each line, then advance y by its wrapped height */
    for (s32 i = 0; i < (s32)g_u32(ctx, self + SROLL_LINE_COUNT); i++) {
        const u32 str = g_u32(ctx, self + SROLL_LINES + 4u * (u32)i);
        setf(ctx, 1, lfs(ctx, CONST_POOL(POOL_ROLL_TEXT_SCALE)));
        setf(ctx, 2, lfs(ctx, self + SROLL_LINE_ADVANCE));
        guest_call(ctx, K_Font_DrawText, sp + POS, str, 0xFFFFFFFFu, 0);

        const u32 w = ctiwz(ctx, lfs(ctx, self + SROLL_WIDTH), sp + CVT_A);
        const u32 lh = ctiwz(ctx, lfs(ctx, self + SROLL_LINE_ADVANCE), sp + CVT_B);
        const u32 h = guest_call(ctx, K_Text_MeasureWrappedHeight, str, w, lh);
        g_w32(ctx, sp + BIAS + 4, h);
        g_w32(ctx, sp + BIAS, 0x43300000u);
        union { u64 u; f64 f; } cv; cv.u = ((u64)0x43300000u << 32) | h;
        const f64 hf = fsubs(cv.f, bias);
        stfs(ctx, sp + POS + 4, fadds(lfs(ctx, sp + POS + 4), hf));
    }
    /* place and show the attached AE object */
    const u32 ae = g_u32(ctx, self + SROLL_AE);
    if (ae != 0) {
        setf(ctx, 1, lfs(ctx, sp + POS));
        setf(ctx, 2, lfs(ctx, sp + POS + 4));
        guest_call(ctx, K_CardObj_SetXY18, ae + AELAYER_CARD);
        guest_call(ctx, K_AeFlags4_ClearE0, g_u32(ctx, self + SROLL_AE) + AELAYER_CARD);
        const u32 obj = g_u32(ctx, self + SROLL_AE);
        const u32 fn = g_u32(ctx, g_u32(ctx, obj + TOBJ_VTABLE) + 0x10);    /* virtual method at vtable+0x10 */
        ctx->gpr[12] = fn;
        guest_call(ctx, fn, obj);
        guest_call(ctx, K_CardObjFlags_Set20, g_u32(ctx, self + SROLL_AE) + AELAYER_CARD);
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TCardStaffRollEmblem_Draw(this) (original: 0x802BDFC0, 179 ins): draws the spinning emblem
 * model of the staff roll: sets up Z state, light and matrices, translates by three lazily
 * initialised static floats, turns the fade (this+0x34 minus pool r2-0x36f4, clamped between pool
 * r2-0x36e8 and r2-0x36ec) into the constant material colour, rotates about Y by
 * this+0x24 * static * pool, sets blend mode (1,4,5,0) and draws model entries 0,2,1,3 (inside the
 * rotation), pops, then entry 4, and finally restores the global at r13-0x3194 (saved at -0x58a8,
 * with bit 0x20 set during the draw). */
void port_TCardStaffRollEmblem_Draw(CPUState* ctx) {
    enum { FRAME = 0x30, COLOR = 0x08, CVT = 0x18 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);

    /* graphics state, light and base matrices */
    guest_call(ctx, K_Gfx_ResetZState);
    guest_call(ctx, K_Nj_SetModel, 3);
    guest_call(ctx, K_Nj_SetupLight, self);
    guest_call(ctx, K_Nj_PushMatrixFrom, 0);
    guest_call(ctx, K_Nj_UnitMatrix, 0);
    guest_call(ctx, K_Nj_Fn803847F8, K_NjLightBlock);
    setf(ctx, 1, lfs(ctx, CONST_POOL(POOL_EMBLEM_LIGHT_A)));
    setf(ctx, 2, lfs(ctx, CONST_POOL(POOL_F32_1_0)));
    setf(ctx, 3, lfs(ctx, CONST_POOL(POOL_EMBLEM_LIGHT_C)));
    guest_call(ctx, K_Nj_Fn80384BB4, g_u32(ctx, K_NjLightBlock + 0x1C));

    /* function-local statics of the original: float, guard byte (initialised on first use) */
    if (g_s8(ctx, SMALL_DATA(SD_EMBLEM_TX_GUARD)) == 0) { stfs(ctx, SMALL_DATA(SD_EMBLEM_TX), lfs(ctx, CONST_POOL(POOL_F32_0_0_B))); g_w8(ctx, SMALL_DATA(SD_EMBLEM_TX_GUARD), 1); }
    if (g_s8(ctx, SMALL_DATA(SD_EMBLEM_TY_GUARD)) == 0) { stfs(ctx, SMALL_DATA(SD_EMBLEM_TY), lfs(ctx, CONST_POOL(POOL_F32_0_0_B))); g_w8(ctx, SMALL_DATA(SD_EMBLEM_TY_GUARD), 1); }
    if (g_s8(ctx, SMALL_DATA(SD_EMBLEM_TZ_GUARD)) == 0) { stfs(ctx, SMALL_DATA(SD_EMBLEM_TZ), lfs(ctx, CONST_POOL(POOL_F32_0_0_B))); g_w8(ctx, SMALL_DATA(SD_EMBLEM_TZ_GUARD), 1); }
    /* translate by the three statics */
    setf(ctx, 1, lfs(ctx, SMALL_DATA(SD_EMBLEM_TX)));
    setf(ctx, 2, lfs(ctx, SMALL_DATA(SD_EMBLEM_TY)));
    setf(ctx, 3, lfs(ctx, SMALL_DATA(SD_EMBLEM_TZ)));
    guest_call(ctx, K_Nj_TranslateM, 0);

    /* save the render-mode global and set bit 0x20 for the draw */
    const u32 savedFlags = g_u32(ctx, G_NJ_RENDER_MODE);
    g_w32(ctx, G_GAME_SAVED_RENDER_MODE, savedFlags);
    g_w32(ctx, G_NJ_RENDER_MODE, savedFlags | NJ_RENDER_MODE_FLAG_20);

    /* fade = (this->fade - 1.0) clamped to [-1.0, 0.0] */
    f64 fade = fsubs(lfs(ctx, self + EMBLEM_FADE), lfs(ctx, CONST_POOL(POOL_F32_1_0)));
    const f64 lo = lfs(ctx, CONST_POOL(POOL_F32_NEG_1_0));
    if (fade <= lo) fade = lo;
    const f64 hi = lfs(ctx, CONST_POOL(POOL_F32_0_0_B));
    if (fade >= hi) fade = hi;

    /* colour: word 0 from the constant, words 1..3 the fade value */
    g_w32(ctx, sp + COLOR + 4, g_u32(ctx, K_EmblemColor + 4));
    g_w32(ctx, sp + COLOR + 8, g_u32(ctx, K_EmblemColor + 8));
    g_w32(ctx, sp + COLOR + 12, g_u32(ctx, K_EmblemColor + 12));
    g_w32(ctx, sp + COLOR, g_u32(ctx, K_EmblemColor));
    stfs(ctx, sp + COLOR + 4, fade);
    stfs(ctx, sp + COLOR + 8, fade);
    stfs(ctx, sp + COLOR + 12, fade);
    guest_call(ctx, K_Nj_SetConstantMaterial, sp + COLOR);

    /* spin about Y: rotation * speed * angle-units-per-degree */
    guest_call(ctx, K_Nj_PushMatrixFrom, 0);
    if (g_s8(ctx, SMALL_DATA(SD_EMBLEM_SPIN_GUARD)) == 0) { stfs(ctx, SMALL_DATA(SD_EMBLEM_SPIN), lfs(ctx, CONST_POOL(POOL_EMBLEM_SPIN_DEFAULT))); g_w8(ctx, SMALL_DATA(SD_EMBLEM_SPIN_GUARD), 1); }
    f64 ang = fmuls(lfs(ctx, self + EMBLEM_ROTATION), lfs(ctx, SMALL_DATA(SD_EMBLEM_SPIN)));
    ang = fmuls(lfs(ctx, CONST_POOL(POOL_ANGLE_PER_DEG)), ang);
    const u32 angle = ctiwz(ctx, ang, sp + CVT);
    guest_call(ctx, K_Nj_RotateY, 0, angle);
    guest_call(ctx, K_GXSetBlendMode, 1, 4, 5, 0);

    /* draw model entries in order 0,2,1,3 (rotated) then 4 (unrotated) */
    static const u8 order[5] = { 0, 2, 1, 3, 4 };
    for (int k = 0; k < 5; k++) {
        const u32 idx = order[k];
        const u32 aux = guest_call(ctx, K_BinModel_GetEntryAux0C, g_u32(ctx, self + EMBLEM_MODEL), idx);
        const u32 entry = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, self + EMBLEM_MODEL), idx);
        guest_call(ctx, K_Nj_SetTexList, aux);
        guest_call(ctx, K_Nj_DrawObject, entry);
        if (k == 3) guest_call(ctx, K_Nj_PopMatrixN, 1);     /* leave the rotation before entry 4 */
    }
    /* restore the render-mode global and pop the last matrix */
    g_w32(ctx, G_NJ_RENDER_MODE, g_u32(ctx, G_GAME_SAVED_RENDER_MODE));
    ctx->gpr[3] = guest_call(ctx, K_Nj_PopMatrixN, 1);
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TCardStaffRollEmblem_Render(this) (original: 0x802BE320, 12 ins): draws the emblem only
 * while the state word at +0x1C equals 1. */
void port_TCardStaffRollEmblem_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    if (g_u32(ctx, self + EMBLEM_STATE) == 1)
        ctx->gpr[3] = guest_call(ctx, K_StaffRollEmblem_Draw, self);
}

/* PSO3_TMovieCard_IsFinishedOrAborted(this) (original: 0x802BE778, 23 ins): 1 when the disc
 * reports an error, the reset button / controller reconnect fired, or the movie at +0x20 has
 * finished playing; else 0. */
void port_TMovieCard_IsFinishedOrAborted(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 r = 0;
    if ((s8)guest_call(ctx, K_Disc_PollError) != 0) r = 1;
    else if (guest_call(ctx, K_Pad_RecalibrateOnReconnect) != 0) r = 1;
    else if (guest_call(ctx, K_TMovie_IsPlaybackFinished, g_u32(ctx, self + MOVIECARD_MOVIE)) != 0) r = 1;
    ctx->gpr[3] = r;
}

/* TAeLayer fields (named in readability round 3). */
enum {
    AELAYER_ELEM = 0x1C,   /* embedded layout element whose vtable method is called */
};

/* PSO3_TAeLayer_Render(this) (original: 0x8024EAE0, 11 ins): calls the virtual method at
 * vtable+0x10 of the sub-object at this+0x1C (its vtable is the first word), passing that
 * sub-object.  Returns the method's result. */
void port_TAeLayer_Render(CPUState* ctx) {
    const u32 obj = ctx->gpr[3] + AELAYER_ELEM;
    const u32 fn = g_u32(ctx, g_u32(ctx, obj) + 0x10);
    ctx->gpr[12] = fn;
    ctx->gpr[3] = guest_call(ctx, fn, obj);
}
