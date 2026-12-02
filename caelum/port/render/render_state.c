/* render_state.c - the game's own render-state helpers: the first readable code of the
 * game's rendering layer above Ninja and GX. Called from hundreds of the game's draw functions:
 * cull / blend / fog switches, the alpha-compare + Z state record (GAME_RSTATE, saved / restored
 * around draws), the screen view (the shift of the scissor box), the copy clear colour.
 * Rendering ports; see port.h for the rules of a port, layout.h for the addresses. Names are
 * Ghidra's; where one looks wrong the comment says what the code does. */
#include "port.h"
#include "layout.h"

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }
static void wr(CPUState* ctx, u32 a, u32 v) { mem_write32(ctx, a, v); }
static f64 pool_f32(CPUState* ctx, u32 off) { return (f64)g_f32(ctx, GUEST_R2 - off); }
/* ---- names for the offsets and constants used below ---- */
enum {
    /* render-state record fields (GAME_RSTATE, _COPY, _SAVED) */
    RSTATE_ALPHA_FUNC = 0x00,  /* GX alpha-compare function (u32) */
    RSTATE_Z_LOC = 0x04,       /* Z compare location: 0 after texturing, 1 before (u8) */
    RSTATE_Z_TEST = 0x05,      /* Z test on (u8) */
    RSTATE_Z_FUNC = 0x08,      /* Z compare function (u32) */
    RSTATE_Z_UPDATE = 0x0C,    /* Z buffer update (u8) */
    RSTATE_ALPHA_REF = 0x0D,   /* alpha reference (u8) */
    RSTATE_DRAW_MODE = 0x10,   /* Ninja draw mode (u32) */
    /* screen view (GAME_VIEW) */
    VIEW_CENTRE_X = 0x08,      /* f32, 320 when centred */
    VIEW_CENTRE_Y = 0x0C,      /* f32, 240 when centred */
    VIEW_SIZE = 0x48,          /* bytes copied by Struct48_CopyRows */
    /* stack slots in the ports' own frames */
    STK_SAVED_LR = 0x0C,       /* saved r31 (the guest's link-register slot of these frames) */
    STK_SAVED_LR_SCREEN = 0x1C,/* the same in the 0x20 frame of Gx_ApplyScreenShift */
    STK_COLOR = 0x0C,          /* 4 colour bytes built for GXSetCopyClear */
    STK_COLOR_COPY = 0x08,     /* the word copy of them that is passed on */
    STK_SEL_TABLE = 0x08,      /* 4 TEV swap selectors copied from GAME_TEV_SWAP_IDENTITY */
    STK_MAT_R = 0x08,          /* constant-material floats: first, then the three others */
    STK_MAT_G = 0x0C,
    STK_MAT_B = 0x10,
    STK_MAT_A = 0x14,
    STK_IX = 0x08,             /* fctiw result of the x shift (u64: high word, low word) */
    STK_IY = 0x10,             /* fctiw result of the y shift */
    /* camera controller (TCameraCtrl, GAME_CAMERA_OBJ) */
    CAMCTRL_FOV = 0x19C        /* the projection angle */
};
/* NJ_RENDER_MODE bit set by Nj_SetWhiteMaterial */
#define NJ_RENDER_MODE_CONST_MATERIAL 0x400u
/* float constants, as offsets below GUEST_R2 (read with tools/port_peek.py r2-0x...) */
#define POOL_F32_0_A 0x6E20u          /* f32 0.0 */
#define POOL_F32_0_65 0x6E1Cu         /* f32 0.65 */
#define POOL_F32_320 0x7E30u          /* f32 320.0: screen centre x */
#define POOL_F32_240 0x7E2Cu          /* f32 240.0: screen centre y */
#define POOL_F32_0_B 0x7E40u          /* f32 0.0 */
#define POOL_F32_PROJ_ASPECT 0x7E14u  /* f32 1.1333: projection aspect */
#define POOL_F32_1 0x7E3Cu            /* f32 1.0: also the projection near value */
#define POOL_F32_PROJ_FAR 0x7E10u     /* f32 21000.0: projection far plane */
#define POOL_F32_0_5 0x7E28u          /* f32 0.5 */

