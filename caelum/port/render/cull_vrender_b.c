/* cull_vrender_b.c - readable ports of per-class Render / Draw methods that first ask the object
 * whether it is on screen (virtual slot 10 of the vtable at object+0x18) and draw only when it says yes.
 *
 * THE CULLING CALL.  Every function below begins (or nearly begins) with
 *     lwz r12,0x18(obj) ; lwz r12,0x28(r12) ; mtctr ; bctrl      (f1, f2 = two floats, r3 = obj)
 * i.e. vtable slot 10 (vtable + 0x28).  For most objects this is a sphere-on-screen test of the object's
 * position: the same family as PSO3_TItem_IsSphereOnScreen / PSO3_TObjChip_IsPointOnScreen - the point is
 * moved to camera space, rejected when it is beyond the depth limit and behind the camera, then projected
 * and rejected when outside the screen widened by a margin.  f1 is the depth range (400.0 for most
 * objects) and f2 the screen-space bounding radius (20.0 for most objects).  A non-zero result means
 * "visible" and the object is drawn.  Widescreen / modding changes belong in the slot-10 callee or in the
 * f1 / f2 constants and fields read here.  The virtual call is made exactly: the function pointer is read
 * from guest memory and called with the same r3 and float registers.
 *
 * Host-side effects of every port in this file: they DRAW (Ninja / GX calls through guest_call) - the
 * differential fuzzer cannot rewind the GX pipe.
 */

#include "port.h"
/* QuestColLink fields (named in readability round 3). */
enum {
    QCOL_LINK_RADIUS = 0xC,   /* f32 radius of the linked record (second debug circle) */
};


/* ---- the game's address constants (file-local; other drafts define the same names) ---- */
static const u32 K_R2  = G_QOPC_R2;                     /* float constant pool base (r2) */

static const u32 K_Nj_SetTexList            = PSO3_Nj_SetTexList_80388E20;
static const u32 K_Nj_SetTexListIfNotNull   = PSO3_Nj_SetTexListIfNotNull_80149E50;
static const u32 K_Nj_PushMatrix            = PSO3_Nj_PushMatrix_803881B4;
static const u32 K_Nj_PopMatrix             = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Nj_PushMatrixFrom        = PSO3_Nj_PushMatrixFrom_80387E78;
static const u32 K_Nj_Translate             = PSO3_Nj_Translate_80388288;  /* (vec3*) */
static const u32 K_Nj_TranslateV            = PSO3_Nj_TranslateV_80387300;  /* (0, vec3*) */
static const u32 K_Nj_TranslateM            = PSO3_Nj_TranslateM_80387CA8;  /* (0), f1,f2,f3 = x,y,z */
static const u32 K_Nj_RotateX               = PSO3_Nj_RotateX_80387D2C;  /* (0, angle) */
static const u32 K_Nj_RotateY               = PSO3_Nj_RotateY_80387898;
static const u32 K_Nj_RotateZ               = PSO3_Nj_RotateZ_80387920;
static const u32 K_Nj_ScaleV                = PSO3_Nj_ScaleV_80388228;  /* (vec3*) */
static const u32 K_Nj_DrawObject            = PSO3_Nj_DrawObject_80389B50;
static const u32 K_Nj_DrawMotion            = PSO3_Nj_DrawMotion_8038AFF0;  /* (object, motion), f1 = frame */
static const u32 K_Nj_SetConstantMaterial   = PSO3_Nj_SetConstantMaterial_8038D528;
static const u32 K_Nj_MotionRotAltInterpOn  = PSO3_Nj_MotionRotAltInterpOn_80393FE4;
static const u32 K_Nj_MotionRotAltInterpOff = PSO3_Nj_MotionRotAltInterpOff_80393FF0;
static const u32 K_Fog_Disable              = PSO3_Fog_Disable_800FB938;
static const u32 K_Fog_Enable               = PSO3_Fog_Enable_800FB95C;
static const u32 K_Nj_SetModel              = PSO3_Nj_SetModel_8009EDC8;
static const u32 K_Call38af88With804a07d8   = PSO3_Call38af88With804a07d8_8009ED9C;
static const u32 K_Scene_GetCurrentSub      = PSO3_Scene_GetCurrentSub_8011BAB0;
static const u32 K_BinModel_GetMotion       = PSO3_BinModel_GetMotion;
static const u32 K_BinModel_GetEntryAux0C   = PSO3_BinModel_GetEntryAux0C_8001B69C;
static const u32 K_BinModel_GetEntry        = PSO3_BinModel_GetEntry_8001B6B0;
static const u32 K_TAdDrawLineCtrl_GetInstance = PSO3_TAdDrawLineCtrl_GetInstance;
static const u32 K_TObject_IsAliveChain     = PSO3_TObject_IsAliveChain_8013453C;
static const u32 K_TItem_GetIfKind2         = PSO3_TItem_GetIfKind2;
static const u32 K_Stub_Nop_EH              = PSO3_Stub_Nop_EH;   /* empty function (blr) in the shipped build */
static const u32 K_Vec3_SetAndProcess       = PSO3_Vec3_SetAndProcess;
static const u32 K_TObjEnemyBase_ApplyObjectLighting = PSO3_TObjEnemyBase_ApplyObjectLighting_8008EDA0;
static const u32 K_TObjNpcEnemy_IsIdNot3F   = PSO3_TObjNpcEnemy_IsIdNot3F;
static const u32 K_TObjNpcEnemy_DrawByKind  = PSO3_TObjNpcEnemy_DrawByKind;
static const u32 K_Light_ApplySceneLight    = PSO3_Light_ApplySceneLight_8008ECB8;
static const u32 K_Screen_DrawTransformedBorderQuads = PSO3_Screen_DrawTransformedBorderQuads;
static const u32 K_TObjFish_UpdateVisibility = PSO3_TObjFish_UpdateVisibility;
static const u32 K_TObjButterflyLobby_DrawModel = PSO3_TObjButterflyLobby_DrawModel;

