/* cull_tests.c - the game's per-object "is it on screen?" culling tests (draft port, tag cull_tests).
 *
 * Every 3D object that is expensive to update or draw (dropped items, the Ep.III "chip" billboards,
 * creature figures, laboratory decorations, the dual-trail item effect) asks one of these tests once
 * per frame and skips its work when the answer is "no".  They all work the same way:
 *
 *   1. The object's centre point is moved into CAMERA space (Nj_CalcPointCur / Nj_CalcPoint).
 *      Camera space looks down -Z, so a point in front of the camera has z <= 0.
 *   2. DEPTH test: the point is rejected when it is behind the camera (z > 0.0) or farther away than
 *      the "draw distance" argument (z < -distance).
 *   3. SIDE test: the sign of the camera-space x picks the side the object is on.  The centre is
 *      pushed OUTWARD by "radius" along a cached camera basis vector (the vec3 at 0x80496590, kept by
 *      the camera code's UpdateBasisVectors) so the nearest edge of the object's bounding sphere is
 *      projected to the screen (Nj_ProjectToScreen).  The projected screen x of that edge must still
 *      be inside the screen: on the left side it must be >= 0.0 (left screen edge), on the right side
 *      <= 640.0 (right screen edge, the GameCube's 640 pixel wide frame buffer).
 *      Screen y is never tested: objects above/below the screen are still counted as visible.
 *
 * The two screen edge constants (0.0 and 640.0) are read from the game's float pool (r2 = 0x80587340)
 * at a different slot in every function, all with the same values; a widescreen mod has to change
 * the 640.0 slots (and the 0.0 slots if it extends the view to the left) - see the K_* names below.
 *
 * Every function keeps f28..f31 untouched (the original saves/restores them with stfd+psq_st; this C
 * code simply never uses the callee-saved FPRs, locals are plain C floats).
 *
 * Float rules as the rest of the ports: single precision instructions are evaluated in double and
 * rounded once (fmadds / fnmsubs below). */
#include "port.h"
#include "layout.h"

/* ---- addresses of the float constants (r2 pool: 0x80587340 + offset) and shared data ---- */
static const u32 K_ZERO_ITEM      = G_QOPC_R2 - 0x74B0u;  /* 0.0   TItem_IsSphereOnScreen: depth limit AND left screen edge */
static const u32 K_RIGHT_ITEM     = G_QOPC_R2 - 0x74ACu;  /* 640.0 TItem_IsSphereOnScreen: right screen edge */
static const u32 K_ZERO_CHIP      = G_QOPC_R2 - 0x6BCCu;  /* 0.0   TObjChip_IsPointOnScreen: depth limit AND left screen edge */
static const u32 K_RIGHT_CHIP     = G_QOPC_R2 - 0x6BB8u;  /* 640.0 TObjChip_IsPointOnScreen: right screen edge */
static const u32 K_ZERO_FIGURE    = G_QOPC_R2 - 0x69F0u;  /* 0.0   DualTrail / CreatureBase: depth limit AND left screen edge */
static const u32 K_RIGHT_FIGURE   = G_QOPC_R2 - 0x69ECu;  /* 640.0 DualTrail / CreatureBase: right screen edge */
static const u32 K_CAMERA_BASIS   = G_CAMERA_BASIS;            /* f32[3]: camera basis vector the bounding sphere edge is pushed along */
static const u32 K_CAMERA_OBJ_PTR = G_GAME_CAMERA_OBJ;            /* r13-0x5DB8: u32 -> the camera object; its +0x178 is the camera position */

