/* cull_vrender_c.c - per-class Render methods that first ask the object whether it is on screen
 * (draft port, tag cull_vrender_c).
 *
 * THE CULLING CALL. Every function here starts with the same virtual call:
 *     fn = *(*(obj + 0x18) + 0x28)        -- vtable pointer at object+0x18, slot 10 at vtable+0x28
 *     visible = fn(obj, f1 = draw distance, f2 = bounding-sphere radius)
 * and draws only when the answer is non-zero.  The two floats are the object's cull parameters:
 *   f1 = the maximum distance in front of the camera at which the object is still drawn,
 *   f2 = the radius of the object's bounding sphere (pushed outward at the screen edge so an object
 *        that only just pokes in at the left/right edge is still drawn).
 * The slot's function tests the object's position (obj+0x38) in camera space against the screen (see
 * cull_tests.c: depth 0..-f1, then the projected sphere edge against screen x 0..640).  For a
 * widescreen mod, the 640.0 / 0.0 screen-edge constants live in those test functions; the per-object
 * values (400.0 / 20.0 pool constants, or fields in the object) are named below.
 * r4 is not an argument of the call, but the original leaves its caller's r4 in it; it is passed on
 * unchanged here (guest_call would otherwise pass 0).
 *
 * Callee-saved registers are never touched (C locals only).  Everything that draws (Nj_* / GX) is a
 * host-side effect.  r2 = 0x80587340 (GUEST_R2, float pool), r13 = 0x80581F20 (small data). */
#include "port.h"
#include "layout.h"

#define R13 0x80581F20u

/* ---- callees ---- */
static const u32 K_Nj_PushMatrix         = PSO3_Nj_PushMatrix_803881B4;
static const u32 K_Nj_PopMatrix          = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Nj_PushMatrixFrom     = PSO3_Nj_PushMatrixFrom_80387E78;   /* (0 = current) */
static const u32 K_Nj_Translate          = PSO3_Nj_Translate_80388288;   /* (vec3*) */
static const u32 K_Nj_TranslateV         = PSO3_Nj_TranslateV_80387300;   /* (0, vec3*) */
static const u32 K_Nj_TranslateM         = PSO3_Nj_TranslateM_80387CA8;   /* (0, f1 x, f2 y, f3 z) */
static const u32 K_Nj_RotateY            = PSO3_Nj_RotateY_80387898;   /* (0, angle) */
static const u32 K_Nj_Scale              = PSO3_Nj_Scale_803871E0;   /* (0, f1 x, f2 y, f3 z) */
static const u32 K_Nj_SetTexList         = PSO3_Nj_SetTexList_80388E20;
static const u32 K_Nj_DrawObject         = PSO3_Nj_DrawObject_80389B50;
static const u32 K_Nj_DrawObjectEnvMap   = PSO3_Nj_DrawObjectEnvMap_80393ADC;
static const u32 K_Nj_DrawMotion         = PSO3_Nj_DrawMotion_8038AFF0;   /* (object, motion, f1 frame) */
static const u32 K_Nj_SetMotionCallback  = PSO3_Nj_SetMotionCallback_80394100;
static const u32 K_Nj_MotionRotAltInterpOn  = PSO3_Nj_MotionRotAltInterpOn_80393FE4;
static const u32 K_Nj_MotionRotAltInterpOff = PSO3_Nj_MotionRotAltInterpOff_80393FF0;
static const u32 K_BinModel_GetMotion    = PSO3_BinModel_GetMotion;   /* (bin model, index) */
static const u32 K_BinModel_GetEntryAux0C = PSO3_BinModel_GetEntryAux0C_8001B69C;  /* (bin model, index) -> texture list */
static const u32 K_BinModel_GetEntry     = PSO3_BinModel_GetEntry_8001B6B0;   /* (bin model, index) -> object tree */
static const u32 K_Fog_Disable           = PSO3_Fog_Disable_800FB938;
static const u32 K_Fog_Enable            = PSO3_Fog_Enable_800FB95C;
static const u32 K_TObjEnemyBase_ApplyObjectLighting = PSO3_TObjEnemyBase_ApplyObjectLighting_8008EDA0;
static const u32 K_Light_ApplySceneLight = PSO3_Light_ApplySceneLight_8008ECB8;
static const u32 K_TObjMotion_DrawSkinned = PSO3_TObjMotion_DrawSkinned;
static const u32 K_TObjFlyCom_IsField84Zero = PSO3_TObjFlyCom_IsField84Zero;
static const u32 K_TObjCityMoji_ScrollUv = PSO3_TObjCityMoji_ScrollUv;
static const u32 K_RotateY_Thunk         = PSO3_Nj_RotateY_Thunk;   /* motion callback: rotates by a stored angle when a counter == 6 */

