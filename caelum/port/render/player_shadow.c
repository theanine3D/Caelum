/* TPlayerShadow: surface projection, scene-layer capture and object lifecycle.
 * PAL addresses; guest locals and call ordering match the original functions.
 * The five trivial setters/empty Render method remain in generated/leaves_gen.c. */
#include "port.h"

#define SD(n) (0x80581F20u + (s32)(n))
#define PO(n) (GUEST_R2 + (s32)(n))
#define DIRECTION G_DIRECTION
#define VTABLE G_VTABLE
#define LAYERS G_GAME_SPECIALCAM_OBJ

/* Constant-pool floats (GUEST_R2 + offset), value in the comment. */
#define POOL_F32_80_0   (-21572) /* f32 80.0: default shadow ray length */
#define POOL_F32_300_0  (-21568) /* f32 300.0: ray length for object id 90 in scene 28 */
#define POOL_F32_35_0   (-21588) /* f32 35.0: ray scale for the Y component */
#define POOL_F32_0_0    (-21584) /* f32 0.0 */
#define POOL_F32_1_0    (-21580) /* f32 1.0 */
#define POOL_F32_100_0  (-21552) /* f32 100.0: shadow float parameter while drawing */
#define POOL_F32_10_0   (-21548) /* f32 10.0: height added above the player */

/* TPlayerShadow object fields. */
enum {
    SHADOW_TEXLIST_HOLDER = 0x1c, /* object whose +0x1c holds the shadow texture */
    SHADOW_LAYER_OBJ = 0x20,      /* child UI object, freed in the destructor */
    SHADOW_ORIGIN = 0x24          /* f32[6]: projection origin / extents */
};

/* TObjPlayer fields. */
enum {
    PLAYER_POS = 0x38,       /* f32[3] world position (x, y, z) */
    PLAYER_POS_Z = 0x40,
    PLAYER_SHADOW_POS = 0x2fc /* f32[3] position used as the shadow ray start */
};

/* Common TObject header. */
enum { OBJ_VTABLE = 0x18 };

/* Texture list entry / texture / GX header offsets (same names as render/gx.c). */
enum { TLENTRY_TEXTURE = 0x8, TEX_GX_HEADER = 0xc, GXHDR_IMAGE = 0x20 };

/* Camera fields. */
enum { CAM_POS_X = 0x178, CAM_POS_Z = 0x180 };

/* Polygon plane: +0x18 flags; flag bit = shadow receiver. */
enum { PLANE_FLAGS = 0x18 };
#define PLANE_SHADOW_RECEIVER 0x4000u

static void copy_words(CPUState* ctx, u32 dst, u32 src, unsigned count) {
    for (unsigned i = 0; i < count; ++i) g_w32(ctx, dst + i * 4, g_u32(ctx, src + i * 4));
}
static void save_regs(CPUState* ctx, u32 at, unsigned first) {
    for (unsigned i = first; i < 32; ++i) g_w32(ctx, at + (i - first) * 4, ctx->gpr[i]);
}
static void load_regs(CPUState* ctx, u32 at, unsigned first) {
    for (unsigned i = first; i < 32; ++i) ctx->gpr[i] = g_u32(ctx, at + (i - first) * 4);
}
static void sf(CPUState* ctx, unsigned r, f64 v) { ctx->fpr[r] = ctx->ps1[r] = v; }
static f64 pool(CPUState* ctx, int off) { return g_f32(ctx, PO(off)); }
static void wf(CPUState* ctx, u32 at, f64 v) {
    union { f32 f; u32 u; } x = { (f32)v }; g_w32(ctx, at, x.u);
}
static f64 madd(CPUState* ctx, f64 a, f64 c, f64 b, int sub, int neg) {
    f64 r; if (!ppc_fma(ctx, a, c, b, true, sub, neg, &r)) port_branch("player shadow: fma"); return r;
}
static void restore_float(CPUState* ctx, u32 at, unsigned r) {
    union { u64 u; f64 d; } x = { ((u64)g_u32(ctx, at) << 32) | g_u32(ctx, at + 4) };
    ctx->fpr[r] = x.d; ctx->ps1[r] = g_f32(ctx, at + 12);
}