/* r13-relative game globals (r13 = 0x80581F20) */
static const u32 G_RenderMode        = 0x80581F20u - 0x3194u;   /* Nj render-mode bit field (0x10: constant material, 1: npc light) */
static const u32 G_RenderModeSaved   = 0x80581F20u - 0x58A8u;   /* where TTecSlicer saves the render mode */
static const u32 G_PlayerObject      = 0x80581F20u - 0x5DB8u;   /* local player object (position at +0x178..+0x180) */
static const u32 G_FishBinModel      = 0x80581F20u - 0x4E50u;   /* fish .bin model table */

/* static data records */
static const u32 D_ConstMaterialDefault = G_GAME_FIGURE_BASE_MATERIAL;   /* the default constant material (TTecSlicer restores it) */
static const u32 D_DebugCircleColorA    = 0x80446E40u;   /* argument of the (stubbed) circle call */
static const u32 D_DebugCircleColorB    = 0x80446E20u;

/* object field offsets common to all TObject-derived classes here */
enum {
    OBJ_VTABLE    = 0x18,   /* vtable pointer */
    OBJ_TEXLIST   = 0x24,   /* texture list */
    OBJ_POS       = 0x38,   /* position vec3 (x,y,z at +0x38,+0x3C,+0x40) */
    OBJ_ANGLE_X   = 0x5C,   /* rotation angles (Ninja BAMS) */
    OBJ_ANGLE_Y   = 0x60,
    OBJ_ANGLE_Z   = 0x64,
    OBJ_SCALE     = 0x68    /* scale vec3 */
};
enum { VT_IS_ON_SCREEN = 0x28 };   /* vtable slot 10 */

/* f1/f2 argument registers are set in both lanes, as lfs does */
static void setf(CPUState* ctx, unsigned r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }
static f32 cf(CPUState* ctx, u32 pool_off_neg) { return g_f32(ctx, K_R2 - pool_off_neg); }   /* r2 - off float constant */

/* the virtual on-screen test: slot 10 of obj's vtable, r3 = obj, f1 / f2 as given */
static u32 is_on_screen(CPUState* ctx, u32 obj, f64 f1, f64 f2) {
    setf(ctx, 1, f1);
    setf(ctx, 2, f2);
    ctx->gpr[12] = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + VT_IS_ON_SCREEN);
    return guest_call(ctx, ctx->gpr[12], obj);
}