/* ---- common object layout (all TObject-derived classes here) ---- */
enum {
    OBJ_VTABLE  = 0x18,   /* u32: vtable pointer; slot 10 (+0x28) = the on-screen test */
    OBJ_TEXLIST = 0x24,   /* u32: texture list of the model */
    OBJ_MODEL   = 0x34,   /* u32: Ninja object tree to draw */
    OBJ_POS     = 0x38,   /* f32[3]: world position */
    OBJ_ANGLE_Y = 0x60,   /* s32: yaw (Ninja angle units) */
    VT_ONSCREEN = 0x28    /* vtable slot 10 */
};

/* float constants of the guest pool (r2 = GUEST_R2) used below */
#define POOL_F32_1_0_LOBBY   (GUEST_R2 - 0x4AE0u)   /* f32 1.0: uniform-scale y factor (lobby main) */
#define POOL_F32_1_0_KABOCHA (GUEST_R2 - 0x4AC8u)   /* f32 1.0: uniform-scale y factor (pumpkin) */
#define POOL_F32_0_0         (GUEST_R2 - 0x32A8u)   /* f32 0.0 */
#define POOL_JUKEBOX_DIST    (GUEST_R2 - 0x2C24u)   /* f32 400.0: cull distance */
#define POOL_JUKEBOX_RADIUS  (GUEST_R2 - 0x2C20u)   /* f32 20.0: cull radius */
#define POOL_WARPOFF_DIST    (GUEST_R2 - 0x2C18u)   /* f32 400.0 */
#define POOL_WARPOFF_RADIUS  (GUEST_R2 - 0x2C14u)   /* f32 20.0 */
#define POOL_MOJI_DIST       (GUEST_R2 - 0x2C10u)   /* f32 400.0 */
#define POOL_MOJI_RADIUS     (GUEST_R2 - 0x2C0Cu)   /* f32 20.0 */
#define POOL_FLYCOM_DIST     (GUEST_R2 - 0x2BE8u)   /* f32 400.0 */
#define POOL_FLYCOM_RADIUS   (GUEST_R2 - 0x2BE4u)   /* f32 20.0 */

/* TObjCityMoji field: scroll parameter handed to CityMoji_ScrollUv */
enum { CITYMOJI_SCROLL = 0x84 };

static void set_fpr(CPUState* ctx, int n, f32 v) { ctx->fpr[n] = v; ctx->ps1[n] = v; }

/* the virtual on-screen test: slot 10 of the object's vtable, f1 = distance, f2 = radius */
static u32 cull_test(CPUState* ctx, u32 obj, u32 r4, f32 dist, f32 radius) {
    set_fpr(ctx, 1, dist);
    set_fpr(ctx, 2, radius);
    ctx->gpr[12] = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_ONSCREEN);
    return guest_call(ctx, ctx->gpr[12], obj, r4);
}

/* translate to the object position, then yaw (the common draw prologue after PushMatrix) */
static void place_object(CPUState* ctx, u32 obj) {
    guest_call(ctx, K_Nj_Translate, obj + OBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + OBJ_ANGLE_Y));
}

