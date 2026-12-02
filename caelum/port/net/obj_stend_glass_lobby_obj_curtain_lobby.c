/* online7.c - online/lobby: the lobby decoration objects (Kabocha = pumpkin, StendGlass = stained glass,
 * Curtain, Wedding, Tree, Particle, Suisou = water tank): their constructors, destructors, factories,
 * model load/release, per-frame update (a small fade state machine in field 0xC8 with the fade value in
 * 0xCC) and render. See port.h for the rules of a port.
 *
 * Common object layout (offsets from the object pointer r3):
 *   +0x00 u32 class word (read from an r13 global), +0x18 vtable pointer, +0x24 model handle,
 *   +0x34 model data pointer, +0x38 position (3 floats), +0x60 Y rotation, +0xC8 fade state
 *   (0 = hidden, 1 = fading out, 2 = fading in, 3 = fully shown), +0xCC fade value (float),
 *   +0xD0 the lobby mode this object is shown in.
 * The lobby mode itself comes from 0x801D093C (the lobby mode getter). */

#include "port.h"

#include "layout.h"

/* `lis rX, hi` followed by `addi rY, rX, lo` (both as the disassembly prints them: signed) */
#define LISADDI(hi, lo) ((((u32)(hi) & 0xFFFFu) << 16) + (u32)(s32)(lo))

/* Lobby object fields (offsets from the object pointer) */
enum {
    LOBBYOBJ_VTABLE      = 0x18,   /* vtable pointer; virtual slot +0x1C is called by the constructors */
    LOBBYOBJ_MODEL       = 0x24,   /* model handle */
    LOBBYOBJ_MODEL_DATA  = 0x34,   /* model data pointer */
    LOBBYOBJ_POS         = 0x38,   /* position, 3 floats */
    LOBBYOBJ_ROT_Y       = 0x60,   /* Y rotation */
    LOBBYOBJ_FADE_STATE  = 0xC8,   /* fade state, see LOBBY_FADE_* */
    LOBBYOBJ_FADE_VALUE  = 0xCC,   /* f32 fade value (scale / alpha) */
    LOBBYOBJ_MODE        = 0xD0,   /* the lobby mode this object is shown in */
    LOBBYOBJ_EMITTER     = 0xD4,   /* particle objects: the particle emitter */
    LOBBYOBJ_WEDDING_SCROLL = 0xB0, /* wedding: f32 scrolling value of the second model part */
    LOBBYOBJ_PARAM_MODE  = 0x84,   /* object param: which lobby mode it belongs to */
    LOBBYOBJ_PARAM_FRAME = 0x68,   /* particle param: f32 emitter frame */
    LOBBYOBJ_PARAM_SELECT = 0x70,  /* particle param: f32 selector (1/2/3) */
    LOBBYOBJ_PARAM_FLAG_A = 0x88,  /* particle param: 1 sets a flag bit */
    LOBBYOBJ_PARAM_FLAG_B = 0x8C,  /* particle param: 1 sets flag bit 0x2000 */
    LOBBYOBJ_VSLOT_INIT  = 0x1C    /* vtable slot called by the constructor head */
};

/* Fade states (LOBBYOBJ_FADE_STATE) */
enum {
    LOBBY_FADE_HIDDEN = 0,
    LOBBY_FADE_OUT    = 1,
    LOBBY_FADE_IN     = 2,
    LOBBY_FADE_SHOWN  = 3
};

/* Constant pool floats */
#define LOBBY_STEND_FADE_MAX     CONST_POOL(-0x4a20)   /* f32 1.0 */
#define LOBBY_STEND_FADE_STEP    CONST_POOL(-0x4a1c)   /* f32 0.1 */
#define LOBBY_STEND_FADE_MIN     CONST_POOL(-0x4a18)   /* f32 0.0 */
#define LOBBY_CURTAIN_FADE_MAX   CONST_POOL(-0x49f8)   /* f32 1.0 */
#define LOBBY_CURTAIN_FADE_STEP  CONST_POOL(-0x49f4)   /* f32 0.1 */
#define LOBBY_CURTAIN_FADE_MIN   CONST_POOL(-0x49f0)   /* f32 0.0 */
#define LOBBY_WEDDING_FADE_MAX   CONST_POOL(-0x49e8)   /* f32 1.0 (also the Y scale) */
#define LOBBY_WEDDING_FADE_STEP  CONST_POOL(-0x49e4)   /* f32 0.1 */
#define LOBBY_WEDDING_FADE_MIN   CONST_POOL(-0x49e0)   /* f32 0.0 (also the initial scroll value) */
#define LOBBY_WEDDING_SCROLL_STEP CONST_POOL(-0x49dc)  /* f32 2.0 */
#define LOBBY_KABOCHA_FADE_INIT  CONST_POOL(-0x4ac8)   /* f32 1.0 */
#define LOBBY_PARTICLE_FADE_STEP CONST_POOL(-0x4970)   /* f32 0.1 */
#define LOBBY_PARTICLE_FADE_MAX  CONST_POOL(-0x496c)   /* f32 1.0 */
#define LOBBY_PARTICLE_FADE_MIN  CONST_POOL(-0x4968)   /* f32 0.0 (also the selector threshold) */