static const u32 K_Nj_ProjectToScreen = PSO3_Nj_ProjectToScreen_803873A0;        /* (matrix or 0 = current, point*, out x/y*) */
static const u32 K_Nj_CalcPoint       = PSO3_Nj_CalcPoint_80386F90;        /* (matrix or 0 = current, point*, out*)     */
static const u32 K_Nj_CalcPointCur    = PSO3_Nj_CalcPointCur_80387F0C;        /* (point*, out*): current matrix times point */
static const u32 K_GetInstance        = PSO3_TAdDrawLineCtrl_GetInstance;        /* TAdDrawLineCtrl_GetInstance: returns the word at r13-0x78F8 (0x8057A628) */
static const u32 K_DistXZSq_Thunk     = PSO3_DistXZSq_Thunk;        /* (pos*, f1 = extra radius) -> 1 when the object is within that radius of the camera focus in XZ */
static const u32 K_Vec3_DistXZSq_b    = PSO3_Vec3_DistXZSq_b;        /* (a*, b*) -> f1 = squared XZ distance */
static const u32 K_TCFigureCreatureBase_IsOnScreen = PSO3_TCFigureCreatureBase_IsOnScreen;
static const u32 K_TItem_IsSphereOnScreen = PSO3_TItem_IsSphereOnScreen;

/* ---- offsets inside the object that the Figure/DualTrail/LaboDesign/TItem tests are given ---- */
enum {
    OBJ_FLAGS      = 0x04,   /* u16: bit 0x400 = "distance only" - skip the projection and use DistXZSq_Thunk instead */
    OBJ_VIS_STATE  = 0x1E,   /* s16: the last answer (0 = culled, 1 = visible / near, 2 = visible far LOD); reused while the draw-line tool is active */
    OBJ_POS        = 0x38,   /* f32[3]: the object's world position (centre of the bounding sphere) */
    OBJ_FLAG_DISTANCE_ONLY = 0x400
};

/* ---- stack slots of the original frames (offsets from sp after port_frame_enter) ---- */
enum {
    STK_PROJ_OUT      = 0x08,   /* Nj_ProjectToScreen result (screen x, y); left and right branch share it in most tests */
    STK_CAM_POINT     = 0x10,   /* camera-space copy of the centre (x +0, y +4, z +8): TItem, DualTrail, CreatureBase */
    STK_PROJ_OUT_LEFT = 0x10,   /* TObjChip only: the left branch projects here instead of STK_PROJ_OUT */
    STK_CHIP_CAM_POINT = 0x18   /* TObjChip only: camera-space point */
};

/* ---- offsets inside the camera object (the word at K_CAMERA_OBJ_PTR) ---- */
enum {
    CAMOBJ_POS = 0x178          /* f32[3]: camera position / focus used by the lab decoration near test */
};

static u32 bits_of(f32 v) { union { f32 f; u32 u; } x = { v }; return x.u; }
static f32 fmadds(f32 a, f32 b, f32 c) { return (f32)((f64)a * (f64)b + (f64)c); }       /* a*b + c   */
static f32 fnmsubs(f32 a, f32 b, f32 c) { return (f32)(-((f64)a * (f64)b - (f64)c)); }   /* c - a*b   */
static void set_fpr(CPUState* ctx, int n, f32 v) { ctx->fpr[n] = v; ctx->ps1[n] = v; }

/* The SIDE test shared by every cull test.
 *   centre      guest address of the f32[3] world position of the object
 *   edge        the bounding sphere's size ("radius", an argument of the public test)
 *   camX        camera-space x of the centre: < zero picks the LEFT branch, otherwise the RIGHT branch
 *   left_adds   LEFT branch: 1 = push centre + basis*edge (fmadds), 0 = centre - basis*edge (fnmsubs);
 *               the RIGHT branch always does the opposite
 *   scratch_point guest address of the f32[3] scratch point written (original stack slot)
 *   out_left / out_right  guest address of the Nj_ProjectToScreen result (x, y) in each branch
 *   zero, right the two screen edges (0.0 / 640.0)
 * Returns 1 when the projected sphere edge is inside the screen, else 0. */