/* the common "texture list, push, move, draw model, pop" body */
static void draw_simple_model(CPUState* ctx, u32 obj) {
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, obj + OBJ_TEXLIST));
    guest_call(ctx, K_Nj_PushMatrix);
    place_object(ctx, obj);
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, obj + OBJ_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
}

/* ======================================================================================== */

/* PSO3_TObjLobbyMain_Render (original: 0x801D0F58, 59 instr, frame 0x10) - the lobby's main model.
 * Nothing without the global lobby texture list (r13-0x49AC).  Culling: distance = obj+0xC0, radius =
 * obj+0xC4 (per object).  Visible: push matrix, move to the position, yaw; unless the mode (+0xC8) is
 * 2, scale uniformly by +0xD4 (y scale 1.0); set the lobby texture list; look up the model index
 * (s16 +0xD0) in the table at 0x80413E58: table value 6 draws the plain object, any other value draws
 * it animated (motion fetched with that table value, frame = +0xB0).  Pop matrix. */
void port_TObjLobbyMain_Render_cull_vrender_c(CPUState* ctx) {
    enum { F_CULL_DIST = 0xC0, F_CULL_RADIUS = 0xC4, F_MODE = 0xC8, F_MODEL_IDX = 0xD0, F_SCALE = 0xD4, F_FRAME = 0xB0 };
    const u32 K_LobbyTexList = R13 - 0x49ACu, K_LobbyBinModel = R13 - 0x49B0u, K_ModelKindTable = G_LOBBY_ENTRY_KIND_TABLE;
    const u32 obj = ctx->gpr[3], r4 = ctx->gpr[4];
    /* no lobby texture list loaded yet: draw nothing */
    if (g_u32(ctx, K_LobbyTexList) == 0) return;
    /* ask the object's on-screen test (vtable slot 10) */
    if (cull_test(ctx, obj, r4, g_f32(ctx, obj + F_CULL_DIST), g_f32(ctx, obj + F_CULL_RADIUS)) == 0) return;
    /* new matrix, move to position + yaw */
    guest_call(ctx, K_Nj_PushMatrix);
    place_object(ctx, obj);
    /* uniform scale unless mode 2 */
    if (g_s32(ctx, obj + F_MODE) != 2) {
        set_fpr(ctx, 1, g_f32(ctx, obj + F_SCALE));
        set_fpr(ctx, 2, g_f32(ctx, POOL_F32_1_0_LOBBY));      /* 1.0 */
        ctx->fpr[3] = ctx->fpr[1];
        guest_call(ctx, K_Nj_Scale, 0);
    }
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, K_LobbyTexList));
    /* model kind from the table: 6 = static object, otherwise animated */
    const s32 idx = g_s16(ctx, obj + F_MODEL_IDX);
    const u32 kind = g_u32(ctx, K_ModelKindTable + (u32)(idx << 2));
    const u32 bin = g_u32(ctx, K_LobbyBinModel);
    if ((s32)kind == 6) {
        guest_call(ctx, K_Nj_DrawObject, guest_call(ctx, K_BinModel_GetEntry, bin, (u32)idx));
    } else {
        const u32 motion = guest_call(ctx, K_BinModel_GetMotion, bin, kind);
        const u32 entry = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, K_LobbyBinModel), (u32)g_s16(ctx, obj + F_MODEL_IDX));
        set_fpr(ctx, 1, g_f32(ctx, obj + F_FRAME));
        guest_call(ctx, K_Nj_DrawMotion, entry, motion);
    }
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TObjKabochaLobby_Render (original: 0x801D1B5C, 45 instr, frame 0x10) - the lobby pumpkin.
 * Needs mode (+0xC8) != 0 and the global at r13-0x4994 non-null.  Culling: distance = obj+0xC0,
 * radius = obj+0xC4.  Visible: fog off, texture list, push, move+yaw, scale uniformly by +0xCC (y 1.0)
 * unless the mode is 3, draw the model, pop, fog on. */