void port_TObjKabochaLobby_Dtor(CPUState* ctx);
void port_TObjKabochaLobby_Ctor(CPUState* ctx);
void port_TObjStendGlassLobby_Render(CPUState* ctx);
void port_TObjStendGlassLobby_Update(CPUState* ctx);
void port_TObjStendGlassLobby_InitFromParams(CPUState* ctx);
void port_TObjStendGlassLobby_Create(CPUState* ctx);
void port_TObjStendGlassLobby_ReleaseModel(CPUState* ctx);
void port_TObjStendGlassLobby_LoadModel(CPUState* ctx);
void port_TObjStendGlassLobby_Dtor(CPUState* ctx);
void port_TObjStendGlassLobby_Ctor(CPUState* ctx);
void port_TObjCurtainLobby_GetLobbyModeClamped(CPUState* ctx);
void port_TObjCurtainLobby_Render(CPUState* ctx);
void port_TObjCurtainLobby_Update(CPUState* ctx);
void port_TObjCurtainLobby_Create(CPUState* ctx);
void port_TObjCurtainLobby_ReleaseModel(CPUState* ctx);
void port_TObjCurtainLobby_LoadModel(CPUState* ctx);
void port_TObjCurtainLobby_Dtor(CPUState* ctx);
void port_TObjCurtainLobby_Ctor(CPUState* ctx);
void port_TObjWeddingLobby_Render(CPUState* ctx);
void port_TObjWeddingLobby_Update(CPUState* ctx);
void port_TObjWeddingLobby_Create(CPUState* ctx);
void port_TObjWeddingLobby_ReleaseModel(CPUState* ctx);
void port_TObjWeddingLobby_LoadModel(CPUState* ctx);
void port_TObjWeddingLobby_Dtor(CPUState* ctx);
void port_TObjWeddingLobby_Ctor(CPUState* ctx);
void port_TObjTreeLobby_ReleaseModel(CPUState* ctx);
void port_TObjTreeLobby_LoadModel(CPUState* ctx);
void port_TObjParticleLobby_GetLobbyModeMapped(CPUState* ctx);
void port_TObjParticleLobby_Update(CPUState* ctx);
void port_TObjParticleLobby_InitFromParams(CPUState* ctx);
void port_TObjParticleLobby_Create(CPUState* ctx);
void port_TObjParticleLobby_Dtor(CPUState* ctx);
void port_TObjParticleLobby_Ctor(CPUState* ctx);
void port_TObjSuisouLobby_ClassShutdown(CPUState* ctx);

/* ---- callees ---- */
static const u32 K_LobbyBase_Ctor        = PSO3_TObjFlyerBase_Ctor;   /* (obj) */
static const u32 K_LobbyBase_Dtor        = PSO3_TObjFlyerBase_Dtor;   /* (obj, 0) */
static const u32 K_Obj_Free              = PSO3_Heap_Free;   /* (obj) */
static const u32 K_Obj_Alloc             = PSO3_Heap_Alloc_80134514;   /* (size) -> memory or 0 */
static const u32 K_GetLobbyMode          = PSO3_Lobby_GetValidMode598C;
static const u32 K_GetLobbyModelData     = PSO3_Global_Get49b4;
static const u32 K_IsRenderPass          = PSO3_Global5CF4_ActiveAndModeNot2or4;   /* 1 = the object must draw this frame */
static const u32 K_Gx_Begin              = PSO3_Fog_Disable_800FB938;
static const u32 K_Gx_End                = PSO3_Fog_Enable_800FB95C;
static const u32 K_Nj_SetModel           = PSO3_Nj_SetTexList_80388E20;
static const u32 K_Nj_PushMatrix         = PSO3_Nj_PushMatrix_803881B4;
static const u32 K_Nj_PopMatrix          = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Nj_Translate          = PSO3_Nj_Translate_80388288;
static const u32 K_Nj_RotateY            = PSO3_Nj_RotateY_80387898;
static const u32 K_Nj_Scale              = PSO3_Nj_Scale_803871E0;
static const u32 K_Nj_DrawObject         = PSO3_Nj_DrawObject_80389B50;
static const u32 K_Res_Release           = PSO3_TBinModel_Release;   /* (res, 1) */
static const u32 K_Res_Alloc             = PSO3_SysAlloc_8002C654;   /* (size) */
static const u32 K_Res_Load              = PSO3_TBinModel_LoadByName_8001C990;   /* (mem, 5, name, 0, 0, 0, 0) */
static const u32 K_Res_GetEntry          = PSO3_BinModel_GetMotion;   /* (res, index) */
static const u32 K_Res_GetEntryData      = PSO3_BinModel_GetEntry_8001B6B0;   /* (res, index) */
static const u32 K_Nj_DrawModelAlpha     = PSO3_Nj_DrawMotion_8038AFF0;   /* (data, alpha f1, entry) */
static const u32 K_UIObject_MarkForDelete = PSO3_UIObject_MarkForDelete_80017B74;
static const u32 K_Particle_Create       = PSO3_Particle_CreateFlag0;   /* (pos, 1) */
static const u32 K_Particle_SetFrame     = PSO3_Particle_GetDefPtr;   /* (particle, frame) */
static const u32 K_Particle_SetFlags     = PSO3_Object_Or2c;   /* (particle, flags) */
static const u32 K_Particle_SetPos       = PSO3_TObj_SetPos70;   /* (particle, pos) */
static const u32 K_Particle_Start        = PSO3_Flags2C_Set1;   /* (particle) */
static const u32 K_Particle_SetAlpha     = PSO3_TObj_SetXY40;   /* (particle, f1, f2) */
static const u32 K_Thunk_Stend_Render    = PSO3_TObjStendGlassLobby_DebugStub;
static const u32 K_Thunk_Curtain_Render  = PSO3_TObjCurtainLobby_DebugStub;
static const u32 K_Thunk_Wedding_Render  = PSO3_TObjWeddingLobby_DebugStub;
static const u32 K_Thunk_Particle_Render = PSO3_TObjParticleLobby_DebugStub;
static const u32 K_GetLobbyModeMapped    = PSO3_TObjParticleLobby_GetLobbyModeMapped;
static const u32 K_GetLobbyModeClamped   = PSO3_TObjCurtainLobby_GetLobbyModeClamped;
static const u32 K_Particle_InitFromParams = PSO3_TObjParticleLobby_InitFromParams;
static const u32 K_Stend_InitFromParams  = PSO3_TObjStendGlassLobby_InitFromParams;
static const u32 K_Stend_Ctor            = PSO3_TObjStendGlassLobby_Ctor;
static const u32 K_Curtain_Ctor          = PSO3_TObjCurtainLobby_Ctor;
static const u32 K_Wedding_Ctor          = PSO3_TObjWeddingLobby_Ctor;
static const u32 K_Particle_Ctor         = PSO3_TObjParticleLobby_Ctor;