/* call an arbitrary vtable slot of obj with r3 = obj */
static u32 vcall(CPUState* ctx, u32 obj, u32 slot_off) {
    ctx->gpr[12] = g_u32(ctx, g_u32(ctx, obj + OBJ_VTABLE) + slot_off);
    return guest_call(ctx, ctx->gpr[12], obj);
}

/* -------------------------------------------------------------------------------------------------- */
/* The debug circle of the quest collision objects.  Culling: slot 10 with f1 = 200.0 (r2-0x6AF8),
 * f2 = 10.0 (r2-0x6AF4).  When visible, the (stubbed-out in the shipped game) debug-circle calls:
 *   Stub_Nop_EH(obj+0x38, 0x80446E40, f1 = 2.0 * obj[0xAC])            - radius from the object's own size
 * and, for ALock / ALock2 only,
 *   Vec3_SetAndProcess(obj+0x38, 0x80446E20, f1 = 2.0 * [obj[0xA4]+0xC]) - radius from the linked record. */
static void quest_col_debug_circle(CPUState* ctx, u32 obj, int second_circle) {
    enum { F_RADIUS = 0xAC, F_LINK = 0xA4 };
    if (is_on_screen(ctx, obj, cf(ctx, 0x6AF8), cf(ctx, 0x6AF4)) == 0) return;
    const f32 two = cf(ctx, 0x6AF0);                                  /* 2.0 */
    setf(ctx, 1, (f32)(two * g_f32(ctx, obj + F_RADIUS)));
    guest_call(ctx, K_Stub_Nop_EH, obj + OBJ_POS, D_DebugCircleColorA);
    if (!second_circle) return;
    const u32 link = g_u32(ctx, obj + F_LINK);
    setf(ctx, 1, (f32)(two * g_f32(ctx, link + QCOL_LINK_RADIUS)));
    guest_call(ctx, K_Vec3_SetAndProcess, obj + OBJ_POS, D_DebugCircleColorB);
}

/* PSO3_TObjQuestColALock2_DrawDebugCircle(obj) (original: 0x800BE578, 33 ins), see above (both circles). */
void port_TObjQuestColALock2_DrawDebugCircle(CPUState* ctx) { quest_col_debug_circle(ctx, ctx->gpr[3], 1); }

/* PSO3_TObjQuestColALock_DrawDebugCircle(obj) (original: 0x800BF158, 33 ins), see above (both circles). */
void port_TObjQuestColALock_DrawDebugCircle(CPUState* ctx) { quest_col_debug_circle(ctx, ctx->gpr[3], 1); }

/* PSO3_TObjQuestColBase_DrawDebugCircle(obj) (original: 0x800BF844, 26 ins), see above (first circle only). */
void port_TObjQuestColBase_DrawDebugCircle(CPUState* ctx) { quest_col_debug_circle(ctx, ctx->gpr[3], 0); }

/* -------------------------------------------------------------------------------------------------- */
/* PSO3_TTecSlicer_Render(obj) (original: 0x80146DCC, 67 ins): the Slicer technique object.  Needs the
 * parent chain alive (TObject_IsAliveChain), then culling: slot 10 with f1 = 400.0 (r2-0x6344),
 * f2 = 20.0 (r2-0x6340), and TItem_GetIfKind2(obj+0x118) != 0.  The render mode (r13-0x3194) is saved
 * to r13-0x58A8; with obj+0x13C != 0, mode |= 0x10 and constant material = obj+0x128.  If the texture
 * list (+0x24) and model (+0x110) exist: texlist, fog off, matrix at +0x38, rotations Y(+0x60) Z(+0x64)
 * X(+0x5C), scale +0x68, DrawObject(+0x110), default constant material (0x80446E10), fog on.  Then
 * PopMatrix (also when nothing was pushed - as in the original) and the render mode is restored. */