static u32 side_test(CPUState* ctx, u32 centre, f32 edge, f32 camX, int left_adds, u32 scratch_point,
                     u32 out_left, u32 out_right, f32 zero, f32 right) {
    const int is_left = !(camX >= zero);                 /* NaN also takes the left branch (bge not taken) */
    const int adds = is_left ? left_adds : !left_adds;
    const u32 out = is_left ? out_left : out_right;
    const f32 b[3] = { g_f32(ctx, K_CAMERA_BASIS), g_f32(ctx, K_CAMERA_BASIS + 4), g_f32(ctx, K_CAMERA_BASIS + 8) };
    for (int i = 0; i < 3; i++) {
        const f32 c = g_f32(ctx, centre + 4 * i);
        g_w32(ctx, scratch_point + 4 * i, bits_of(adds ? fmadds(b[i], edge, c) : fnmsubs(b[i], edge, c)));
    }
    guest_call(ctx, K_Nj_ProjectToScreen, 0, scratch_point, out);
    const f32 sx = g_f32(ctx, out);                      /* screen x of the sphere edge */
    return is_left ? (sx >= zero) : (sx <= right);
}

/* PSO3_TItem_IsSphereOnScreen (original: 0x8005C1E8, 83 instr, frame 0x50)
 *   r3 = guest address of a world-space point (f32[3]) = the centre of the sphere
 *   f1 = draw distance: the point is culled when it is farther than this in front of the camera
 *   f2 = sphere radius used for the side test
 * Returns r3 = 1 when the sphere may be on screen, 0 when it is culled (behind the camera, too far,
 * or off the left/right screen edge).  No object state is written; the only calls are
 * Nj_CalcPointCur and Nj_ProjectToScreen. */
void port_TItem_IsSphereOnScreen(CPUState* ctx) {
    const u32 centre = ctx->gpr[3];
    const f32 distance = (f32)ctx->fpr[1], radius = (f32)ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 cam = sp + STK_CAM_POINT;                  /* camera-space copy of the point: x +0x10, y +0x14, z +0x18 */
    u32 result;
    guest_call(ctx, K_Nj_CalcPointCur, centre, cam);
    const f32 camZ = g_f32(ctx, cam + 8), camX = g_f32(ctx, cam);
    const f32 zero = g_f32(ctx, K_ZERO_ITEM);
    if (!(camZ <= zero)) result = 0;                     /* behind the camera */
    else if (!(camZ >= -distance)) result = 0;           /* beyond the draw distance */
    else {
        const f32 right = g_f32(ctx, K_RIGHT_ITEM);
        result = side_test(ctx, centre, radius, camX, 1, cam, sp + STK_PROJ_OUT, sp + STK_PROJ_OUT, zero, right);
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x50);
}

/* PSO3_TItem_IsOnScreen (original: 0x8005C334, 9 instr, frame 0x10)
 *   r3 = a TItem object; f1 = draw distance, f2 = radius (passed on unchanged)
 * The item's own on-screen test: IsSphereOnScreen of the item position (OBJ_POS = +0x38).
 * Returns r3 = 1 visible / 0 culled. */
void port_TItem_IsOnScreen(CPUState* ctx) {
    const u32 item = ctx->gpr[3];
    const f32 f1 = (f32)ctx->fpr[1], f2 = (f32)ctx->fpr[2];
    port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, f1);
    set_fpr(ctx, 2, f2);
    ctx->gpr[3] = guest_call(ctx, K_TItem_IsSphereOnScreen, item + OBJ_POS);
    port_frame_leave(ctx, 0x10);
}

/* PSO3_TObjChip_IsPointOnScreen (original: 0x800B869C, 90 instr, frame 0x50)
 *   r4 = guest address of a world-space point (f32[3]) (r3 is not used by the function; the original
 *        calls Nj_CalcPoint with r3 = 0 = the current matrix)
 *   f1 = draw distance, f2 = sphere radius, as for TItem_IsSphereOnScreen
 * Same test as TItem_IsSphereOnScreen but written for the Ep.III chip billboard: the point goes
 * through Nj_CalcPoint into camera space (x +0x18, y +0x1C, z +0x20 of the frame), and on the left
 * side the sphere edge is pushed the OTHER way (centre - basis*radius, fnmsubs) than in the item test.
 * Returns r3 = 1 visible / 0 culled. */