/* ---- small helpers ---- */
static void g_wf32(CPUState* ctx, u32 a, float v) { union { float f; u32 u; } x; x.f = v; g_w32(ctx, a, x.u); }
static void set_f(CPUState* ctx, int r, float v) { ctx->fpr[r] = (f64)v; ctx->ps1[r] = (f64)v; }

/* fctiwz of a single into f0, stored with stfd at `at` (guest); returns the low word like `lwz 4(at)` */
static s32 fctiwz_store(CPUState* ctx, float v, u32 at) {
    union { f64 d; u64 u; } r;
    u64 result;
    ctx->fpr[0] = (f64)v; ctx->ps1[0] = (f64)v;
    if (ppc_fctiw(ctx, ctx->fpr[0], true, &result)) { r.u = result; ctx->fpr[0] = r.d; }
    r.d = ctx->fpr[0];
    g_w32(ctx, at, (u32)(r.u >> 32));
    g_w32(ctx, at + 4, (u32)r.u);
    return (s32)g_u32(ctx, at + 4);
}

/* the fade-in step: value += step; when it reaches the limit it is clamped and the state becomes 3 */
static void fade_in_step(CPUState* ctx, u32 obj, float step, float limit) {
    const float v = g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE) + step;
    g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, v);
    if (g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE) >= limit) {
        g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, limit);
        g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_SHOWN);
    }
}
/* the fade-out step: value -= step; at or below the floor it is clamped and the state becomes 0 */
static void fade_out_step(CPUState* ctx, u32 obj, float step, float floor_) {
    const float v = g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE) - step;
    g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, v);
    if (g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE) <= floor_) {
        g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, floor_);
        g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_HIDDEN);
    }
}

/* the common draw body of the stained glass / curtain objects */
static void lobby_obj_render(CPUState* ctx, u32 obj, float scale_y) {
    if (g_u32(ctx, obj + LOBBYOBJ_FADE_STATE) == LOBBY_FADE_HIDDEN) return;
    if (g_u32(ctx, obj + LOBBYOBJ_MODEL) == 0) return;
    guest_call(ctx, K_Gx_Begin);
    guest_call(ctx, K_Nj_SetModel, g_u32(ctx, obj + LOBBYOBJ_MODEL));
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, obj + LOBBYOBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + LOBBYOBJ_ROT_Y));
    if (g_u32(ctx, obj + LOBBYOBJ_FADE_STATE) != LOBBY_FADE_SHOWN) {
        const float f1 = g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE);
        set_f(ctx, 1, f1); set_f(ctx, 2, scale_y); set_f(ctx, 3, f1);
        guest_call(ctx, K_Nj_Scale, 0);
    }
    guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, obj + LOBBYOBJ_MODEL_DATA));
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Gx_End);
}

/* the common destructor: set the vtable, run the base destructor, free when flags > 0 */
static u32 lobby_dtor(CPUState* ctx, u32 obj, u32 flags, u32 vtable) {
    if (obj != 0) {
        g_w32(ctx, obj + LOBBYOBJ_VTABLE, vtable);
        guest_call(ctx, K_LobbyBase_Dtor, obj, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Obj_Free, obj);
    }
    return obj;
}

/* the common constructor head: base ctor, vtable, class word, then virtual slot +0x1C with (obj, arg) */
static void lobby_ctor_head(CPUState* ctx, u32 obj, u32 arg, u32 vtable, s32 class_off) {
    guest_call(ctx, K_LobbyBase_Ctor, obj);
    g_w32(ctx, obj + LOBBYOBJ_VTABLE, vtable);
    g_w32(ctx, obj + 0x00, g_u32(ctx, SMALL_DATA(class_off)));
    const u32 fn = g_u32(ctx, g_u32(ctx, obj + LOBBYOBJ_VTABLE) + LOBBYOBJ_VSLOT_INIT);
    guest_call(ctx, fn, obj, arg);
}

/* the common factory: allocate `size` bytes and run the constructor (obj, SMALL_DATA(-0x5054), arg) */
static u32 lobby_create(CPUState* ctx, u32 arg, u32 size, u32 ctor) {
    u32 r = guest_call(ctx, K_Obj_Alloc, size);
    if (r != 0) r = guest_call(ctx, ctor, r, g_u32(ctx, G_WEIGHT_OWNER_PTR), arg);
    return r;
}

/* the common model release: free the resource held in a global and clear it */
static void lobby_release_model(CPUState* ctx, u32 global) {
    const u32 res = g_u32(ctx, global);
    if (res != 0) {
        guest_call(ctx, K_Res_Release, res, 1);
        g_w32(ctx, global, 0);
    }
}

/* the common model load: allocate and load the resource into `global`, keep the model data in `global2` */
static void lobby_load_model(CPUState* ctx, u32 global, u32 global2, u32 name) {
    u32 r = guest_call(ctx, K_Res_Alloc, 0x444);
    if (r != 0) r = guest_call(ctx, K_Res_Load, r, 5, name, 0, 0, 0, 0);
    g_w32(ctx, global, r);
    g_w32(ctx, global2, guest_call(ctx, K_GetLobbyModelData));
}

/* =====================================================================================
 *  Kabocha lobby object
 * ===================================================================================== */

/* PSO3_TObjKabochaLobby_Dtor - 0x801D1DD0, 22 instructions.
 * Destructor (r3 = object, r4 = flags): sets the vtable, runs the base destructor and frees the
 * object when flags > 0. Returns the object. */
void port_TObjKabochaLobby_Dtor(CPUState* ctx) {
    ctx->gpr[3] = lobby_dtor(ctx, ctx->gpr[3], ctx->gpr[4], LISADDI(-0x7fb9, -0x45b0));
}

/* BinModel fields (named in readability round 3). */
enum {
    BM_SLOTS = 0x430,   /* u32 pointer to the 16-byte model slot array */
};