void port_TTecSlicer_Render(CPUState* ctx) {
    enum { F_SPAWNER = 0x118, F_MODEL = 0x110, F_USE_MATERIAL = 0x13C, F_MATERIAL = 0x128 };
    const u32 obj = ctx->gpr[3];
    if (guest_call(ctx, K_TObject_IsAliveChain, obj) == 0) return;
    if (is_on_screen(ctx, obj, cf(ctx, 0x6344), cf(ctx, 0x6340)) == 0) return;
    if (guest_call(ctx, K_TItem_GetIfKind2, g_u32(ctx, obj + F_SPAWNER)) == 0) return;
    const u32 mode = g_u32(ctx, G_RenderMode);
    g_w32(ctx, G_RenderModeSaved, mode);
    if (g_u32(ctx, obj + F_USE_MATERIAL) != 0) {
        g_w32(ctx, G_RenderMode, mode | 0x10);
        guest_call(ctx, K_Nj_SetConstantMaterial, obj + F_MATERIAL);
    }
    const u32 tex = g_u32(ctx, obj + OBJ_TEXLIST);
    if (tex != 0 && g_u32(ctx, obj + F_MODEL) != 0) {
        guest_call(ctx, K_Nj_SetTexListIfNotNull, tex);
        guest_call(ctx, K_Fog_Disable);
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_Translate, obj + OBJ_POS);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + OBJ_ANGLE_Y));
        guest_call(ctx, K_Nj_RotateZ, 0, g_u32(ctx, obj + OBJ_ANGLE_Z));
        guest_call(ctx, K_Nj_RotateX, 0, g_u32(ctx, obj + OBJ_ANGLE_X));
        guest_call(ctx, K_Nj_ScaleV, obj + OBJ_SCALE);
        guest_call(ctx, K_Nj_DrawObject, g_u32(ctx, obj + F_MODEL));
        guest_call(ctx, K_Nj_SetConstantMaterial, D_ConstMaterialDefault);
        guest_call(ctx, K_Fog_Enable);
    }
    guest_call(ctx, K_Nj_PopMatrix);
    g_w32(ctx, G_RenderMode, g_u32(ctx, G_RenderModeSaved));
}

/* -------------------------------------------------------------------------------------------------- */
/* register-level helpers for the fish (single-precision ops as the recompiler does them) */
static f64 fsubs_(f64 a, f64 b) { return (f64)(f32)(a - b); }
static f64 fmuls_(f64 a, f64 b) { return (f64)(f32)(a * b); }
static f64 fmadds_(CPUState* c, f64 a, f64 m, f64 b) {      /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}
static void st_f32(CPUState* ctx, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(ctx, a, x.u); }

/* PSO3_TObjFish_Render(obj) (original: 0x80190AC0, 235 ins): the school of fish.
 * Skipped entirely while the line-draw controller (TAdDrawLineCtrl instance) is 1.  Culling of the whole
 * school: slot 10 with f1 = 400.0 (r2-0x54A0), f2 = 200.0 (r2-0x549C); needs the fish array (+0xA0) and
 * TObjFish_UpdateVisibility(obj) != 0.  The array has obj+0x94 entries of 0x44 bytes:
 *   +0x00 pos xyz, +0x0C target xyz, +0x24 s16 heading, +0x28 f32 animation frame, +0x2C s16 yaw offset,
 *   +0x30 s16 model kind (0/1/2), +0x34 has-target flag.
 * The school is drawn inside the matrix of obj (+0x38, Y +0x60).  The local player position (r13-0x5DB8 ->
 * +0x178..+0x180) minus the school origin is the "scare" point.  Per fish: if it has a target and the
 * player point is NOT nearer to the fish than the current target (squared distances), the target is kept;
 * otherwise (or with no target) target := player point and flag := 1.  Then the fish is drawn at its
 * position with Y rotation yawoffset + int(0.2 * turn), turn = (heading - yawoffset) -/+ 0x4000 (r2-0x5498 =
 * 0.2), SetModel(3), and either (scene sub 0x1C) the static model of its kind (DrawObject) or (other scenes)
 * the animated motion of its kind (DrawMotion, frame +0x28, alt. rotation interpolation on / off around it);
 * then the 0x8009ED9C state call.  The count is walked as an unsigned down-counter exactly as the original.
 * Stack: the original's 0x90-byte frame keeps the int-to-float bias words and the sth temporary at
 * sp+0x08..0x17 as leftovers; they are written the same way.
 * Host-side effect: draws.  When the player pointer is null the original reads f31 / f28 / f27 uninitialised
 * (the CALLER's values); ctx->fpr[31/28/27] are read the same way. */