void port_TObjKabochaLobby_Render_cull_vrender_c(CPUState* ctx) {
    enum { F_CULL_DIST = 0xC0, F_CULL_RADIUS = 0xC4, F_MODE = 0xC8, F_SCALE = 0xCC };
    const u32 obj = ctx->gpr[3], r4 = ctx->gpr[4];
    /* mode 0 = hidden */
    if (g_s32(ctx, obj + F_MODE) == 0) return;
    if (g_u32(ctx, R13 - 0x4994u) == 0) return;
    if (cull_test(ctx, obj, r4, g_f32(ctx, obj + F_CULL_DIST), g_f32(ctx, obj + F_CULL_RADIUS)) == 0) return;
    /* draw without fog */
    guest_call(ctx, K_Fog_Disable);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, obj + OBJ_TEXLIST));
    guest_call(ctx, K_Nj_PushMatrix);
    place_object(ctx, obj);
    if (g_s32(ctx, obj + F_MODE) != 3) {
        set_fpr(ctx, 1, g_f32(ctx, obj + F_SCALE));
        set_fpr(ctx, 2, g_f32(ctx, POOL_F32_1_0_KABOCHA));      /* 1.0 */
        ctx->fpr[3] = ctx->fpr[1];
        guest_call(ctx, K_Nj_Scale, 0);
    }
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, obj + OBJ_MODEL));
    guest_call(ctx, K_Nj_PopMatrix);
    /* fog back on */
    guest_call(ctx, K_Fog_Enable);
}

/* PSO3_TObjLaboDesignBase_Render (original: 0x801D80D4, 83 instr, frame 0x50) - laboratory decoration
 * base class.  First call ever: copies the 24-word table at 0x8046C6E0 (8 pointer-to-member entries of
 * 12 bytes) to 0x8046C740 and sets the latch byte r13-0x4948 (the copy is the class's method table,
 * indexed by the object's state).  Culling: distance = obj+0xB4, radius = obj+0xB8.  Only when the
 * test returns exactly 1, the object's state method (+0xB0 selects the entry) is called through the
 * member pointer with r3 = the object (the method does the actual drawing). */
void port_TObjLaboDesignBase_Render(CPUState* ctx) {
    enum { F_CULL_DIST = 0xB4, F_CULL_RADIUS = 0xB8, F_STATE = 0xB0 };
    const u32 K_Latch = R13 - 0x4948u, K_Base = 0x80470000u - 0x3AF0u;
    const u32 K_SrcTable = K_Base + 0x1D0u, K_DstTable = K_Base + 0x230u;
    const u32 obj = ctx->gpr[3];
    u32 r4 = 0x80470000u;                                       /* the lis value, when the copy is skipped */
    /* first call: copy the member-pointer table once */
    if (g_s8(ctx, K_Latch) == 0) {
        u32 tmp[24];
        for (int i = 0; i < 24; i++) tmp[i] = g_u32(ctx, K_SrcTable + 4u * (u32)i);
        for (int i = 0; i < 24; i++) g_w32(ctx, K_DstTable + 4u * (u32)i, tmp[i]);
        g_w8(ctx, K_Latch, 1);
        r4 = tmp[22];                                           /* last r4 load: +0x228 */
    }
    /* only an exact 1 from the on-screen test runs the state method */
    if (cull_test(ctx, obj, r4, g_f32(ctx, obj + F_CULL_DIST), g_f32(ctx, obj + F_CULL_RADIUS)) == 1) {
        /* __ptmf_scall: entry {delta, vtable offset (<0: plain function), function / vptr offset} */
        const u32 pm = K_DstTable + g_u32(ctx, obj + F_STATE) * 12u;
        const u32 delta = g_u32(ctx, pm), vtoff = g_u32(ctx, pm + 4), fn = g_u32(ctx, pm + 8);
        const u32 self = obj + delta;
        ctx->gpr[12] = (s32)vtoff < 0 ? fn : g_u32(ctx, g_u32(ctx, self + fn) + vtoff);
        guest_call(ctx, ctx->gpr[12], self);
    }
}