/* PSO3_TObjKabochaLobby_Ctor - 0x801D1E28, 40 instructions.
 * Constructor (r3 = object, r5 = param): base ctor, vtable, class word SMALL_DATA(-0x71F4), virtual call
 * slot +0x1C, then the fade state (3 when the lobby mode is 5, else 0), fade value, model pointers. */
void port_TObjKabochaLobby_Ctor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    lobby_ctor_head(ctx, obj, ctx->gpr[5], LISADDI(-0x7fb9, -0x45b0), -0x71f4);
    const u32 mode = guest_call(ctx, K_GetLobbyMode);
    g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, (s32)mode == 5 ? LOBBY_FADE_SHOWN : LOBBY_FADE_HIDDEN);
    g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, g_f32(ctx, LOBBY_KABOCHA_FADE_INIT));
    g_w32(ctx, obj + LOBBYOBJ_MODEL_DATA, g_u32(ctx, g_u32(ctx, g_u32(ctx, G_TOBJKABOCHALOBBY_BML) + BM_SLOTS) + 8));
    g_w32(ctx, obj + LOBBYOBJ_MODEL, g_u32(ctx, G_KABOCHA_ENABLED));
    ctx->gpr[3] = obj;
}

/* =====================================================================================
 *  StendGlass lobby object
 * ===================================================================================== */

/* PSO3_TObjStendGlassLobby_Render - 0x801D46E8, 37 instructions.
 * Draws the object when it is visible (state != 0) and has a model. */
void port_TObjStendGlassLobby_Render(CPUState* ctx) {
    lobby_obj_render(ctx, ctx->gpr[3], g_f32(ctx, LOBBY_STEND_FADE_MAX));
}

/* PSO3_TObjStendGlassLobby_Update - 0x801D477C, 63 instructions.
 * Per frame: draws when the render pass is on, then runs the fade state machine. */
void port_TObjStendGlassLobby_Update(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    if (guest_call(ctx, K_IsRenderPass) == 1) guest_call(ctx, K_Thunk_Stend_Render, obj);
    const s32 st = (s32)g_u32(ctx, obj + LOBBYOBJ_FADE_STATE);
    if (st == LOBBY_FADE_IN) {
        fade_in_step(ctx, obj, g_f32(ctx, LOBBY_STEND_FADE_STEP), g_f32(ctx, LOBBY_STEND_FADE_MAX));
    } else if (st > LOBBY_FADE_IN) {
        goto other;
    } else if (st == LOBBY_FADE_HIDDEN) {
        const u32 mode = guest_call(ctx, K_GetLobbyMode);
        if (g_u32(ctx, obj + LOBBYOBJ_MODE) == mode) g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_IN);
    } else if (st > LOBBY_FADE_HIDDEN) {
        fade_out_step(ctx, obj, g_f32(ctx, LOBBY_STEND_FADE_STEP), g_f32(ctx, LOBBY_STEND_FADE_MIN));
    } else {
other:;
        const u32 mode = guest_call(ctx, K_GetLobbyMode);
        if (g_u32(ctx, obj + LOBBYOBJ_MODE) != mode) g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_OUT);
    }
}

/* PSO3_TObjStendGlassLobby_InitFromParams - 0x801D4878, 27 instructions.
 * The mode this object belongs to (+0xD0) is 0 when the param at +0x84 is < 1, else 1; the state is
 * 3 (shown) when it equals the current lobby mode, else 0. */
void port_TObjStendGlassLobby_InitFromParams(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    g_w32(ctx, obj + LOBBYOBJ_MODE, (s32)g_u32(ctx, obj + LOBBYOBJ_PARAM_MODE) >= 1 ? 1 : 0);
    const u32 mode = guest_call(ctx, K_GetLobbyMode);
    g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, g_u32(ctx, obj + LOBBYOBJ_MODE) == mode ? LOBBY_FADE_SHOWN : LOBBY_FADE_HIDDEN);
}

/* PSO3_TObjStendGlassLobby_Create - 0x801D48E4, 19 instructions.
 * Factory: allocates 0xD4 bytes and runs the constructor. */
void port_TObjStendGlassLobby_Create(CPUState* ctx) {
    ctx->gpr[3] = lobby_create(ctx, ctx->gpr[3], 0xD4, K_Stend_Ctor);
}

/* PSO3_TObjStendGlassLobby_ReleaseModel - 0x801D4930, 14 instructions.
 * Releases the model resource kept in SMALL_DATA(-0x4980) and clears it. */
void port_TObjStendGlassLobby_ReleaseModel(CPUState* ctx) {
    lobby_release_model(ctx, G_TOBJSTENDGLASSLOBBY_BML);
}

/* PSO3_TObjStendGlassLobby_LoadModel - 0x801D4968, 23 instructions.
 * Loads the model resource into SMALL_DATA(-0x4980) and the model data into SMALL_DATA(-0x497C). */
void port_TObjStendGlassLobby_LoadModel(CPUState* ctx) {
    lobby_load_model(ctx, G_TOBJSTENDGLASSLOBBY_BML, G_TOBJSTENDGLASSLOBBY_MODEL, LISADDI(-0x7fb9, -0x41f8));
}

/* PSO3_TObjStendGlassLobby_Dtor - 0x801D49C4, 22 instructions. Destructor, as the Kabocha one. */
void port_TObjStendGlassLobby_Dtor(CPUState* ctx) {
    ctx->gpr[3] = lobby_dtor(ctx, ctx->gpr[3], ctx->gpr[4], LISADDI(-0x7fb9, -0x41e8));
}

/* PSO3_TObjStendGlassLobby_Ctor - 0x801D4A1C, 34 instructions.
 * Constructor (r3 = object, r5 = param): base ctor, vtable, class word SMALL_DATA(-0x71D4), virtual call,
 * InitFromParams, fade value, model pointers. */