/* one guest call in a 0x10 frame with no saved registers - most of these helpers */
static void call_in_frame(CPUState* ctx, u32 fn) { port_frame_enter(ctx, 0x10); guest_call(ctx, fn); port_frame_leave(ctx, 0x10); }

/* ---- the render-state record (0x14 bytes): +0 alpha-compare function, +4 Z compare location
 * (u8), +5 Z test on (u8), +8 Z function, +0xC Z update (u8), +0xD alpha reference (u8), +0x10 the
 * Ninja draw mode. GAME_RSTATE = the current one, GAME_RSTATE_COPY a second copy made at init,
 * GAME_RSTATE_SAVED the saved one. ---- */

/* PSO3_Record16_Copy(dst, src) (original: 0x8009ECDC): one record copied field by field */
static void record_copy(CPUState* ctx, u32 dst, u32 src) {
    wr(ctx, dst, rd(ctx, src));
    mem_write8(ctx, dst + RSTATE_Z_LOC, mem_read8(ctx, src + RSTATE_Z_LOC));
    mem_write8(ctx, dst + RSTATE_Z_TEST, mem_read8(ctx, src + RSTATE_Z_TEST));
    wr(ctx, dst + RSTATE_Z_FUNC, rd(ctx, src + RSTATE_Z_FUNC));
    mem_write8(ctx, dst + RSTATE_Z_UPDATE, mem_read8(ctx, src + RSTATE_Z_UPDATE));
    mem_write8(ctx, dst + RSTATE_ALPHA_REF, mem_read8(ctx, src + RSTATE_ALPHA_REF));
    ctx->gpr[0] = rd(ctx, src + RSTATE_DRAW_MODE);
    wr(ctx, dst + RSTATE_DRAW_MODE, ctx->gpr[0]);
}
void port_Record16_Copy(CPUState* ctx) { record_copy(ctx, ctx->gpr[3], ctx->gpr[4]); }

/* (original: 0x8009EC70) () - GAME_RSTATE = the defaults {7 = always, 1, 1, 1 = less, 1, 0xBF,
 * draw mode kept}, copied to GAME_RSTATE_COPY and GAME_RSTATE_SAVED */
static void rstate_init(CPUState* ctx, u32 f) {
    mem_write32(ctx, f + STK_SAVED_LR, ctx->gpr[31]);
    const u32 s = GAME_RSTATE;
    wr(ctx, s, 7);
    mem_write8(ctx, s + RSTATE_Z_LOC, 1); mem_write8(ctx, s + RSTATE_Z_TEST, 1);
    wr(ctx, s + RSTATE_Z_FUNC, 1);
    mem_write8(ctx, s + RSTATE_Z_UPDATE, 1); mem_write8(ctx, s + RSTATE_ALPHA_REF, 0xBF);
    wr(ctx, s + RSTATE_DRAW_MODE, 1);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = GAME_RSTATE_BASE;
    guest_call(ctx, PSO3_Record16_Copy, GAME_RSTATE_COPY, GAME_RSTATE);
    guest_call(ctx, PSO3_Record16_Copy, GAME_RSTATE_SAVED, GAME_RSTATE);
    ctx->gpr[31] = s31;
}
void port_Record16Pair_InitAndCopy(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    rstate_init(ctx, f);
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8009ED18) () - the same, then Gx_ApplyAlphaZState registered as the env-map end
 * hook and Ninja's after-draw hook (so every Ninja draw puts the recorded state back) */