/* Stack slots of port_player_shadow_project. */
enum {
    PRJ_DELTA = 0x08,        /* f32[3] end - start, passed to Nj_Vec3_LengthSq */
    PRJ_END = 0x14,          /* f32[3] ray end point */
    PRJ_START = 0x20,        /* f32[3] ray start point (copy of pos) */
    PRJ_PLANE = 0x2c,        /* f32[6] receiver plane: point + normal */
    PRJ_PLANE_NORMAL = 0x38  /* f32[3] normal part of the plane (the projection direction) */
};

/* 801921C8: locate a receiver plane under/along the projection ray and align the
 * current Ninja matrix to it. A receiver requires polygon flag 0x4000.
 * Ray: start = pos, end = start + DIRECTION scaled by a per-scene length (80.0,
 * 300.0 for object id 90 in scene 28). A vertical ray uses csnVecterUnder,
 * otherwise csnVector. Returns 1 in r3 when a receiver was found. */
void port_player_shadow_project(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, sp + 0x60, 31); save_regs(ctx, sp + 0x54, 29);
    ctx->gpr[29] = pos; ctx->gpr[30] = flags;
    u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, SD(-23480)));
    ctx->gpr[31] = player;
    u32 result = 0;
    if (!player) goto out;
    sf(ctx, 31, pool(ctx, POOL_F32_80_0));
    if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 28)
        sf(ctx, 31, pool(ctx, (s16)guest_call(ctx, PSO3_Obj_GetIdForScene, player) == 90 ? POOL_F32_300_0 : POOL_F32_80_0));
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + PRJ_START, pos);
    ctx->gpr[31] = DIRECTION;
    const f64 x = madd(ctx, ctx->fpr[31], g_f32(ctx, DIRECTION), g_f32(ctx, sp + PRJ_START), 0, 0);
    const f64 y = madd(ctx, pool(ctx, POOL_F32_35_0), g_f32(ctx, DIRECTION + 4), g_f32(ctx, sp + PRJ_START + 4), 1, 1);
    const f64 z = madd(ctx, ctx->fpr[31], g_f32(ctx, DIRECTION + 8), g_f32(ctx, sp + PRJ_START + 8), 0, 0);
    sf(ctx, 5, x); sf(ctx, 2, y); sf(ctx, 1, z);
    wf(ctx, sp + PRJ_END, x); wf(ctx, sp + PRJ_END + 4, y); wf(ctx, sp + PRJ_END + 8, z);
    wf(ctx, sp + PRJ_DELTA, (f32)(x - g_f32(ctx, pos)));
    wf(ctx, sp + PRJ_DELTA + 8, (f32)(z - g_f32(ctx, pos + 8)));
    wf(ctx, sp + PRJ_DELTA + 4, (f32)(y - g_f32(ctx, pos + 4)));
    guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + PRJ_DELTA);
    sf(ctx, 2, pool(ctx, POOL_F32_0_0));
    if (ctx->fpr[2] == ctx->fpr[1]) {
        copy_words(ctx, sp + PRJ_PLANE, pos, 3);
        copy_words(ctx, sp + PRJ_PLANE_NORMAL, DIRECTION, 3);
        guest_call(ctx, 0x803875F8u, 0, sp + PRJ_PLANE);
        result = 1;
    } else {
        u32 hit;
        if (ctx->fpr[2] == g_f32(ctx, DIRECTION) && ctx->fpr[2] == g_f32(ctx, DIRECTION + 8))
            hit = guest_call(ctx, PSO3_csnVecterUnder, sp + PRJ_START, flags);
        else hit = guest_call(ctx, PSO3_csnVector, sp + PRJ_START, sp + PRJ_END, flags);
        if (hit) {
            const u32 plane = g_u32(ctx, hit + 4);
            if (g_u32(ctx, plane + PLANE_FLAGS) & PLANE_SHADOW_RECEIVER) {
                copy_words(ctx, sp + PRJ_PLANE, plane, 6);
                guest_call(ctx, 0x803875F8u, 0, sp + PRJ_PLANE);
                result = 1;
            }
        }
    }