void port_TObjStendGlassLobby_Ctor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    lobby_ctor_head(ctx, obj, ctx->gpr[5], LISADDI(-0x7fb9, -0x41e8), -0x71d4);
    guest_call(ctx, K_Stend_InitFromParams, obj);
    g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, g_f32(ctx, LOBBY_STEND_FADE_MAX));
    g_w32(ctx, obj + LOBBYOBJ_MODEL_DATA, g_u32(ctx, g_u32(ctx, g_u32(ctx, G_TOBJSTENDGLASSLOBBY_BML) + 0x430) + 8));
    g_w32(ctx, obj + LOBBYOBJ_MODEL, g_u32(ctx, G_TOBJSTENDGLASSLOBBY_MODEL));
    ctx->gpr[3] = obj;
}

/* =====================================================================================
 *  Curtain lobby object
 * ===================================================================================== */

/* PSO3_TObjCurtainLobby_GetLobbyModeClamped - 0x801D5220, 14 instructions.
 * The lobby mode, except that 0xC and 0xD both read as 0xC. */
void port_TObjCurtainLobby_GetLobbyModeClamped(CPUState* ctx) {
    s32 m = (s32)guest_call(ctx, K_GetLobbyMode);
    if (m < 0xe && m >= 0xc) m = 0xc;
    ctx->gpr[3] = (u32)m;
}

/* PSO3_TObjCurtainLobby_Render - 0x801D525C, 37 instructions. */
void port_TObjCurtainLobby_Render(CPUState* ctx) {
    lobby_obj_render(ctx, ctx->gpr[3], g_f32(ctx, LOBBY_CURTAIN_FADE_MAX));
}

/* PSO3_TObjCurtainLobby_Update - 0x801D52F0, 63 instructions. */
void port_TObjCurtainLobby_Update(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    if (guest_call(ctx, K_IsRenderPass) == 1) guest_call(ctx, K_Thunk_Curtain_Render, obj);
    const s32 st = (s32)g_u32(ctx, obj + LOBBYOBJ_FADE_STATE);
    if (st == LOBBY_FADE_IN) {
        fade_in_step(ctx, obj, g_f32(ctx, LOBBY_CURTAIN_FADE_STEP), g_f32(ctx, LOBBY_CURTAIN_FADE_MAX));
    } else if (st > LOBBY_FADE_IN) {
        goto other;
    } else if (st == LOBBY_FADE_HIDDEN) {
        if ((s32)guest_call(ctx, K_GetLobbyModeClamped, obj) == 0xc) g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_IN);
    } else if (st > LOBBY_FADE_HIDDEN) {
        fade_out_step(ctx, obj, g_f32(ctx, LOBBY_CURTAIN_FADE_STEP), g_f32(ctx, LOBBY_CURTAIN_FADE_MIN));
    } else {
other:;
        if ((s32)guest_call(ctx, K_GetLobbyModeClamped, obj) != 0xc) g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_OUT);
    }
}

/* PSO3_TObjCurtainLobby_Create - 0x801D53EC, 19 instructions. Factory, 0xD0 bytes. */
void port_TObjCurtainLobby_Create(CPUState* ctx) {
    ctx->gpr[3] = lobby_create(ctx, ctx->gpr[3], 0xD0, K_Curtain_Ctor);
}

/* PSO3_TObjCurtainLobby_ReleaseModel - 0x801D5438, 14 instructions. Global SMALL_DATA(-0x4970). */
void port_TObjCurtainLobby_ReleaseModel(CPUState* ctx) {
    lobby_release_model(ctx, G_TOBJCURTAINLOBBY_BML);
}

/* PSO3_TObjCurtainLobby_LoadModel - 0x801D5470, 23 instructions. Globals SMALL_DATA(-0x4970), SMALL_DATA(-0x496C). */
void port_TObjCurtainLobby_LoadModel(CPUState* ctx) {
    lobby_load_model(ctx, G_TOBJCURTAINLOBBY_BML, G_TOBJCURTAINLOBBY_MODEL, LISADDI(-0x7fb9, -0x4148));
}

/* PSO3_TObjCurtainLobby_Dtor - 0x801D54CC, 22 instructions. */
void port_TObjCurtainLobby_Dtor(CPUState* ctx) {
    ctx->gpr[3] = lobby_dtor(ctx, ctx->gpr[3], ctx->gpr[4], LISADDI(-0x7fb9, -0x4138));
}

/* PSO3_TObjCurtainLobby_Ctor - 0x801D5524, 41 instructions.
 * As the Kabocha constructor, but the state is 3 when the clamped lobby mode is 0xC. */
void port_TObjCurtainLobby_Ctor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    lobby_ctor_head(ctx, obj, ctx->gpr[5], LISADDI(-0x7fb9, -0x4138), -0x71c4);
    const u32 mode = guest_call(ctx, K_GetLobbyModeClamped, obj);
    g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, (s32)mode == 0xc ? LOBBY_FADE_SHOWN : LOBBY_FADE_HIDDEN);
    g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, g_f32(ctx, LOBBY_CURTAIN_FADE_MAX));
    g_w32(ctx, obj + LOBBYOBJ_MODEL_DATA, g_u32(ctx, g_u32(ctx, g_u32(ctx, G_TOBJCURTAINLOBBY_BML) + 0x430) + 8));
    g_w32(ctx, obj + LOBBYOBJ_MODEL, g_u32(ctx, G_TOBJCURTAINLOBBY_MODEL));
    ctx->gpr[3] = obj;
}

/* =====================================================================================
 *  Wedding lobby object
 * ===================================================================================== */

/* PSO3_TObjWeddingLobby_Render - 0x801D55CC, 49 instructions.
 * Like the other renders, but the model comes from SMALL_DATA(-0x4964), and a second model part (resource
 * SMALL_DATA(-0x4968), entries 0 and 1) is drawn with the value at +0xB0. */