void port_Record16Pair_InitAndRegisterNinja(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    rstate_init(ctx, f);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = GAME_RSTATE_BASE;
    guest_call(ctx, NJ_FN_ENVMAP_SET_END_HOOK, PSO3_Gx_ApplyAlphaZState);
    guest_call(ctx, NJ_FN_SET_AFTER_DRAW_HOOK, PSO3_Gx_ApplyAlphaZState);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8009ED9C) () - Nj_SetDrawMode(the saved record's draw mode) */
void port_RenderState_ApplySavedDrawMode(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, NJ_FN_SET_DRAW_MODE, rd(ctx, GAME_RSTATE_SAVED + RSTATE_DRAW_MODE));
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_SetModel(mode) (original: 0x8009EDC8 - in fact the draw mode): GAME_RSTATE +0x10 = mode,
 * Nj_SetDrawMode(mode) */
void port_Nj_SetModel(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[4] = GAME_RSTATE;
    wr(ctx, GAME_RSTATE + RSTATE_DRAW_MODE, ctx->gpr[3]);
    guest_call(ctx, NJ_FN_SET_DRAW_MODE, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_RenderState_Restore / _Save (originals: 0x8009EDF4, 0x8009EE24): GAME_RSTATE = the saved
 * record / the saved record = GAME_RSTATE */
void port_RenderState_Restore(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Record16_Copy, GAME_RSTATE, GAME_RSTATE_SAVED);
    port_frame_leave(ctx, 0x10);
}
void port_RenderState_Save(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Record16_Copy, GAME_RSTATE_SAVED, GAME_RSTATE);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_ResetTexNum (original: 0x8009EE54 - in fact the alpha reference reset): NJ_RENDER_MODE
 * bit 1 cleared, Nj_SetAlphaRefValue(the saved record's reference) */
void port_Nj_ResetTexNum(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    ctx->gpr[0] = rd(ctx, NJ_RENDER_MODE) & ~1u;
    wr(ctx, NJ_RENDER_MODE, ctx->gpr[0]);
    guest_call(ctx, NJ_FN_SET_ALPHA_REF_VALUE, mem_read8(ctx, GAME_RSTATE_SAVED + RSTATE_ALPHA_REF));
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Nj_SetTexNum(ref) (original: 0x8009EE8C - in fact an alpha reference): GAME_RSTATE +0xD =
 * ref, NJ_RENDER_MODE |= 1, Nj_SetAlphaRefValue(ref & 0xFF) */
void port_Nj_SetTexNum(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 ref = ctx->gpr[3];
    ctx->gpr[5] = ref; ctx->gpr[4] = GAME_RSTATE;
    mem_write8(ctx, GAME_RSTATE + RSTATE_ALPHA_REF, (u8)ref);
    ctx->gpr[0] = rd(ctx, NJ_RENDER_MODE) | 1;
    wr(ctx, NJ_RENDER_MODE, ctx->gpr[0]);
    guest_call(ctx, NJ_FN_SET_ALPHA_REF_VALUE, ref & 0xFF);
    port_frame_leave(ctx, 0x10);
}

/* set the record's Z part: +4 location, +5 test, +8 function, +0xC update, +0xD reference */
static void rstate_z(CPUState* ctx, u32 loc, u32 test, u32 func, u32 upd, u32 ref) {
    const u32 s = GAME_RSTATE;
    mem_write8(ctx, s + RSTATE_Z_LOC, (u8)loc); mem_write8(ctx, s + RSTATE_Z_TEST, (u8)test);
    wr(ctx, s + RSTATE_Z_FUNC, func);
    mem_write8(ctx, s + RSTATE_Z_UPDATE, (u8)upd); mem_write8(ctx, s + RSTATE_ALPHA_REF, (u8)ref);
}

/* (originals: 0x8009EECC Gx_SetZModeAndCompLoc, 0x8009EFB0 Gfx_ResetZState) () - Z test on with
 * function 7 (always) / 3 (less-equal), no Z update, compare after texturing, alpha reference 0 */
static void z_noupdate(CPUState* ctx, u32 func) {
    port_frame_enter(ctx, 0x10);
    rstate_z(ctx, 0, 1, func, 0, 0);
    guest_call(ctx, PSO3_GXSetZCompLoc, 0);
    guest_call(ctx, PSO3_GXSetZMode, 1, func, 0);
    guest_call(ctx, NJ_FN_SET_ALPHA_REF_VALUE, 0);
    port_frame_leave(ctx, 0x10);
}
void port_Gx_SetZModeAndCompLoc(CPUState* ctx) { z_noupdate(ctx, 7); }
void port_Gfx_ResetZState(CPUState* ctx) { z_noupdate(ctx, 3); }

/* (original: 0x8009EF30) (ref): Z less-equal with update, compare after texturing, and
 * GXSetAlphaCompare(GREATER (4), ref, AND, ALWAYS, 0) - the alpha-tested cut-out state. The
 * record's alpha function (+0) is left as it was. */
void port_Gx_SetZAndAlphaMode(CPUState* ctx) {
    const u32 ref = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_SAVED_LR, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = ref;
    rstate_z(ctx, 0, 1, 3, 1, ref);
    guest_call(ctx, PSO3_GXSetZCompLoc, 0);
    guest_call(ctx, PSO3_GXSetZMode, 1, 3, 1);
    guest_call(ctx, PSO3_GXSetAlphaCompare, 4, ref & 0xFF, 0, 7, 0);
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* (original: 0x8009F014) () - the opaque state: alpha always, Z less with update, compare before
 * texturing, reference 0xBF (the record's defaults) */
void port_Gfx_SetOpaqueZState(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write32(ctx, f + STK_SAVED_LR, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    ctx->gpr[31] = GAME_RSTATE;
    wr(ctx, GAME_RSTATE, 7);
    rstate_z(ctx, 1, 1, 1, 1, 0xBF);
    wr(ctx, GAME_RSTATE + RSTATE_Z_FUNC, 1);
    guest_call(ctx, PSO3_GXSetAlphaCompare, 7, 0, 0, 7, 0);
    guest_call(ctx, PSO3_GXSetZCompLoc, 1);
    guest_call(ctx, PSO3_GXSetZMode, 1, 1, 1);
    guest_call(ctx, NJ_FN_SET_ALPHA_REF_VALUE, mem_read8(ctx, GAME_RSTATE + RSTATE_ALPHA_REF));
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_ApplyAlphaZState (original: 0x8009F09C; Ninja's after-draw hook): GAME_RSTATE = the
 * saved record, and its alpha compare (func, 0, AND, ALWAYS, 0), Z location, Z mode and reference
 * applied */
void port_Gx_ApplyAlphaZState(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    const u32 s = GAME_RSTATE;
    guest_call(ctx, PSO3_Record16_Copy, s, GAME_RSTATE_SAVED);
    guest_call(ctx, PSO3_GXSetAlphaCompare, rd(ctx, s), 0, 0, 7, 0);
    guest_call(ctx, PSO3_GXSetZCompLoc, mem_read8(ctx, s + RSTATE_Z_LOC));
    guest_call(ctx, PSO3_GXSetZMode, mem_read8(ctx, s + RSTATE_Z_TEST), rd(ctx, s + RSTATE_Z_FUNC), mem_read8(ctx, s + RSTATE_Z_UPDATE));
    guest_call(ctx, NJ_FN_SET_ALPHA_REF_VALUE, mem_read8(ctx, s + RSTATE_ALPHA_REF));
    port_frame_leave(ctx, 0x10);
}

/* ---- switches ---- */

/* (originals: 0x8009EBBC Render_CullOff, 0x8009EBE0 Gfx_SetCullFront, 0x8009EC04
 * Render_CullBackOn) - GXSetCullMode(0 none / 1 front / 2 back) */
static void cull(CPUState* ctx, u32 mode) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GXSetCullMode, mode);
    port_frame_leave(ctx, 0x10);
}
void port_Render_CullOff(CPUState* ctx) { cull(ctx, 0); }
void port_Gfx_SetCullFront(CPUState* ctx) { cull(ctx, 1); }
void port_Render_CullBackOn(CPUState* ctx) { cull(ctx, 2); }

/* the blend presets (originals: 0x8009F51C add: src 5 / dst 6, 0x8009F550 src 5 / dst 7,
 * 0x8009F584 src 8 / dst 6, 0x8009F5B8 the default src 8 / dst 10) - two Nj_ColorBlendingMode calls
 * (0 = source, 1 = destination; Ninja blend numbers) */
static void blend(CPUState* ctx, u32 src, u32 dst) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Nj_ColorBlendingMode, 0, src);
    guest_call(ctx, PSO3_Nj_ColorBlendingMode, 1, dst);
    port_frame_leave(ctx, 0x10);
}
void port_Nj_SetBlendAdd(CPUState* ctx) { blend(ctx, 5, 6); }
void port_Nj_SetBlendAddInv(CPUState* ctx) { blend(ctx, 5, 7); }
void port_Nj_SetBlendSrcAlpha(CPUState* ctx) { blend(ctx, 8, 6); }
void port_Nj_SetAlphaBlendDefault(CPUState* ctx) { blend(ctx, 8, 10); }

/* PSO3_Fog_Disable / _Enable (originals: 0x800FB938, 0x800FB95C): Nj_FogSetEnabled0 / 1, Nj_FogApply */
void port_Fog_Disable(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Nj_FogSetEnabled0);
    guest_call(ctx, PSO3_Nj_FogApply);
    port_frame_leave(ctx, 0x10);
}
void port_Fog_Enable(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Nj_FogSetEnabled1);
    guest_call(ctx, PSO3_Nj_FogApply);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_SetCopyClearRGBA(0xRRGGBBAA) (original: 0x800FB980): GXSetCopyClear(that colour as a
 * GXColor built in the frame, Z 0xFFFFFF) */
void port_Gx_SetCopyClearRGBA(CPUState* ctx) {
    const u32 c = ctx->gpr[3];
    const u32 f = port_frame_enter(ctx, 0x10);
    mem_write8(ctx, f + STK_COLOR + 3, (u8)(c >> 24));
    mem_write8(ctx, f + STK_COLOR + 2, (u8)c);
    mem_write8(ctx, f + STK_COLOR, (u8)(c >> 16));
    mem_write8(ctx, f + STK_COLOR + 1, (u8)(c >> 8));
    ctx->gpr[0] = rd(ctx, f + STK_COLOR);
    wr(ctx, f + STK_COLOR_COPY, ctx->gpr[0]);
    ctx->gpr[5] = (c >> 16) & 0xFF;
    guest_call(ctx, PSO3_GXSetCopyClear, f + STK_COLOR_COPY, 0x00FFFFFFu);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Gx_SetTevSwapModeAndTable(r, g, b, a) (original: 0x8009EB1C): with r and g < 4,
 * GXSetTevSwapModeTable(1, sel[r], sel[g], sel[b], sel[a]) through the identity selectors
 * GAME_TEV_SWAP_IDENTITY copied to the frame (b and a are not checked: each & 0xFF indexes the
 * frame, as the original), then GXSetTevSwapMode(0, 1, 1). Nothing at all when r or g is out of range. */
void port_Gx_SetTevSwapModeAndTable(CPUState* ctx) {
    const u32 t = ctx->gpr[3] & 0xFF, r = ctx->gpr[4] & 0xFF, g = ctx->gpr[5] & 0xFF, b = ctx->gpr[6] & 0xFF;
    const u32 f = port_frame_enter(ctx, 0x20);
    if (t < 4 && r < 4) {
        for (u32 k = 0; k < 4; k++) wr(ctx, f + STK_SEL_TABLE + 4 * k, rd(ctx, GAME_TEV_SWAP_IDENTITY + 4 * k));
        const u32 sel_r = rd(ctx, f + STK_SEL_TABLE + 4 * t), sel_g = rd(ctx, f + STK_SEL_TABLE + 4 * r);
        const u32 sel_b = rd(ctx, f + STK_SEL_TABLE + 4 * g), sel_a = rd(ctx, f + STK_SEL_TABLE + 4 * b);
        guest_call(ctx, PSO3_GXSetTevSwapModeTable, 1, sel_r, sel_g, sel_b, sel_a);
        guest_call(ctx, PSO3_GXSetTevSwapMode, 0, 1, 1);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Nj_SetWhiteMaterial (original: 0x8009EC28): Nj_SetConstantMaterial({the floats at r2-0x6E1C
 * (0.65), r2-0x6E20 (0) x 3}) - FLAGGED: not white as named, (0.65, 0, 0, 0) - and NJ_RENDER_MODE |=
 * 0x400 */
void port_Nj_SetWhiteMaterial(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x20);
    const f64 c1 = pool_f32(ctx, POOL_F32_0_A), c0 = pool_f32(ctx, POOL_F32_0_65);
    union { f32 x; u32 u; } a = { (f32)c1 }, b = { (f32)c0 };
    wr(ctx, f + STK_MAT_G, a.u); wr(ctx, f + STK_MAT_B, a.u); wr(ctx, f + STK_MAT_A, a.u); wr(ctx, f + STK_MAT_R, b.u);
    ctx->fpr[1] = c1; ctx->ps1[1] = c1; ctx->fpr[0] = c0; ctx->ps1[0] = c0;
    guest_call(ctx, PSO3_Nj_SetConstantMaterial, f + STK_MAT_R);
    ctx->gpr[0] = rd(ctx, NJ_RENDER_MODE) | NJ_RENDER_MODE_CONST_MATERIAL;
    wr(ctx, NJ_RENDER_MODE, ctx->gpr[0]);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_S16_AbsDiff(a, b) (original: 0x8009F5EC) -> |(s16)(b - a)| as u16; PSO3_Math_SubHalfwords
 * (0x8009F610) -> (s16)(b - a) */
void port_S16_AbsDiff(CPUState* ctx) {
    s32 d = (s16)((ctx->gpr[4] & 0xFFFF) - (ctx->gpr[3] & 0xFFFF));
    if (d < 0) d = (s16)-d;
    ctx->gpr[0] = (u32)d;
    ctx->gpr[3] = (u32)d & 0xFFFF;
}
void port_Math_SubHalfwords(CPUState* ctx) {
    const u32 a = ctx->gpr[3] & 0xFFFF;
    ctx->gpr[0] = (ctx->gpr[4] & 0xFFFF) - a;
    ctx->gpr[3] = (u32)(s32)(s16)ctx->gpr[0];
}

/* ---- the screen view: GAME_VIEW (0x48 bytes) and its backup GAME_VIEW_SAVED ---- */

/* PSO3_Struct48_CopyRows(dst, src) (original: 0x8001E750): 0x48 bytes copied as words */
void port_Struct48_CopyRows(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    for (u32 o = 0; o < VIEW_SIZE; o += 4) wr(ctx, dst + o, rd(ctx, src + o));
    ctx->gpr[7] = dst + 0x2C; ctx->gpr[6] = src + 0x2C;
    ctx->gpr[5] = rd(ctx, src + 0x40); ctx->gpr[0] = rd(ctx, src + 0x44);
    ctx->ctr = 0;
}

/* PSO3_Gx_ApplyScreenShift (original: 0x8001E674): unless PSO3_SplitScreen_IsActive says otherwise, GAME_VIEW
 * = GAME_VIEW_SAVED; the shift = -(view +8 - 320, view +0xC - 240) (GAME_VIEW_SHIFTED = 0 when both
 * are 0, else 1), applied with GXSetScissorBoxOffset (truncated), stored with Global_StoreVec2(view
 * +8, +0xC), and the 3D projection redone (Nj_SetProjection(camera +0x19C, 1.1333, 1, 21000)) when
 * GAME_CAMERA_OBJ is set */
void port_Gx_ApplyScreenShift(CPUState* ctx) {
    const u32 f = port_frame_enter(ctx, 0x20);
    mem_write32(ctx, f + STK_SAVED_LR_SCREEN, ctx->gpr[31]);
    const u32 s31 = ctx->gpr[31];
    if (guest_call(ctx, PSO3_SplitScreen_IsActive) == 0) {
        guest_call(ctx, PSO3_Struct48_CopyRows, GAME_VIEW, GAME_VIEW_SAVED);
        ctx->gpr[31] = GAME_VIEW;
        const f32 x = g_f32(ctx, GAME_VIEW + VIEW_CENTRE_X), y = g_f32(ctx, GAME_VIEW + VIEW_CENTRE_Y);
        const f32 dx = (f32)((f64)x - pool_f32(ctx, POOL_F32_320)), dy = (f32)((f64)y - pool_f32(ctx, POOL_F32_240));
        const f64 sx = -(f64)dx, sy = -(f64)dy, zero = pool_f32(ctx, POOL_F32_0_B);
        mem_write16(ctx, GAME_VIEW_SHIFTED, (sx == zero && sy == zero) ? 0 : 1);
        u64 ix = 0, iy = 0;
        if (!ppc_fctiw(ctx, sx, true, &ix) || !ppc_fctiw(ctx, sy, true, &iy)) port_branch("RenderState: float conversion refused");
        wr(ctx, f + STK_IX, (u32)(ix >> 32)); wr(ctx, f + STK_IX + 4, (u32)ix);
        wr(ctx, f + STK_IY, (u32)(iy >> 32)); wr(ctx, f + STK_IY + 4, (u32)iy);
        guest_call(ctx, PSO3_GXSetScissorBoxOffset, (u32)ix, (u32)iy);
        const f64 vx = (f64)g_f32(ctx, GAME_VIEW + VIEW_CENTRE_X), vy = (f64)g_f32(ctx, GAME_VIEW + VIEW_CENTRE_Y);
        ctx->fpr[1] = vx; ctx->ps1[1] = vx; ctx->fpr[2] = vy; ctx->ps1[2] = vy;
        guest_call(ctx, PSO3_Global_StoreVec2);
        const u32 cam = rd(ctx, GAME_CAMERA_OBJ);
        if (cam) {
            const f64 a = pool_f32(ctx, POOL_F32_PROJ_ASPECT), n = pool_f32(ctx, POOL_F32_1), fr = pool_f32(ctx, POOL_F32_PROJ_FAR);
            ctx->fpr[1] = a; ctx->ps1[1] = a; ctx->fpr[2] = n; ctx->ps1[2] = n; ctx->fpr[3] = fr; ctx->ps1[3] = fr;
            guest_call(ctx, NJ_FN_SET_PROJECTION, rd(ctx, cam + CAMCTRL_FOV));
        }
    }
    ctx->gpr[31] = s31;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Gx_ResetFullScreenView (original: 0x8001E7A8): unless PSO3_SplitScreen_IsActive says otherwise,
 * GAME_VIEW_SAVED = GAME_VIEW, Global_StoreVec2(320, 240), no scissor offset, the full 640 x 480
 * scissor, GAME_VIEW_SHIFTED = 0 */
void port_Gx_ResetFullScreenView(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    if (guest_call(ctx, PSO3_SplitScreen_IsActive) == 0) {
        guest_call(ctx, PSO3_Struct48_CopyRows, GAME_VIEW_SAVED, GAME_VIEW);
        const f64 cx = pool_f32(ctx, POOL_F32_320), cy = pool_f32(ctx, POOL_F32_240);
        ctx->fpr[1] = cx; ctx->ps1[1] = cx; ctx->fpr[2] = cy; ctx->ps1[2] = cy;
        guest_call(ctx, PSO3_Global_StoreVec2);
        guest_call(ctx, PSO3_GXSetScissorBoxOffset, 0, 0);
        guest_call(ctx, PSO3_GXSetScissor, 0, 0, 0x280, 0x1E0);
        ctx->gpr[0] = 0;
        mem_write16(ctx, GAME_VIEW_SHIFTED, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_GetGlobal5DA4OrZeroB (original: 0x8001E62C) -> f1: 1.0 when PSO3_SplitScreen_IsActive is 0 or
 * GetGlobal5DA4 is 2, else 0.5 (FLAGGED: what the global is) */
void port_GetGlobal5DA4OrZeroB(CPUState* ctx) {
    port_frame_enter(ctx, 0x10);
    f64 v = pool_f32(ctx, POOL_F32_1);
    if (guest_call(ctx, PSO3_SplitScreen_IsActive) != 0 && (s32)guest_call(ctx, PSO3_GetGlobal5DA4) != 2) v = pool_f32(ctx, POOL_F32_0_5);
    ctx->fpr[1] = v; ctx->ps1[1] = v;
    port_frame_leave(ctx, 0x10);
}