/* Shared body of TFlagB8Setter_Render / TObjNpcWalkingMeka_Hero_Render (identical code).
 * Culling: distance = obj+0x398, radius = obj+0x39C.  Drawn only when visible and the flag
 * +0x390 == 1: object lighting applied, bit 0 of the global render flags (r13-0x3194) set, texture
 * list, push from the current matrix, translate by the position, yaw; env-mapped draw of the model
 * when +0x394 != 0, else the skinned motion draw; pop, render flag bit cleared, scene light restored. */
static void render_lit_skinned(CPUState* ctx) {
    enum { F_CULL_DIST = 0x398, F_CULL_RADIUS = 0x39C, F_ENABLED = 0x390, F_ENVMAP = 0x394 };
    const u32 K_RenderFlags = R13 - 0x3194u;
    const u32 obj = ctx->gpr[3], r4 = ctx->gpr[4];
    if (cull_test(ctx, obj, r4, g_f32(ctx, obj + F_CULL_DIST), g_f32(ctx, obj + F_CULL_RADIUS)) == 0) return;
    /* only drawn while the enabled flag is exactly 1 */
    if (g_s32(ctx, obj + F_ENABLED) != 1) return;
    /* lighting + render-flag bit 0 for the draw */
    guest_call(ctx, K_TObjEnemyBase_ApplyObjectLighting, obj);
    g_w32(ctx, K_RenderFlags, g_u32(ctx, K_RenderFlags) | 1u);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, obj + OBJ_TEXLIST));
    guest_call(ctx, K_Nj_PushMatrixFrom, 0);
    guest_call(ctx, K_Nj_TranslateV, 0, obj + OBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + OBJ_ANGLE_Y));
    if (g_s32(ctx, obj + F_ENVMAP) != 0) guest_call(ctx, K_Nj_DrawObjectEnvMap, g_u32(ctx, obj + OBJ_MODEL));
    else guest_call(ctx, K_TObjMotion_DrawSkinned, obj);
    guest_call(ctx, K_Nj_PopMatrix);
    /* restore render flags and scene light */
    g_w32(ctx, K_RenderFlags, g_u32(ctx, K_RenderFlags) & ~1u);
    guest_call(ctx, K_Light_ApplySceneLight);
}

/* PSO3_TFlagB8Setter_Render (original: 0x80271D38, 49 instr, frame 0x10) - see render_lit_skinned. */
void port_TFlagB8Setter_Render(CPUState* ctx) { render_lit_skinned(ctx); }

/* PSO3_TObjNpcWalkingMeka_Hero_Render (original: 0x80272358, 57 instr, frame 0x10) - see render_lit_skinned. */
void port_TObjNpcWalkingMeka_Hero_Render(CPUState* ctx) { render_lit_skinned(ctx); }

/* Shared body of TOFlyMekaDark_Render / TOFlyMekaHero_Render (same code, different two globals).
 * Culling: distance = obj+0xC0, radius = obj+0xC4.  Visible: push; translate (0.0, +0xF0 height, 0.0);
 * translate to the position; yaw = +0x60, minus +0x104 while the phase (s16 +0x100) is 3 or 4; texture
 * list; the two globals (counter = 0, angle = +0x104) set up the motion callback RotateY_Thunk; the
 * tree (+0x34) drawn as a motion (+0xBC, frame +0xB0); callback cleared; pop. */