void port_TObjWeddingLobby_Render(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    if (g_u32(ctx, obj + LOBBYOBJ_FADE_STATE) == LOBBY_FADE_HIDDEN) return;
    if (g_u32(ctx, G_TOBJWEDDINGLOBBY_MODEL) == 0) return;
    guest_call(ctx, K_Gx_Begin);
    guest_call(ctx, K_Nj_SetModel, g_u32(ctx, G_TOBJWEDDINGLOBBY_MODEL));
    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_Translate, obj + LOBBYOBJ_POS);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + LOBBYOBJ_ROT_Y));
    if (g_u32(ctx, obj + LOBBYOBJ_FADE_STATE) != LOBBY_FADE_SHOWN) {
        const float f1 = g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE);
        set_f(ctx, 1, f1); set_f(ctx, 2, g_f32(ctx, LOBBY_WEDDING_FADE_MAX)); set_f(ctx, 3, f1);
        guest_call(ctx, K_Nj_Scale, 0);
    }
    const u32 e0 = guest_call(ctx, K_Res_GetEntryData, g_u32(ctx, G_TOBJWEDDINGLOBBY_BML), 0);
    guest_call(ctx, K_Nj_DrawObject, e0);
    const u32 e0b = guest_call(ctx, K_Res_GetEntry, g_u32(ctx, G_TOBJWEDDINGLOBBY_BML), 0);
    const u32 e1 = guest_call(ctx, K_Res_GetEntryData, g_u32(ctx, G_TOBJWEDDINGLOBBY_BML), 1);
    set_f(ctx, 1, g_f32(ctx, obj + LOBBYOBJ_WEDDING_SCROLL));
    guest_call(ctx, K_Nj_DrawModelAlpha, e1, e0b);
    guest_call(ctx, K_Nj_PopMatrix);
    guest_call(ctx, K_Gx_End);
}

/* PSO3_TObjWeddingLobby_Update - 0x801D5690, 83 instructions.
 * Draws, runs the fade state machine (shown while the lobby mode is 0xA), then advances the scrolling
 * value at +0xB0 by a constant and wraps it by the size field (+4) of resource entry 0. */
void port_TObjWeddingLobby_Update(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    if (guest_call(ctx, K_IsRenderPass) == 1) guest_call(ctx, K_Thunk_Wedding_Render, obj);
    const s32 st = (s32)g_u32(ctx, obj + LOBBYOBJ_FADE_STATE);
    if (st == LOBBY_FADE_IN) {
        fade_in_step(ctx, obj, g_f32(ctx, LOBBY_WEDDING_FADE_STEP), g_f32(ctx, LOBBY_WEDDING_FADE_MAX));
    } else if (st > LOBBY_FADE_IN) {
        goto other;
    } else if (st == LOBBY_FADE_HIDDEN) {
        if ((s32)guest_call(ctx, K_GetLobbyMode) == 0xa) g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_IN);
    } else if (st > LOBBY_FADE_HIDDEN) {
        fade_out_step(ctx, obj, g_f32(ctx, LOBBY_WEDDING_FADE_STEP), g_f32(ctx, LOBBY_WEDDING_FADE_MIN));
    } else {
other:;
        if ((s32)guest_call(ctx, K_GetLobbyMode) != 0xa) g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_OUT);
    }
    const u32 entry = guest_call(ctx, K_Res_GetEntry, g_u32(ctx, G_TOBJWEDDINGLOBBY_BML), 0);
    const u32 r4 = g_u32(ctx, entry + 4);
    g_w32(ctx, sp + 8, 0x43300000u);
    g_w32(ctx, sp + 0xC, r4);
    {
        /* int -> float through the magic double 2^52 (the double at 0x804142A8) */
        const u32 magic = 0x80410000u + 0x42A8u;
        union { u64 u; f64 d; } m, x;
        float v, f2, f1, f0;
        m.u = ((u64)g_u32(ctx, magic) << 32) | g_u32(ctx, magic + 4);
        v = g_f32(ctx, obj + LOBBYOBJ_WEDDING_SCROLL) + g_f32(ctx, LOBBY_WEDDING_SCROLL_STEP);
        x.u = ((u64)g_u32(ctx, sp + 8) << 32) | g_u32(ctx, sp + 0xC);
        f2 = (float)(x.d - m.d);
        g_wf32(ctx, obj + LOBBYOBJ_WEDDING_SCROLL, v);
        f1 = f2 - g_f32(ctx, LOBBY_WEDDING_FADE_MAX);
        f0 = g_f32(ctx, obj + LOBBYOBJ_WEDDING_SCROLL);
        if (!(f1 >= f0)) g_wf32(ctx, obj + LOBBYOBJ_WEDDING_SCROLL, f0 - f1);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TObjWeddingLobby_Create - 0x801D57DC, 19 instructions. Factory, 0xD4 bytes. */
void port_TObjWeddingLobby_Create(CPUState* ctx) {
    ctx->gpr[3] = lobby_create(ctx, ctx->gpr[3], 0xD4, K_Wedding_Ctor);
}

/* PSO3_TObjWeddingLobby_ReleaseModel - 0x801D5828, 14 instructions. Global SMALL_DATA(-0x4968). */
void port_TObjWeddingLobby_ReleaseModel(CPUState* ctx) {
    lobby_release_model(ctx, G_TOBJWEDDINGLOBBY_BML);
}

/* PSO3_TObjWeddingLobby_LoadModel - 0x801D5860, 23 instructions. Globals SMALL_DATA(-0x4968), SMALL_DATA(-0x4964). */
void port_TObjWeddingLobby_LoadModel(CPUState* ctx) {
    lobby_load_model(ctx, G_TOBJWEDDINGLOBBY_BML, G_TOBJWEDDINGLOBBY_MODEL, LISADDI(-0x7fb9, -0x40ec));
}

/* PSO3_TObjWeddingLobby_Dtor - 0x801D58BC, 22 instructions. */
void port_TObjWeddingLobby_Dtor(CPUState* ctx) {
    ctx->gpr[3] = lobby_dtor(ctx, ctx->gpr[3], ctx->gpr[4], LISADDI(-0x7fb9, -0x40dc));
}

/* PSO3_TObjWeddingLobby_Ctor - 0x801D5914, 36 instructions.
 * Constructor: base ctor, vtable, class word SMALL_DATA(-0x71C0), virtual call, state 3 when the lobby mode is
 * 0xA (else 0), fade value and scroll value from the constant pool. */
void port_TObjWeddingLobby_Ctor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    lobby_ctor_head(ctx, obj, ctx->gpr[5], LISADDI(-0x7fb9, -0x40dc), -0x71c0);
    const u32 mode = guest_call(ctx, K_GetLobbyMode);
    g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, (s32)mode == 0xa ? LOBBY_FADE_SHOWN : LOBBY_FADE_HIDDEN);
    g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, g_f32(ctx, LOBBY_WEDDING_FADE_MAX));
    g_wf32(ctx, obj + LOBBYOBJ_WEDDING_SCROLL, g_f32(ctx, LOBBY_WEDDING_FADE_MIN));
    ctx->gpr[3] = obj;
}