void port_TObjFish_Render_cull_vrender_b(CPUState* ctx) {
    enum { FRAME = 0x90, F_COUNT = 0x94, F_ARRAY = 0xA0, STRIDE = 0x44, SCENE_POND = 0x1C };
    enum { PLAYER_X = 0x178, PLAYER_Y = 0x17C, PLAYER_Z = 0x180 };   /* player object position */
    enum { STK_TURN_S16 = 0x08, STK_BIAS_HI = 0x10, STK_BIAS_LO = 0x14 };   /* leftover int-to-float temporaries */
    enum { TURN_QUARTER = 0x4000, I2F_BIAS_HI = 0x43300000 };   /* quarter circle in BAMS; high word of the double 2^52 bias */
    enum { E_POS = 0x00, E_TARGET = 0x0C, E_HEADING = 0x24, E_FRAME = 0x28, E_YAW = 0x2C, E_KIND = 0x30, E_HAS_TARGET = 0x34 };
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);

    if (guest_call(ctx, K_TAdDrawLineCtrl_GetInstance) != 1
        && is_on_screen(ctx, obj, cf(ctx, 0x54A0), cf(ctx, 0x549C)) != 0
        && g_u32(ctx, obj + F_ARRAY) != 0
        && guest_call(ctx, K_TObjFish_UpdateVisibility, obj) != 0) {
        u32 fish = g_u32(ctx, obj + F_ARRAY);
        u32 left = g_u32(ctx, obj + F_COUNT);
        guest_call(ctx, K_Nj_PushMatrix);
        guest_call(ctx, K_Nj_TranslateV, 0, obj + OBJ_POS);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + OBJ_ANGLE_Y));

        /* player position relative to the school origin (f31 / f28 / f27 of the original) */
        f64 px = ctx->fpr[31], py = ctx->fpr[28], pz = ctx->fpr[27];
        const u32 player = g_u32(ctx, G_PlayerObject);
        if (player != 0) {
            px = fsubs_(g_f32(ctx, player + PLAYER_X), g_f32(ctx, obj + OBJ_POS));
            py = fsubs_(g_f32(ctx, player + PLAYER_Y), g_f32(ctx, obj + OBJ_POS + 4));
            pz = fsubs_(g_f32(ctx, player + PLAYER_Z), g_f32(ctx, obj + OBJ_POS + 8));
        }
        const f64 turn_scale = cf(ctx, 0x5498);                       /* 0.2 */

        /* one iteration per fish */
        while (left != 0) {
            left--;
            /* Step 1: turn = (heading - yaw offset) as s16, pushed 0x4000 towards the opposite side */
            const s32 diff = (s16)(g_s16(ctx, fish + E_HEADING + 2) - g_s16(ctx, fish + E_YAW));
            const s32 turn = (s16)(diff > 0 ? diff - TURN_QUARTER : diff + TURN_QUARTER);
            g_w16(ctx, sp + STK_TURN_S16, (u32)turn);
            g_w32(ctx, sp + STK_BIAS_LO, (u32)turn ^ 0x80000000u);
            g_w32(ctx, sp + STK_BIAS_HI, I2F_BIAS_HI);                         /* int-to-float bias word */
            const f64 turn_scaled = fmuls_(turn_scale, (f64)(f32)turn); /* f26 */

            const f64 ex = g_f32(ctx, fish + E_POS), ey = g_f32(ctx, fish + E_POS + 4), ez = g_f32(ctx, fish + E_POS + 8);
            const f64 dpx = fsubs_(px, ex), dpy = fsubs_(py, ey), dpz = fsubs_(pz, ez);     /* player - fish */
            const f64 tx = g_f32(ctx, fish + E_TARGET), ty = g_f32(ctx, fish + E_TARGET + 4), tz = g_f32(ctx, fish + E_TARGET + 8);
            const f64 dtx = fsubs_(tx, ex), dty = fsubs_(ty, ey), dtz = fsubs_(tz, ez);     /* target - fish */
            /* Step 2: re-target at the player unless the current target is at least as near */
            int keep_target = 0;
            if (g_u32(ctx, fish + E_HAS_TARGET) != 0) {
                f64 dp2 = fmuls_(dpy, dpy);
                f64 dt2 = fmuls_(dty, dty);
                dp2 = fmadds_(ctx, dpx, dpx, dp2);
                dt2 = fmadds_(ctx, dtx, dtx, dt2);
                dp2 = fmadds_(ctx, dpz, dpz, dp2);
                dt2 = fmadds_(ctx, dtz, dtz, dt2);
                keep_target = (dp2 >= dt2);                              /* fcmpo + bge (not taken on NaN) */
            }
            if (!keep_target) {
                g_w32(ctx, fish + E_HAS_TARGET, 1);
                st_f32(ctx, fish + E_TARGET, px);
                st_f32(ctx, fish + E_TARGET + 4, py);
                st_f32(ctx, fish + E_TARGET + 8, pz);
            }

            /* Step 3: draw this fish in its own matrix */
            guest_call(ctx, K_Nj_PushMatrix);
            guest_call(ctx, K_Nj_Translate, fish);
            u64 conv = 0;
            if (!ppc_fctiw(ctx, turn_scaled, true, &conv)) port_branch("cull_vrender_b: float conversion refused");
            g_w32(ctx, sp + STK_BIAS_HI, (u32)(conv >> 32));                   /* stfd f0,0x10(r1) */
            g_w32(ctx, sp + STK_BIAS_LO, (u32)conv);
            guest_call(ctx, K_Nj_RotateY, 0, (u32)g_s16(ctx, fish + E_YAW) + (u32)conv);
            guest_call(ctx, K_Nj_SetModel, 3);

            const s32 kind_raw = g_s16(ctx, fish + E_KIND);
            const u32 k = kind_raw == 2 ? 2u : kind_raw == 1 ? 1u : 0u;  /* model entry of the kind */
            if (guest_call(ctx, K_Scene_GetCurrentSub) == SCENE_POND) {
                guest_call(ctx, K_Nj_SetTexList, guest_call(ctx, K_BinModel_GetEntryAux0C, g_u32(ctx, G_FishBinModel), k));
                const u32 mdl = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, G_FishBinModel), k);
                guest_call(ctx, K_Nj_DrawObject, mdl);
            } else {
                guest_call(ctx, K_Nj_MotionRotAltInterpOn);
                guest_call(ctx, K_Nj_SetTexList, guest_call(ctx, K_BinModel_GetEntryAux0C, g_u32(ctx, G_FishBinModel), k));
                const u32 mot = guest_call(ctx, K_BinModel_GetMotion, g_u32(ctx, G_FishBinModel), k);
                const u32 mdl = guest_call(ctx, K_BinModel_GetEntry, g_u32(ctx, G_FishBinModel), k);
                setf(ctx, 1, g_f32(ctx, fish + E_FRAME));
                guest_call(ctx, K_Nj_DrawMotion, mdl, mot);
                guest_call(ctx, K_Nj_MotionRotAltInterpOff);
            }
            guest_call(ctx, K_Call38af88With804a07d8);
            guest_call(ctx, K_Nj_PopMatrix);
            fish += STRIDE;
        }
        guest_call(ctx, K_Nj_PopMatrix);
    }
    port_frame_leave(ctx, FRAME);
}