void port_TObjChip_IsPointOnScreen(CPUState* ctx) {
    const u32 centre = ctx->gpr[4];
    const f32 distance = (f32)ctx->fpr[1], radius = (f32)ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 cam = sp + STK_CHIP_CAM_POINT;                           /* camera-space point: x +0x18, z +0x20 */
    u32 result;
    guest_call(ctx, K_Nj_CalcPoint, 0, centre, cam);
    const f32 camZ = g_f32(ctx, cam + 8), camX = g_f32(ctx, cam);
    const f32 zero = g_f32(ctx, K_ZERO_CHIP);
    if (!(camZ <= zero)) result = 0;
    else if (!(camZ >= -distance)) result = 0;
    else {
        const f32 right = g_f32(ctx, K_RIGHT_CHIP);
        /* the left branch projects into sp+0x10, the right branch into sp+8 */
        result = side_test(ctx, centre, radius, camX, 0, cam, sp + STK_PROJ_OUT_LEFT, sp + STK_PROJ_OUT, zero, right);
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x50);
}

/* PSO3_TItemDualTrail_GetVisibilityLOD (original: 0x800C5C8C, 133 instr, frame 0x70)
 *   r3 = the dual-trail item object (OBJ_POS = +0x38 world position, OBJ_FLAGS = +4, OBJ_VIS_STATE = +0x1E)
 *   f1 = LOD distance: nearer than this (in camera -z) is LOD 1, farther is LOD 2
 *   f2 = draw distance (cull when farther than this or behind the camera)
 *   f3 = sphere radius used for the side test (and for the distance-only test)
 * Returns r3 (and stores it in OBJ_VIS_STATE, s16 at +0x1E):
 *   0 = culled, 1 = visible and near, 2 = visible but beyond the LOD distance.
 * Side effects: if the object has OBJ_FLAG_DISTANCE_ONLY (0x400), the answer is 1/0 from
 * DistXZSq_Thunk(pos, f3) with no projection.  If TAdDrawLineCtrl_GetInstance() == 1 (the debug
 * draw-line tool owns the frame) nothing is recomputed and the previously stored state is returned. */
void port_TItemDualTrail_GetVisibilityLOD(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const f32 lod_dist = (f32)ctx->fpr[1], draw_dist = (f32)ctx->fpr[2], radius = (f32)ctx->fpr[3];
    const u32 sp = port_frame_enter(ctx, 0x70);
    const u32 cam = sp + STK_CAM_POINT;                  /* camera-space point x +0x10 / z +0x18 */
    u32 result;
    if (g_u16(ctx, obj + OBJ_FLAGS) & OBJ_FLAG_DISTANCE_ONLY) {
        set_fpr(ctx, 1, radius);
        result = guest_call(ctx, K_DistXZSq_Thunk, obj + OBJ_POS) ? 1 : 0;
        g_w16(ctx, obj + OBJ_VIS_STATE, result);
    } else if (guest_call(ctx, K_GetInstance) == 1) {
        result = (u32)g_s16(ctx, obj + OBJ_VIS_STATE);   /* lha: sign-extended, nothing recomputed */
    } else {
        guest_call(ctx, K_Nj_CalcPointCur, obj + OBJ_POS, cam);
        const f32 camZ = g_f32(ctx, cam + 8), camX = g_f32(ctx, cam);
        const f32 zero = g_f32(ctx, K_ZERO_FIGURE);
        if (!(camZ <= zero)) result = 0;
        else if (!(camZ >= -draw_dist)) result = 0;
        else {
            const f32 right = g_f32(ctx, K_RIGHT_FIGURE);
            if (!side_test(ctx, obj + OBJ_POS, radius, camX, 1, cam, sp + STK_PROJ_OUT, sp + STK_PROJ_OUT, zero, right)) result = 0;
            else result = (camZ >= -lod_dist) ? 1 : 2;
        }
        g_w16(ctx, obj + OBJ_VIS_STATE, result);
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x70);
}