out:
    ctx->gpr[3] = result;
    restore_float(ctx, sp + 0x60, 31); load_regs(ctx, sp + 0x54, 29);
    port_frame_leave(ctx, 0x70);
}

/* Draw one layer using a vertical projection plane, under two pushed matrices. */
static void vertical_layer(CPUState* ctx, u32 sp, u32 pos, u32 local, u32 mode) {
    copy_words(ctx, sp + local, pos, 3);
    wf(ctx, sp + local + 12, pool(ctx, POOL_F32_0_0));
    wf(ctx, sp + local + 16, pool(ctx, POOL_F32_1_0));
    wf(ctx, sp + local + 20, pool(ctx, POOL_F32_0_0));
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, 0x803875F8u, 0, sp + local);
    guest_call(ctx, PSO3_Render_LayerPass, LAYERS, mode);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
}

/* 801925E4: shadow-layer render, optional two-axis surface projection, capture. */
void port_player_shadow_render2(CPUState* ctx) {
    const u32 self = ctx->gpr[3], sp = port_frame_enter(ctx, 0xb0);
    port_save_fpr(ctx, sp + 0xa0, 31); port_save_fpr(ctx, sp + 0x90, 30);
    save_regs(ctx, sp + 0x80, 28);
    ctx->gpr[29] = self; ctx->gpr[30] = 0;
    copy_words(ctx, sp + 0x20, G_PLAYER_SHADOW_VEC3_UP, 3);
    if (!g_u32(ctx, SD(-23992)) || !g_u32(ctx, self + SHADOW_TEXLIST_HOLDER)) goto out;
    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, SD(-23480)));
    ctx->gpr[31] = player;
    if (!player && !guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4)) goto out;
    guest_call(ctx, PSO3_TPlayerShadow_BeginShadowPass);
    sf(ctx, 1, pool(ctx, POOL_F32_100_0)); guest_call(ctx, PSO3_TPlayerShadow_SetShadowFloat);
    if (g_u32(ctx, SD(-21264))) g_w32(ctx, SD(-31152), 0);
    guest_call(ctx, PSO3_TPlayerShadow_SetProjectionDir, sp + 0x20);
    copy_words(ctx, sp + 0x14, G_PLAYER_SHADOW_VEC3_B, 3);
    g_w16(ctx, SD(-20032), 1);
    if (player) guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 0x14, player + PLAYER_SHADOW_POS);
    wf(ctx, sp + 0x18, (f32)(g_f32(ctx, sp + 0x18) + pool(ctx, POOL_F32_10_0)));
    u32 refresh = guest_call(ctx, PSO3_Scene_GetCurrentSubAndVec3, sp + 0x14, self + SHADOW_ORIGIN);
    ctx->gpr[28] = refresh;
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) || guest_call(ctx, PSO3_Scene_IsSubInList803f02e4)) refresh = ctx->gpr[28] = 1;
    if (refresh || g_u8(ctx, SD(-20030))) {
        g_w8(ctx, SD(-20030), 0);
        if (guest_call(ctx, PSO3_Scene_IsSubInList803f02e4)) {
            if (player) {
                guest_call(ctx, PSO3_Render_LayerPass, LAYERS, 2);
                if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 32) vertical_layer(ctx, sp, player + PLAYER_POS, 0x5c, 3);
            }
        } else if (player) {
            guest_call(ctx, PSO3_Render_LayerPass, LAYERS, 1);
            vertical_layer(ctx, sp, self + SHADOW_ORIGIN, 0x44, 4);
        }
    }
    guest_call(ctx, PSO3_TObject_RenderChildrenOpaque, LAYERS);
    if (player) vertical_layer(ctx, sp, self + SHADOW_ORIGIN, 0x2c, 5);
    g_w16(ctx, SD(-20032), 0);
    if (player) {
        ctx->gpr[28] = 0; sf(ctx, 30, pool(ctx, POOL_F32_0_0));
        for (unsigned axis = 0; axis < 2; ++axis) {
            const u32 cam = g_u32(ctx, SD(-23992));
            wf(ctx, sp + 0x24, ctx->fpr[30]);
            wf(ctx, sp + 0x20, (f32)(g_f32(ctx, player + PLAYER_POS) - g_f32(ctx, cam + CAM_POS_X)));
            sf(ctx, 1, (f32)(g_f32(ctx, player + PLAYER_POS_Z) - g_f32(ctx, cam + CAM_POS_Z)));
            wf(ctx, sp + 0x28, ctx->fpr[1]);
            guest_call(ctx, PSO3_fabsf_80013FE8); ctx->fpr[31] = ctx->fpr[1];
            sf(ctx, 1, g_f32(ctx, sp + 0x20)); guest_call(ctx, PSO3_fabsf_80013FE8);
            const int xmajor = ctx->fpr[1] >= ctx->fpr[31];
            const u32 zeroAt = (xmajor == (axis == 0)) ? sp + 0x28 : sp + 0x20;
            if (g_f32(ctx, zeroAt) != pool(ctx, POOL_F32_0_0)) wf(ctx, zeroAt, pool(ctx, POOL_F32_0_0));
            guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + 0x20);
            if (ctx->fpr[30] != ctx->fpr[1]) {
                guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + 0x20);
                guest_call(ctx, PSO3_TPlayerShadow_SetProjectionDir, sp + 0x20);
                guest_call(ctx, PSO3_Nj_PushMatrix_803881B4); guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
                guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 8, player + PLAYER_SHADOW_POS);
                const u32 projected = guest_call(ctx, PSO3_TPlayerShadow_ProjectOntoSurface, sp + 8, 0x4000);
                ctx->gpr[30] = projected;
                if (projected == 1) guest_call(ctx, PSO3_Render_LayerPass, LAYERS, 0);
                guest_call(ctx, PSO3_Nj_PopMatrix_80388200); guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            }
            if (ctx->gpr[30]) break;
            ctx->gpr[28] = axis + 1;
        }
    }
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4)) guest_call(ctx, PSO3_Battle_UpdatePhaseWindowBlend);
    guest_call(ctx, PSO3_TPlayerShadow_EndShadowPass);
    sf(ctx, 1, pool(ctx, POOL_F32_0_0)); guest_call(ctx, PSO3_TPlayerShadow_SetShadowFloat);
    if (g_u32(ctx, SD(-21264))) g_w32(ctx, SD(-31152), 1);
    guest_call(ctx, PSO3_TPlayerShadow_CopyFramebufferToTexture, g_u32(ctx, self + SHADOW_TEXLIST_HOLDER));
    guest_call(ctx, PSO3_TPlayerShadow_SetShadowTexture, g_u32(ctx, self + SHADOW_TEXLIST_HOLDER) + 0x1c);