/* -------------------------------------------------------------------------------------------------- */
/* PSO3_TObjPathObj_Render(obj) (original: 0x8019C664, 28 ins): a path-following object.  Does nothing
 * while the TAdDrawLineCtrl instance is 1.  Culling: slot 10 with f1 = obj+0x90, f2 = obj+0x94 (the
 * object's own bounding values).  When visible: virtual slot 14 (vtable+0x38, the class's draw) with r3 = obj. */
void port_TObjPathObj_Render_cull_vrender_b(CPUState* ctx) {
    enum { F_BOUND_A = 0x90, F_BOUND_B = 0x94, VT_DRAW = 0x38 };
    const u32 obj = ctx->gpr[3];
    if (guest_call(ctx, K_TAdDrawLineCtrl_GetInstance) == 1) return;
    if (is_on_screen(ctx, obj, g_f32(ctx, obj + F_BOUND_A), g_f32(ctx, obj + F_BOUND_B)) == 0) return;
    vcall(ctx, obj, VT_DRAW);
}

/* -------------------------------------------------------------------------------------------------- */
/* PSO3_TObjNpcEnemy_Render(obj) (original: 0x801A53BC, 64 ins): an NPC-enemy (lobby/field creature).
 * Needs the record at obj+0x3B8, then culling: slot 10 with f1 = obj+0x398, f2 = obj+0x39C (bounding
 * values), and the state obj+0x390 == 1.  Then: ApplyObjectLighting(obj); render mode bit 0
 * (r13-0x3194 |= 1) while IsIdNot3F(obj); texlist obj+0x24; PushMatrixFrom(0); TranslateV(0, obj+0x38);
 * TranslateM(0, 0.0, [obj+0x3B8]+4, 0.0) (lift by the record's height); RotateY(obj+0x60);
 * DrawByKind(obj); PopMatrix; bit 0 cleared again if IsIdNot3F(obj); Light_ApplySceneLight();
 * Screen_DrawTransformedBorderQuads(obj, 0, 0). */