static void render_flymeka(CPUState* ctx, u32 g_counter, u32 g_angle) {
    enum { F_CULL_DIST = 0xC0, F_CULL_RADIUS = 0xC4, F_HEIGHT = 0xF0, F_PHASE = 0x100, F_ROLL = 0x104, F_MOTION = 0xBC, F_FRAME = 0xB0 };
    const u32 obj = ctx->gpr[3], r4 = ctx->gpr[4];
    if (cull_test(ctx, obj, r4, g_f32(ctx, obj + F_CULL_DIST), g_f32(ctx, obj + F_CULL_RADIUS)) == 0) return;
    /* lift by the height field, then move to position */
    guest_call(ctx, K_Nj_PushMatrix);
    set_fpr(ctx, 1, g_f32(ctx, POOL_F32_0_0));            /* 0.0 */
    set_fpr(ctx, 2, g_f32(ctx, obj + F_HEIGHT));
    ctx->fpr[3] = ctx->fpr[1];
    guest_call(ctx, K_Nj_TranslateM, 0);
    guest_call(ctx, K_Nj_Translate, obj + OBJ_POS);
    /* yaw; phases 3 and 4 subtract the roll angle */
    const s32 phase = g_s16(ctx, obj + F_PHASE);
    if (phase < 5 && phase >= 3)
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + OBJ_ANGLE_Y) - g_u32(ctx, obj + F_ROLL));
    else
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + OBJ_ANGLE_Y));
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, obj + OBJ_TEXLIST));
    /* set up the motion callback (rotate by roll angle) and draw the animated tree */
    g_w32(ctx, g_counter, 0);
    g_w32(ctx, g_angle, g_u32(ctx, obj + F_ROLL));
    guest_call(ctx, K_Nj_SetMotionCallback, K_RotateY_Thunk);
    set_fpr(ctx, 1, g_f32(ctx, obj + F_FRAME));
    guest_call(ctx, K_Nj_DrawMotion, g_u32(ctx, obj + OBJ_MODEL), g_u32(ctx, obj + F_MOTION));
    /* clear the callback again */
    guest_call(ctx, K_Nj_SetMotionCallback, 0);
    guest_call(ctx, K_Nj_PopMatrix);
}

/* PSO3_TOFlyMekaDark_Render (original: 0x802E04D4, 57 instr, frame 0x10): callback globals r13-0x3D60 / r13-0x3D5C. */
void port_TOFlyMekaDark_Render(CPUState* ctx) { render_flymeka(ctx, R13 - 0x3D60u, R13 - 0x3D5Cu); }

/* PSO3_TOFlyMekaHero_Render (original: 0x802E0740, 57 instr, frame 0x10): callback globals r13-0x3D6C / r13-0x3D68. */
void port_TOFlyMekaHero_Render(CPUState* ctx) { render_flymeka(ctx, R13 - 0x3D6Cu, R13 - 0x3D68u); }

/* PSO3_TObjJukeBox_Render (original: 0x8030E140, 29 instr, frame 0x10) - the jukebox model.
 * Culling: distance 400.0 (pool r2-0x2C24), radius 20.0 (pool r2-0x2C20).  Visible: draw the model. */
void port_TObjJukeBox_Render_cull_vrender_c(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], r4 = ctx->gpr[4];
    if (cull_test(ctx, obj, r4, g_f32(ctx, POOL_JUKEBOX_DIST), g_f32(ctx, POOL_JUKEBOX_RADIUS)) != 0) draw_simple_model(ctx, obj);
}

/* PSO3_TObjCityWarpOff_Render (original: 0x8030E65C, 30 instr, frame 0x10) - the inactive city warp.
 * Culling: distance 400.0 (pool r2-0x2C18), radius 20.0 (r2-0x2C14).  Visible: draw the model. */
void port_TObjCityWarpOff_Render(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], r4 = ctx->gpr[4];
    if (cull_test(ctx, obj, r4, g_f32(ctx, POOL_WARPOFF_DIST), g_f32(ctx, POOL_WARPOFF_RADIUS)) != 0) draw_simple_model(ctx, obj);
}

/* PSO3_TObjCityMoji_Render (original: 0x8030E984, 39 instr, frame 0x10) - the scrolling city sign.
 * Culling: distance 400.0 (r2-0x2C10), radius 20.0 (r2-0x2C0C).  Visible: scroll the UVs
 * (CityMoji_ScrollUv(obj, +0x84)), then draw the model. */