out:
    restore_float(ctx, sp + 0xa0, 31); restore_float(ctx, sp + 0x90, 30);
    load_regs(ctx, sp + 0x80, 28); port_frame_leave(ctx, 0xb0);
}

void port_player_shadow_direction(CPUState* ctx) { /* 80192A2C */
    const u32 src = ctx->gpr[3]; port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, DIRECTION, src); port_frame_leave(ctx, 0x10);
}
void port_player_shadow_update(CPUState* ctx) { /* 80192A70: register callbacks */
    port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Global_Set5374, PSO3_Shadow_SetupLightMatrixAndTev);
    guest_call(ctx, PSO3_Global_Set5370, PSO3_Nj_ResetStateIfBit18);
    guest_call(ctx, PSO3_Global_Set536c, PSO3_Nj_SetTexListAndLoadTexNum2);
    port_frame_leave(ctx, 0x10);
}
void port_player_shadow_dtor(CPUState* ctx) { /* 80192AB0 */
    const u32 self = ctx->gpr[3], del = ctx->gpr[4], sp = port_frame_enter(ctx, 0x10);
    save_regs(ctx, sp + 8, 30); ctx->gpr[30] = self; ctx->gpr[31] = del;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE); g_w16(ctx, SD(-20032), 0);
        g_w8(ctx, SD(-20030), 0); g_w32(ctx, SD(-20040), 0);
        if (g_u32(ctx, self + SHADOW_LAYER_OBJ)) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + SHADOW_LAYER_OBJ)); g_w32(ctx, self + SHADOW_LAYER_OBJ, 0);
        }
        guest_call(ctx, PSO3_Global_Set5374, 0); guest_call(ctx, PSO3_Global_Set5370, 0); guest_call(ctx, PSO3_Global_Set536c, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)del > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self; load_regs(ctx, sp + 8, 30); port_frame_leave(ctx, 0x10);
}
void port_player_shadow_ctor(CPUState* ctx) { /* 80192B4C */
    const u32 self = ctx->gpr[3], sp = port_frame_enter(ctx, 0x10);
    save_regs(ctx, sp + 0xc, 31); ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE); g_w16(ctx, SD(-20032), 0); g_w8(ctx, SD(-20030), 0);
    if (!g_u32(ctx, SD(-20036))) {
        g_w32(ctx, SD(-20036), self); g_w32(ctx, self + SHADOW_TEXLIST_HOLDER, g_u32(ctx, SD(-20028)));
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
        if (obj) obj = guest_call(ctx, PSO3_Object_CtorThunk3, obj, 40, 1, g_u32(ctx, SD(-20564)));
        g_w32(ctx, self + SHADOW_LAYER_OBJ, obj);
        sf(ctx, 1, pool(ctx, POOL_F32_0_0)); sf(ctx, 0, pool(ctx, POOL_F32_1_0));
        for (unsigned i = 0; i < 6; ++i) wf(ctx, self + SHADOW_ORIGIN + i * 4, i == 4 ? ctx->fpr[0] : ctx->fpr[1]);
    }
    ctx->gpr[3] = self; load_regs(ctx, sp + 0xc, 31); port_frame_leave(ctx, 0x10);
}
void port_player_shadow_copy(CPUState* ctx) { /* 80192BFC */
    const u32 obj = ctx->gpr[3], sp = port_frame_enter(ctx, 0x20);
    save_regs(ctx, sp + 0x1c, 31); ctx->gpr[31] = obj;
    g_w32(ctx, sp + 0xc, g_u32(ctx, PO(-7360)));
    guest_call(ctx, SDK_GXSetZMode, 0, 7, 1);
    g_w32(ctx, sp + 8, g_u32(ctx, sp + 0xc));
    guest_call(ctx, SDK_GXSetCopyClear, sp + 8, 0xffffff);
    guest_call(ctx, SDK_GXSetTexCopySrc, 0, 0, 640, 480);
    guest_call(ctx, SDK_GXSetTexCopyDst, 640, 480, 4, 0);
    const u32 list = g_u32(ctx, obj + SHADOW_TEXLIST_HOLDER);
    const u32 dest = g_u32(ctx, g_u32(ctx, g_u32(ctx, list + TLENTRY_TEXTURE) + TEX_GX_HEADER) + GXHDR_IMAGE);
    guest_call(ctx, SDK_GXCopyTex, dest, 1); guest_call(ctx, SDK_GXPixModeSync);
    load_regs(ctx, sp + 0x1c, 31); port_frame_leave(ctx, 0x20);
}