void port_TObjNpcEnemy_Render_cull_vrender_b(CPUState* ctx) {
    enum { F_RECORD = 0x3B8, F_BOUND_A = 0x398, F_BOUND_B = 0x39C, F_STATE = 0x390 };
    const u32 obj = ctx->gpr[3];
    if (g_u32(ctx, obj + F_RECORD) == 0) return;
    if (is_on_screen(ctx, obj, g_f32(ctx, obj + F_BOUND_A), g_f32(ctx, obj + F_BOUND_B)) == 0) return;
    if (g_s32(ctx, obj + F_STATE) != 1) return;
    guest_call(ctx, K_TObjEnemyBase_ApplyObjectLighting, obj);
    if (guest_call(ctx, K_TObjNpcEnemy_IsIdNot3F, obj) != 0) g_w32(ctx, G_RenderMode, g_u32(ctx, G_RenderMode) | 1u);
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, obj + OBJ_TEXLIST));
    guest_call(ctx, K_Nj_PushMatrixFrom, 0);
    guest_call(ctx, K_Nj_TranslateV, 0, obj + OBJ_POS);
    setf(ctx, 1, cf(ctx, 0x5108));                                     /* 0.0 */
    ctx->fpr[3] = ctx->fpr[1];                                         /* fmr f3,f1 (lane 0 only) */
    setf(ctx, 2, g_f32(ctx, g_u32(ctx, obj + F_RECORD) + 4));
    guest_call(ctx, K_Nj_TranslateM, 0);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, obj + OBJ_ANGLE_Y));
    guest_call(ctx, K_TObjNpcEnemy_DrawByKind, obj);
    guest_call(ctx, K_Nj_PopMatrix);
    if (guest_call(ctx, K_TObjNpcEnemy_IsIdNot3F, obj) != 0) g_w32(ctx, G_RenderMode, g_u32(ctx, G_RenderMode) & 0xFFFFFFFEu);
    guest_call(ctx, K_Light_ApplySceneLight);
    guest_call(ctx, K_Screen_DrawTransformedBorderQuads, obj, 0, 0);
}

/* -------------------------------------------------------------------------------------------------- */
/* PSO3_TObjButterflyLobby_Render(obj) (original: 0x801CF988, 25 ins): the lobby butterflies.
 * Culling: slot 10 with f1 = 400.0 (r2-0x4B64), f2 = 20.0 (r2-0x4B60), and obj+0x90 != 0 (state).
 * When visible: texture list obj+0xC8, then TObjButterflyLobby_DrawModel(obj). */
void port_TObjButterflyLobby_Render(CPUState* ctx) {
    enum { F_STATE = 0x90, F_TEXLIST = 0xC8 };
    const u32 obj = ctx->gpr[3];
    if (is_on_screen(ctx, obj, cf(ctx, 0x4B64), cf(ctx, 0x4B60)) == 0) return;
    if (g_u32(ctx, obj + F_STATE) == 0) return;
    guest_call(ctx, K_Nj_SetTexList, g_u32(ctx, obj + F_TEXLIST));
    guest_call(ctx, K_TObjButterflyLobby_DrawModel, obj);
}