/* =====================================================================================
 *  Tree lobby object
 * ===================================================================================== */

/* PSO3_TObjTreeLobby_ReleaseModel - 0x801D7A74, 14 instructions. Global SMALL_DATA(-0x4950). */
void port_TObjTreeLobby_ReleaseModel(CPUState* ctx) {
    lobby_release_model(ctx, G_TOBJTREELOBBY_BML);
}

/* PSO3_TObjTreeLobby_LoadModel - 0x801D7AAC, 23 instructions. Globals SMALL_DATA(-0x4950), SMALL_DATA(-0x494C). */
void port_TObjTreeLobby_LoadModel(CPUState* ctx) {
    lobby_load_model(ctx, G_TOBJTREELOBBY_BML, G_TOBJTREELOBBY_MODEL, LISADDI(-0x7fb9, -0x3b50));
}

/* =====================================================================================
 *  Particle lobby object (a particle emitter at +0xD4)
 * ===================================================================================== */

/* PSO3_TObjParticleLobby_GetLobbyModeMapped - 0x801D84E8, 17 instructions.
 * The lobby mode, except: 0xC -> 0, 0xD -> 8. */
void port_TObjParticleLobby_GetLobbyModeMapped(CPUState* ctx) {
    s32 m = (s32)guest_call(ctx, K_GetLobbyMode);
    if (m == 0xd) m = 8;
    else if (m > 0xd) { /* unchanged */ }
    else if (m >= 0xc) m = 0;
    ctx->gpr[3] = (u32)m;
}

/* PSO3_TObjParticleLobby_Update - 0x801D8534, 82 instructions.
 * When the render pass is on, only the draw thunk runs. Otherwise the fade state machine runs,
 * driving the particle emitter at +0xD4 (start in state 0, alpha in states 1 and 2). */
void port_TObjParticleLobby_Update(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    if (guest_call(ctx, K_IsRenderPass) == 1) {
        guest_call(ctx, K_Thunk_Particle_Render, obj);
        return;
    }
    const s32 st = (s32)g_u32(ctx, obj + LOBBYOBJ_FADE_STATE);
    if (st == LOBBY_FADE_IN) {
        const float v = g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE) + g_f32(ctx, LOBBY_PARTICLE_FADE_STEP);
        const float lim = g_f32(ctx, LOBBY_PARTICLE_FADE_MAX);
        g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, v);
        if (g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE) >= lim) {
            g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, lim);
            g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_SHOWN);
        }
        const u32 em = g_u32(ctx, obj + LOBBYOBJ_EMITTER);
        if (em != 0) {
            set_f(ctx, 1, g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE)); set_f(ctx, 2, g_f32(ctx, LOBBY_PARTICLE_FADE_MAX));
            guest_call(ctx, K_Particle_SetAlpha, em);
        }
    } else if (st > LOBBY_FADE_IN) {
        goto other;
    } else if (st == LOBBY_FADE_HIDDEN) {
        const u32 mode = guest_call(ctx, K_GetLobbyModeMapped, obj);
        if (g_u32(ctx, obj + LOBBYOBJ_MODE) == mode) g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_IN);
        const u32 em = g_u32(ctx, obj + LOBBYOBJ_EMITTER);
        if (em != 0) guest_call(ctx, K_Particle_Start, em);
    } else if (st > LOBBY_FADE_HIDDEN) {
        const float f1 = g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE) - g_f32(ctx, LOBBY_PARTICLE_FADE_STEP);
        const float f0 = g_f32(ctx, LOBBY_PARTICLE_FADE_MIN);
        g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, f1);
        const float f1b = g_f32(ctx, obj + LOBBYOBJ_FADE_VALUE);
        if (f1b <= f0) {
            g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, f0);
            g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_HIDDEN);
        } else {
            const u32 em = g_u32(ctx, obj + LOBBYOBJ_EMITTER);
            if (em != 0) {
                set_f(ctx, 1, f1b); set_f(ctx, 2, g_f32(ctx, LOBBY_PARTICLE_FADE_MAX));
                guest_call(ctx, K_Particle_SetAlpha, em);
            }
        }
    } else {
other:;
        const u32 mode = guest_call(ctx, K_GetLobbyModeMapped, obj);
        if (g_u32(ctx, obj + LOBBYOBJ_MODE) != mode) g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, LOBBY_FADE_OUT);
    }
}

/* PSO3_TObjParticleLobby_InitFromParams - 0x801D867C, 139 instructions.
 * Reads the object's params: +0x84 (0..9, through the jump table at 0x8046C810) picks the lobby mode
 * (+0xD0); the state is 3 when it equals the mapped mode. Then pushes to the emitter at +0xD4: the
 * frame (+0x68, truncated and clamped to 0..0x23F), the flag word built from +0x70 (a selector
 * 1/2/3), +0x88 and +0x8C, and the position (+0x38). */