void port_TObjCityMoji_Render(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], r4 = ctx->gpr[4];
    if (cull_test(ctx, obj, r4, g_f32(ctx, POOL_MOJI_DIST), g_f32(ctx, POOL_MOJI_RADIUS)) == 0) return;
    guest_call(ctx, K_TObjCityMoji_ScrollUv, obj, g_u32(ctx, obj + CITYMOJI_SCROLL));
    draw_simple_model(ctx, obj);
}

/* PSO3_TObjFlyCom_Render (original: 0x803114C0, 84 instr, frame 0x10) - the flying communicator.
 * NOTE: lies above 0x80317000, possibly outside the port dispatch range.
 * Culling: distance 400.0 (r2-0x2BE8), radius 20.0 (r2-0x2BE4).  Visible: push, move+yaw; global bin
 * model r13-0x3A58.  If field +0x84 == 0: rotation interpolation alt mode on; parts 0 and 1 are each
 * drawn as motion (texture list = GetEntryAux0C(part); motion index = part; frame +0xAC for part 0,
 * +0xB0 for part 1); mode off.  Else: part 2 drawn as a plain object, then (alt mode on) part 1 drawn
 * with motion 2, frame +0xB0; mode off.  Pop. */
void port_TObjFlyCom_Render(CPUState* ctx) {
    enum { F_FRAME0 = 0xAC, F_FRAME1 = 0xB0 };
    const u32 K_BinModel = R13 - 0x3A58u;
    const u32 obj = ctx->gpr[3], r4 = ctx->gpr[4];
    if (cull_test(ctx, obj, r4, g_f32(ctx, POOL_FLYCOM_DIST), g_f32(ctx, POOL_FLYCOM_RADIUS)) == 0) return;
    guest_call(ctx, K_Nj_PushMatrix);
    place_object(ctx, obj);
    /* field +0x84 == 0: two animated parts; else a static part plus one animated part */
    if (guest_call(ctx, K_TObjFlyCom_IsField84Zero, obj) != 0) {
        guest_call(ctx, K_Nj_MotionRotAltInterpOn);
        for (u32 part = 0; part < 2; part++) {
            guest_call(ctx, K_Nj_SetTexList, guest_call(ctx, K_BinModel_GetEntryAux0C, g_u32(ctx, K_BinModel), part));
            const u32 motion = guest_call(ctx, K_BinModel_GetMotion, g_u32(ctx, K_BinModel), part);
            const u32 entry = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, K_BinModel), part);
            set_fpr(ctx, 1, g_f32(ctx, obj + (part == 0 ? F_FRAME0 : F_FRAME1)));
            guest_call(ctx, K_Nj_DrawMotion, entry, motion);
        }
        guest_call(ctx, K_Nj_MotionRotAltInterpOff);
    } else {
        guest_call(ctx, K_Nj_SetTexList, guest_call(ctx, K_BinModel_GetEntryAux0C, g_u32(ctx, K_BinModel), 2));
        guest_call(ctx, K_Nj_DrawObject, guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, K_BinModel), 2));
        guest_call(ctx, K_Nj_MotionRotAltInterpOn);
        guest_call(ctx, K_Nj_SetTexList, guest_call(ctx, K_BinModel_GetEntryAux0C, g_u32(ctx, K_BinModel), 1));
        const u32 motion = guest_call(ctx, K_BinModel_GetMotion, g_u32(ctx, K_BinModel), 2);
        const u32 entry = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, K_BinModel), 1);
        set_fpr(ctx, 1, g_f32(ctx, obj + F_FRAME1));
        guest_call(ctx, K_Nj_DrawMotion, entry, motion);
        guest_call(ctx, K_Nj_MotionRotAltInterpOff);
    }
    guest_call(ctx, K_Nj_PopMatrix);
}