/* PSO3_TCFigureCreatureBase_IsOnScreen (original: 0x800C5EA0, 117 instr, frame 0x50)
 *   r3 = the creature figure (OBJ_POS = +0x38, OBJ_FLAGS = +4, OBJ_VIS_STATE = +0x1E)
 *   f1 = draw distance, f2 = sphere radius (side test and the distance-only test)
 * Same as DualTrail_GetVisibilityLOD without the LOD split: returns r3 = 1 visible / 0 culled and
 * stores it in OBJ_VIS_STATE (+0x1E).  OBJ_FLAG_DISTANCE_ONLY objects use DistXZSq_Thunk(pos, radius)
 * instead of the projection; while TAdDrawLineCtrl_GetInstance() == 1 the stored state is returned. */
void port_TCFigureCreatureBase_IsOnScreen(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const f32 draw_dist = (f32)ctx->fpr[1], radius = (f32)ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 cam = sp + STK_CAM_POINT;
    u32 result;
    if (g_u16(ctx, obj + OBJ_FLAGS) & OBJ_FLAG_DISTANCE_ONLY) {
        set_fpr(ctx, 1, radius);
        result = guest_call(ctx, K_DistXZSq_Thunk, obj + OBJ_POS) ? 1 : 0;
        g_w16(ctx, obj + OBJ_VIS_STATE, result);
    } else if (guest_call(ctx, K_GetInstance) == 1) {
        result = (u32)g_s16(ctx, obj + OBJ_VIS_STATE);
    } else {
        guest_call(ctx, K_Nj_CalcPointCur, obj + OBJ_POS, cam);
        const f32 camZ = g_f32(ctx, cam + 8), camX = g_f32(ctx, cam);
        const f32 zero = g_f32(ctx, K_ZERO_FIGURE);
        if (!(camZ <= zero)) result = 0;
        else if (!(camZ >= -draw_dist)) result = 0;
        else {
            const f32 right = g_f32(ctx, K_RIGHT_FIGURE);
            result = side_test(ctx, obj + OBJ_POS, radius, camX, 1, cam, sp + STK_PROJ_OUT, sp + STK_PROJ_OUT, zero, right);
        }
        g_w16(ctx, obj + OBJ_VIS_STATE, result);
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x50);
}

/* PSO3_TObjLaboDesignBase_IsOnScreen (original: 0x801D7F0C, 40 instr, frame 0x30)
 *   r3 = laboratory decoration object (OBJ_POS = +0x38, OBJ_VIS_STATE = +0x1E)
 *   f1 = draw distance, f2 = radius
 * Returns r3 = visibility (s16 OBJ_VIS_STATE):
 *   - while TAdDrawLineCtrl_GetInstance() == 1: the stored state, nothing recomputed;
 *   - when the object is closer to the camera object (K_CAMERA_OBJ_PTR -> +0x178) than `radius` in the
 *     XZ plane (squared distance < radius*radius): state set to 1 (visible) without any projection;
 *   - otherwise the answer of TCFigureCreatureBase_IsOnScreen(obj, f1, f2). */
void port_TObjLaboDesignBase_IsOnScreen(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const f32 draw_dist = (f32)ctx->fpr[1], radius = (f32)ctx->fpr[2];
    port_frame_enter(ctx, 0x30);
    u32 result;
    if (guest_call(ctx, K_GetInstance) == 1) {
        result = (u32)g_s16(ctx, obj + OBJ_VIS_STATE);
    } else {
        const u32 camera = g_u32(ctx, K_CAMERA_OBJ_PTR);
        guest_call(ctx, K_Vec3_DistXZSq_b, obj + OBJ_POS, camera + CAMOBJ_POS);
        const f32 dist2 = (f32)ctx->fpr[1];              /* the callee's f1 result */
        const f32 near2 = (f32)((f64)radius * (f64)radius);
        if (!(dist2 >= near2)) {
            g_w16(ctx, obj + OBJ_VIS_STATE, 1);
            result = (u32)g_s16(ctx, obj + OBJ_VIS_STATE);
        } else {
            set_fpr(ctx, 1, draw_dist);
            set_fpr(ctx, 2, radius);
            result = guest_call(ctx, K_TCFigureCreatureBase_IsOnScreen, obj);
        }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x30);
}