void port_TObjParticleLobby_InitFromParams(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 flags = 0;
    const u32 idx = g_u32(ctx, obj + LOBBYOBJ_PARAM_MODE);
    u32 mode = 0;
    if (idx <= 9) {
        static const u32 map[10] = { 0, 1, 5, 7, 3, 9, 8, 4, 10, 11 };   /* the jump table at 0x8046C810 */
        mode = map[idx];
    }
    g_w32(ctx, obj + LOBBYOBJ_MODE, mode);
    {
        const u32 m = guest_call(ctx, K_GetLobbyModeMapped, obj);
        g_w32(ctx, obj + LOBBYOBJ_FADE_STATE, g_u32(ctx, obj + LOBBYOBJ_MODE) == m ? LOBBY_FADE_SHOWN : LOBBY_FADE_HIDDEN);
    }
    s32 frame = fctiwz_store(ctx, g_f32(ctx, obj + LOBBYOBJ_PARAM_FRAME), sp + 8);
    if (frame < 0) frame = 0;
    if (frame >= 0x240) frame = 0x23f;
    if (g_u32(ctx, obj + LOBBYOBJ_EMITTER) != 0) guest_call(ctx, K_Particle_SetFrame, g_u32(ctx, obj + LOBBYOBJ_EMITTER), (u32)frame);
    const float sel = g_f32(ctx, obj + LOBBYOBJ_PARAM_SELECT);
    const float lim = g_f32(ctx, LOBBY_PARTICLE_FADE_MIN);
    if (!(sel >= lim)) {
        u32 r3 = 2;
        if ((s32)g_u32(ctx, obj + LOBBYOBJ_PARAM_FLAG_A) == 1) r3 = 0x42;
        flags = r3;
        if ((s32)g_u32(ctx, obj + LOBBYOBJ_PARAM_FLAG_B) == 1) flags = (r3 | 0x2000) & 0xFFFF;
    } else {
        const s32 v = fctiwz_store(ctx, sel, sp + 8);
        if (v == 2) {
            u32 r3 = 8;
            if ((s32)g_u32(ctx, obj + LOBBYOBJ_PARAM_FLAG_A) == 1) r3 = 0x48;
            flags = r3;
            if ((s32)g_u32(ctx, obj + LOBBYOBJ_PARAM_FLAG_B) == 1) flags = (r3 | 0x2000) & 0xFFFF;
        } else if (v == 3) {
            u32 r3 = 4;
            if ((s32)g_u32(ctx, obj + LOBBYOBJ_PARAM_FLAG_A) == 1) r3 = 0x44;
            flags = r3;
            if ((s32)g_u32(ctx, obj + LOBBYOBJ_PARAM_FLAG_B) == 1) flags = (r3 | 0x2000) & 0xFFFF;
        } else {
            if ((s32)g_u32(ctx, obj + LOBBYOBJ_PARAM_FLAG_A) == 1) flags = 0x40;
            if ((s32)g_u32(ctx, obj + LOBBYOBJ_PARAM_FLAG_B) == 1) flags = (flags | 0x2000) & 0xFFFF;
        }
    }
    if (g_u32(ctx, obj + LOBBYOBJ_EMITTER) != 0) guest_call(ctx, K_Particle_SetFlags, g_u32(ctx, obj + LOBBYOBJ_EMITTER), flags);
    if (g_u32(ctx, obj + LOBBYOBJ_EMITTER) != 0) guest_call(ctx, K_Particle_SetPos, g_u32(ctx, obj + LOBBYOBJ_EMITTER), obj + LOBBYOBJ_POS);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_TObjParticleLobby_Create - 0x801D88A8, 21 instructions. Factory, 0xD8 bytes. */
void port_TObjParticleLobby_Create(CPUState* ctx) {
    ctx->gpr[3] = lobby_create(ctx, ctx->gpr[3], 0xD8, K_Particle_Ctor);
}

/* PSO3_TObjParticleLobby_Dtor - 0x801D88FC, 29 instructions.
 * Destructor: vtable, marks the emitter at +0xD4 for deletion and clears it, base destructor, free when flags > 0. */
void port_TObjParticleLobby_Dtor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 flags = ctx->gpr[4];
    if (obj != 0) {
        g_w32(ctx, obj + LOBBYOBJ_VTABLE, LISADDI(-0x7fb9, -0x3828));
        if (g_u32(ctx, obj + LOBBYOBJ_EMITTER) != 0) {
            guest_call(ctx, K_UIObject_MarkForDelete, g_u32(ctx, obj + LOBBYOBJ_EMITTER));
            g_w32(ctx, obj + LOBBYOBJ_EMITTER, 0);
        }
        guest_call(ctx, K_LobbyBase_Dtor, obj, 0);
        if ((s16)flags > 0) guest_call(ctx, K_Obj_Free, obj);
    }
    ctx->gpr[3] = obj;
}

/* PSO3_TObjParticleLobby_Ctor - 0x801D8970, 32 instructions.
 * Constructor: base ctor, vtable, class word SMALL_DATA(-0x7178), virtual call, creates the emitter at the
 * object position (+0x38), runs InitFromParams, sets the fade value. */
void port_TObjParticleLobby_Ctor(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    lobby_ctor_head(ctx, obj, ctx->gpr[5], LISADDI(-0x7fb9, -0x3828), -0x7178);
    g_w32(ctx, obj + LOBBYOBJ_EMITTER, guest_call(ctx, K_Particle_Create, obj + LOBBYOBJ_POS, 1));
    guest_call(ctx, K_Particle_InitFromParams, obj);
    g_wf32(ctx, obj + LOBBYOBJ_FADE_VALUE, g_f32(ctx, LOBBY_PARTICLE_FADE_MAX));
    ctx->gpr[3] = obj;
}

/* =====================================================================================
 *  Suisou lobby object
 * ===================================================================================== */

/* PSO3_TObjSuisouLobby_ClassShutdown - 0x801D8C4C, 14 instructions. Global SMALL_DATA(-0x4940). */
void port_TObjSuisouLobby_ClassShutdown(CPUState* ctx) {
    lobby_release_model(ctx, G_TOBJSUISOULOBBY_BML);
}
