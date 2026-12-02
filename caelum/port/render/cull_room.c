/* cull_room.c - readable ports of the ROOM culling (the per-room visibility pass of the map scene).
 *
 * See cull_scene.c (render/) for the section / bounding-circle model and the meaning of the section record
 * (+0x04 centre X, +0x08 Y, +0x0C Z, +0x1C bounding radius, +0x30 flag word with VISIBLE = 0x10000, OWN_LIST = 0x80000).
 * This file holds the other callers of the same tests, used while the player is in a known room:
 *
 *   RoomCull_UpdateAllAndVisibility  - the per-frame entry.  Finds the room the camera is in.  If there is none (or the
 *                                      room is not in the room-link table) it falls back to RoomCull_UpdateVisibility.
 *                                      Otherwise: the camera's own room is visible, the rooms linked to it get a simple
 *                                      distance + facing test, and every other "negative key" section gets the full
 *                                      cone test (Camera_TestObjectFacingVisible).
 *   RoomCull_UpdateVisibility        - no room known: tests every section with the full view-cone test (the same test as
 *                                      TScene_CullVisibleObjects, but with the manager's far distance only).
 *   Camera_TestObjectFacingVisible   - the full cone test for ONE section (see below).
 *   Camera_IsPointVisible            - "is this centre, with its radius, on the visible side of one cone edge".
 *
 * THE CONE TEST (what a widescreen mod has to know)
 *   camera +0x19C (s32 Ninja angle, 0x10000 = 360 degrees) is the HALF-ANGLE of the camera's view cone; the two cone edges
 *   are the camera forward vector turned by +angle and by -angle (about Y).  Tests, in this order, on the ground plane only
 *   (Y ignored):
 *     d2   = squared XZ distance section centre - camera
 *     d2 <  radius^2         -> inside the bounding circle: VISIBLE
 *     d2 >  farDist^2        -> too far: NOT visible       (farDist = section manager +0x0C; the manager is the
 *                                                          pointer at r13-0x5394)
 *     dot  = normalised(centre - camera) . camera forward
 *     dot <  0.0             -> behind the camera: NOT visible
 *     dot >= 0.5             -> the 0.5 shortcut: within about +-60 degrees of straight ahead, no edge test needed: VISIBLE
 *                               (a NaN dot is also VISIBLE)
 *     0 <= dot < 0.5         -> near or outside the cone edge: IsPointVisible against the +angle edge, then (only if
 *                               that said no) against the -angle edge; VISIBLE if either says yes.
 *   Camera_IsPointVisible(centre, delta, edge, radius): the edge vector is the direction of the cone edge.  It says NO when
 *   delta . edge < 0 (the centre lies behind the edge's direction); otherwise it measures the distance from the centre to
 *   the line through the camera (X, 0, Z) along `edge` (callee 0x80390510, returns a distance, not a square) and says YES
 *   when that distance <= radius.
 *   Only bit 0x10000 (VISIBLE) of the section flags is set / cleared; the visible-section counter at param+0x1C is bumped
 *   by RoomCull_UpdateVisibility only (the room-link test of UpdateAll does not touch it).
 *   NOTE for widescreen: the PC host wraps 0x8011D3C0 / 0x8011CA10 and temporarily widens camera+0x19C; the ports below do
 *   nothing of the kind and behave exactly like the original.
 */
#include "port.h"

/* ---- r13 / r2 constants (small data / float pool) ---- */
static const u32 K_R2 = G_QOPC_R2;                          /* float constant pool (r2) */
static const u32 K_SceneRecords = 0x80581F20u - 0x5394u;      /* r13-0x5394: u32 -> section manager (0 = no scene) */
static const u32 K_Camera       = 0x80581F20u - 0x5DB8u;      /* r13-0x5DB8: u32 -> camera object */
static const u32 K_RoomLinks    = 0x80581F20u - 0x5340u;      /* r13-0x5340: u32 -> room link table (see ROOMTAB_*) */
static const u32 K_RefVectorA   = G_REF_VECTOR_A;                /* 3 x f32, lis -0x7fc1; addi 0x310: reference direction (0,0,-1) of UpdateVisibility */
static const u32 K_RefVectorB   = G_REF_VECTOR_B;                /* 3 x f32, lis -0x7fc1; addi 0x328: reference direction of UpdateAll */
static const u32 K_NjMatrixSrc  = G_NJ_ENVMAP_MATRIX;                /* matrix given to PushMatrixFrom (lis -0x7fac; addi -0x2cc0) */

#define R2_ZERO 0x6650u        /* r2-0x6650: f32 0.0 (also the Y of every flattened vector) */
#define R2_HALF 0x6628u        /* r2-0x6628: 0.5f (the dot-product shortcut) */
#define R2_REFZ 0x6644u        /* r2-0x6644: the Z of the stack reference vector in UpdateAll (-1.0f) */

/* ---- callees ---- */
static const u32 K_Nj_PushMatrixFrom   = PSO3_Nj_PushMatrixFrom_80387E78;
static const u32 K_Nj_RotateY          = PSO3_Nj_RotateY_80387898;
static const u32 K_Nj_CalcVector       = PSO3_Nj_CalcVector_80387438;
static const u32 K_Nj_Vec3_Normalize   = PSO3_Nj_Vec3_Normalize;
static const u32 K_Nj_PopMatrix        = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Nj_PopMatrixN       = PSO3_Nj_PopMatrixN_80387EE0;
static const u32 K_Nj_Vec3_Dot         = PSO3_Nj_Vec3_Dot_80387044;
static const u32 K_Nj_Vec3_Sub         = PSO3_Nj_Vec3_Sub_803879F4;
static const u32 K_PointLineDistance   = 0x80390510u;   /* (point, line {origin xyz, direction xyz}, out nearest point) -> distance in f1 */
static const u32 K_Vec3_Copy           = PSO3_Vec3_Copy_8000EF4C;
static const u32 K_Vec3_DistXZSq_b     = PSO3_Vec3_DistXZSq_b;
static const u32 K_SceneObjList_UpdateVisibleFlags = PSO3_SceneObjList_UpdateVisibleFlags;
static const u32 K_Camera_IsPointVisible           = PSO3_Camera_IsPointVisible;
static const u32 K_Camera_TestObjectFacingVisible  = PSO3_Camera_TestObjectFacingVisible;
static const u32 K_RoomCull_FindNearestRoom        = PSO3_RoomCull_FindNearestRoom;
static const u32 K_RoomCull_UpdateVisibility       = PSO3_RoomCull_UpdateVisibility;
static const u32 K_Table5394_FindRecordByKey       = PSO3_Table5394_FindRecordByKey;

/* ---- structures ---- */
enum { MGR_COUNT = 0x08,      /* s16: number of section records */
       MGR_ARRAY = 0x10,      /* u32: -> section records */
       MGR_FARDIST = 0x0C };  /* f32: far cull distance */
enum { SEC_KEY = 0x00,        /* s32: room key (negative = "always cone-tested" section) */
       SEC_X = 0x04, SEC_Z = 0x0C, SEC_RADIUS = 0x1C, SEC_FLAGS = 0x30, SEC_STRIDE = 0x34 };
enum { SECF_VISIBLE = 0x00010000, SECF_OWN_LIST = 0x00080000 };
enum { CAM_X = 0x178, CAM_Z = 0x180, CAM_YAW = 0x194, CAM_HALF_ANGLE = 0x19C };
enum { SCENE_VISIBLE_COUNT = 0x1C };   /* param+0x1C: number of visible sections */
/* room link table (r13-0x5340): +4 s32 entry count n; +8 n entries of 12 bytes; then an array of s16 room keys */
enum { ROOMTAB_COUNT = 0x04, ROOMTAB_ENTRIES = 0x08, ROOMTAB_ENTRY_SIZE = 0x0C,
       ENTRY_KEY = 0x00,      /* s32: the room this entry describes */
       ENTRY_LINKS_N = 0x04,  /* s32: number of linked rooms */
       ENTRY_LINKS_FIRST = 0x08 }; /* s32: index of the first linked room in the s16 array */

static f32 r2f(CPUState* ctx, u32 off_neg) { return g_f32(ctx, K_R2 - off_neg); }
static void wf32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x; x.f = v; g_w32(ctx, a, x.u); }
static void setf(CPUState* ctx, int r, f32 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }
static void copy_vec3(CPUState* ctx, u32 dst, u32 src) {   /* 3 words, as the original's lwz/stw triple */
    const u32 a = g_u32(ctx, src), b = g_u32(ctx, src + 4), c = g_u32(ctx, src + 8);
    g_w32(ctx, dst, a); g_w32(ctx, dst + 4, b); g_w32(ctx, dst + 8, c);
}
static void set_visible(CPUState* ctx, u32 sec, int visible) {
    const u32 f = g_u32(ctx, sec + SEC_FLAGS);
    g_w32(ctx, sec + SEC_FLAGS, visible ? (f | SECF_VISIBLE) : (f & ~(u32)SECF_VISIBLE));
}
static void bump_visible_count(CPUState* ctx, u32 self) {
    g_w32(ctx, self + SCENE_VISIBLE_COUNT, g_u32(ctx, self + SCENE_VISIBLE_COUNT) + 1);
}

/* out = normalised(`in` turned about Y by `angle`), via the Ninja matrix stack.  pop_n: UpdateVisibility pops with
 * PopMatrixN(1), the other two functions with PopMatrix (r3 unused). */
static void turned_vector(CPUState* ctx, u32 angle, u32 in, u32 out, int pop_n) {
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjMatrixSrc);
    guest_call(ctx, K_Nj_RotateY, 0, angle);
    guest_call(ctx, K_Nj_CalcVector, 0, in, out);
    guest_call(ctx, K_Nj_Vec3_Normalize, out);
    if (pop_n) guest_call(ctx, K_Nj_PopMatrixN, 1);
    else       guest_call(ctx, K_Nj_PopMatrix);
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011C668 PSO3_Camera_IsPointVisible (44 instr)
 * One cone-edge test.  r3 = scene (unused), r4 = centre point (3 f32), r5 = delta vector (centre - camera, normalised),
 * r6 = edge vector (cone edge direction, normalised), f1 = radius.  Returns r3 = 1 if the centre, with its radius,
 * lies on the visible side of the edge, else 0.  Host-side effects: none.
 * Frame 0x50: sp+8 receives the nearest point on the edge line (written by the callee), sp+0x14 = line origin
 * (camera X, 0, camera Z), sp+0x20 = line direction (copy of the edge vector).
 * ------------------------------------------------------------------------------------------------ */
void port_Camera_IsPointVisible(CPUState* ctx) {
    const u32 point = ctx->gpr[4], delta = ctx->gpr[5], edge = ctx->gpr[6];
    const double radius = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x50);
    enum { L_NEAREST = 0x08, L_LINE = 0x14, L_DIR = 0x20 };

    /* behind the edge direction (delta . edge < 0) -> not visible */
    guest_call(ctx, K_Nj_Vec3_Dot, delta, edge);
    const f32 dot = (f32)ctx->fpr[1];
    const f32 zero = r2f(ctx, R2_ZERO);
    if (dot < zero) {                         /* behind the edge direction: not visible */
        ctx->gpr[3] = 0;
    } else {
        /* line = through the camera (X, 0, Z) along the edge; distance from the centre to that line */
        const u32 cam = g_u32(ctx, K_Camera);
        g_w32(ctx, sp + L_LINE,     g_u32(ctx, cam + CAM_X));
        wf32(ctx, sp + L_LINE + 4, zero);
        g_w32(ctx, sp + L_LINE + 8, g_u32(ctx, cam + CAM_Z));
        copy_vec3(ctx, sp + L_DIR, edge);
        guest_call(ctx, K_PointLineDistance, point, sp + L_LINE, sp + L_NEAREST);
        /* visible when distance <= radius (an unordered compare, NaN, is "not visible") */
        ctx->gpr[3] = (ctx->fpr[1] <= radius) ? 1u : 0u;
    }
    port_frame_leave(ctx, 0x50);
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011D1BC PSO3_Camera_TestObjectFacingVisible (129 instr)
 * Full view-cone test of ONE section (see the file header), sets / clears its VISIBLE bit and returns the answer.
 * r3 = scene, r4 = section record, r5 = camera position (3 f32; X and Z used), r6 = camera forward vector
 * (normalised), r7 = cone half-angle (Ninja angle, camera +0x19C).  Returns r3 = 1 visible / 0 not.
 * Does NOT touch the visible-section counter.  Host-side effects: none.
 * Frame 0x40: sp+8 = delta (x, 0, z), sp+0x14 = section position (x, 0, z), sp+0x20 = cone edge vector.
 * ------------------------------------------------------------------------------------------------ */
void port_Camera_TestObjectFacingVisible(CPUState* ctx) {
    const u32 self = ctx->gpr[3], sec = ctx->gpr[4], campos = ctx->gpr[5], fwd = ctx->gpr[6], angle = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, 0x40);
    enum { L_DELTA = 0x08, L_POS = 0x14, L_EDGE = 0x20 };
    u32 result;

    /* flatten: section position (x, 0, z) and delta to the camera (dx, 0, dz); squared distances for the early outs */
    const f32 zero = r2f(ctx, R2_ZERO);
    const f32 dy2 = (f32)(zero * zero);
    const f32 secx = g_f32(ctx, sec + SEC_X), secz = g_f32(ctx, sec + SEC_Z);
    wf32(ctx, sp + L_POS, secx); wf32(ctx, sp + L_POS + 4, zero); wf32(ctx, sp + L_POS + 8, secz);
    const f32 far_d = g_f32(ctx, g_u32(ctx, K_SceneRecords) + MGR_FARDIST);
    const f32 dx = (f32)(secx - g_f32(ctx, campos));
    wf32(ctx, sp + L_DELTA + 4, zero);
    wf32(ctx, sp + L_DELTA, dx);
    const f32 dx2 = (f32)(dx * dx);
    const f32 dz = (f32)(secz - g_f32(ctx, campos + 8));
    wf32(ctx, sp + L_DELTA + 8, dz);
    const f32 dz2 = (f32)(dz * dz);
    const f32 radius = g_f32(ctx, sec + SEC_RADIUS);
    const f32 d2 = (f32)(dz2 + (f32)(dx2 + dy2));          /* squared ground distance */
    const f32 r2 = (f32)(radius * radius);
    const f32 far2 = (f32)(far_d * far_d);

    if (d2 < r2) {                                         /* inside the bounding circle */
        set_visible(ctx, sec, 1); result = 1;
    } else if (d2 > far2) {                                /* too far */
        set_visible(ctx, sec, 0); result = 0;
    } else {
        /* facing test: dot of the normalised delta with the camera forward vector */
        guest_call(ctx, K_Nj_Vec3_Normalize, sp + L_DELTA);
        guest_call(ctx, K_Nj_Vec3_Dot, fwd, sp + L_DELTA);
        const f32 dot = (f32)ctx->fpr[1];
        if (dot < r2f(ctx, R2_ZERO)) {                     /* behind the camera */
            set_visible(ctx, sec, 0); result = 0;
        } else if (dot >= r2f(ctx, R2_ZERO) && dot < r2f(ctx, R2_HALF)) {
            /* near the cone edge: +angle edge, then (if that said no) the -angle edge */
            turned_vector(ctx, angle, fwd, sp + L_EDGE, 0);
            setf(ctx, 1, g_f32(ctx, sec + SEC_RADIUS));
            int vis = guest_call(ctx, K_Camera_IsPointVisible, self, sp + L_POS, sp + L_DELTA, sp + L_EDGE) != 0;
            if (!vis) {
                turned_vector(ctx, 0u - angle, fwd, sp + L_EDGE, 0);
                setf(ctx, 1, g_f32(ctx, sec + SEC_RADIUS));
                vis = guest_call(ctx, K_Camera_IsPointVisible, self, sp + L_POS, sp + L_DELTA, sp + L_EDGE) != 0;
            }
            set_visible(ctx, sec, vis); result = vis ? 1u : 0u;
        } else {                                           /* dot >= 0.5 (or NaN): well inside the cone */
            set_visible(ctx, sec, 1); result = 1;
        }
    }
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x40);
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011D3C0 PSO3_RoomCull_UpdateVisibility (191 instr)
 * Sets / clears VISIBLE of every section with the full cone test of Camera_TestObjectFacingVisible (but inline, and
 * counting).  r3 = scene (this+0x1C = visible-section count, reset to 0 here).  No return value.
 * Sections flagged 0x80000 are left to SceneObjList_UpdateVisibleFlags.  Does nothing when there is no section manager.
 * Host-side effects: none (Ninja matrix stack only).
 * Frame 0x60: sp+8 section position (x,0,z), sp+0x14 reference / cone-edge vector, sp+0x20 delta, sp+0x2C camera forward.
 * ------------------------------------------------------------------------------------------------ */
void port_RoomCull_UpdateVisibility(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    enum { L_POS = 0x08, L_EDGE = 0x14, L_DELTA = 0x20, L_FWD = 0x2C };

    /* step 1: start from the reference direction (0,0,-1) */
    copy_vec3(ctx, sp + L_EDGE, K_RefVectorA);             /* reference direction (stored even when there is no scene) */
    if (g_u32(ctx, K_SceneRecords) != 0) {
        g_w32(ctx, self + SCENE_VISIBLE_COUNT, 0);
        const f32 mgr_far = g_f32(ctx, g_u32(ctx, K_SceneRecords) + MGR_FARDIST);
        const f32 far2 = (f32)(mgr_far * mgr_far);

        /* camera forward = reference vector turned by the camera yaw, normalised */
        guest_call(ctx, K_Nj_PushMatrixFrom, K_NjMatrixSrc);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, K_Camera) + CAM_YAW));
        guest_call(ctx, K_Nj_CalcVector, 0, sp + L_EDGE, sp + L_FWD);
        guest_call(ctx, K_Nj_Vec3_Normalize, sp + L_FWD);
        guest_call(ctx, K_Nj_PopMatrixN, 1);

        /* step 2: cone-test every section (own-list sections are delegated) */
        u32 sec = g_u32(ctx, g_u32(ctx, K_SceneRecords) + MGR_ARRAY);
        for (s32 i = 0; i < g_s16(ctx, g_u32(ctx, K_SceneRecords) + MGR_COUNT); i++, sec += SEC_STRIDE) {
            if (g_u32(ctx, sec + SEC_FLAGS) & SECF_OWN_LIST) {
                guest_call(ctx, K_SceneObjList_UpdateVisibleFlags, self, sec);
                continue;
            }
            const f32 secx = g_f32(ctx, sec + SEC_X), secz = g_f32(ctx, sec + SEC_Z);
            const f32 zero = r2f(ctx, R2_ZERO);
            wf32(ctx, sp + L_POS, secx); wf32(ctx, sp + L_POS + 4, zero); wf32(ctx, sp + L_POS + 8, secz);
            const u32 cam = g_u32(ctx, K_Camera);
            const f32 dy2 = (f32)(zero * zero);
            const f32 dx = (f32)(secx - g_f32(ctx, cam + CAM_X));
            wf32(ctx, sp + L_DELTA + 4, zero);
            wf32(ctx, sp + L_DELTA, dx);
            const f32 dx2 = (f32)(dx * dx);
            const f32 dz = (f32)(secz - g_f32(ctx, cam + CAM_Z));
            wf32(ctx, sp + L_DELTA + 8, dz);
            const f32 dz2 = (f32)(dz * dz);
            const f32 radius = g_f32(ctx, sec + SEC_RADIUS);
            const f32 d2 = (f32)(dz2 + (f32)(dx2 + dy2));
            if (d2 < (f32)(radius * radius)) {             /* inside the bounding circle */
                set_visible(ctx, sec, 1); bump_visible_count(ctx, self);
                continue;
            }
            if (d2 > far2) {                               /* too far */
                set_visible(ctx, sec, 0);
                continue;
            }
            guest_call(ctx, K_Nj_Vec3_Normalize, sp + L_DELTA);
            guest_call(ctx, K_Nj_Vec3_Dot, sp + L_FWD, sp + L_DELTA);
            const f32 dot = (f32)ctx->fpr[1];
            if (dot < r2f(ctx, R2_ZERO)) {                 /* behind the camera */
                set_visible(ctx, sec, 0);
                continue;
            }
            if (dot >= r2f(ctx, R2_ZERO) && dot < r2f(ctx, R2_HALF)) {
                turned_vector(ctx, g_u32(ctx, g_u32(ctx, K_Camera) + CAM_HALF_ANGLE), sp + L_FWD, sp + L_EDGE, 1);
                setf(ctx, 1, g_f32(ctx, sec + SEC_RADIUS));
                int vis = guest_call(ctx, K_Camera_IsPointVisible, self, sp + L_POS, sp + L_DELTA, sp + L_EDGE) != 0;
                if (!vis) {
                    turned_vector(ctx, 0u - g_u32(ctx, g_u32(ctx, K_Camera) + CAM_HALF_ANGLE), sp + L_FWD, sp + L_EDGE, 1);
                    setf(ctx, 1, g_f32(ctx, sec + SEC_RADIUS));
                    vis = guest_call(ctx, K_Camera_IsPointVisible, self, sp + L_POS, sp + L_DELTA, sp + L_EDGE) != 0;
                }
                set_visible(ctx, sec, vis);
                if (vis) bump_visible_count(ctx, self);
            } else {                                       /* dot >= 0.5 (or NaN): well inside the cone */
                set_visible(ctx, sec, 1); bump_visible_count(ctx, self);
            }
        }
    }
    port_frame_leave(ctx, 0x60);
}

/* ------------------------------------------------------------------------------------------------
 * 0x8011CA10 PSO3_RoomCull_UpdateAllAndVisibility (175 instr)
 * Per-frame room culling entry.  r3 = scene.  No return value.  Host-side effects: none (Ninja matrix stack only).
 *  1. room = RoomCull_FindNearestRoom(camera position).  room < 0 -> RoomCull_UpdateVisibility(scene); done.
 *  2. find `room` in the room link table (r13-0x5340).  Not found -> RoomCull_UpdateVisibility(scene); done.
 *  3. the camera's own room (section whose key == room) is VISIBLE.
 *  4. each room linked to it (s16 keys): inside its radius -> VISIBLE; else facing test with the manager's far distance:
 *     VISIBLE only if dot(centre - camera, camera forward) >= 0 AND the squared XZ distance < far^2.  (3-D delta here:
 *     Nj_Vec3_Sub keeps Y.)  Rooms missing from the section list are skipped.
 *  5. every other section: 0x80000 -> SceneObjList_UpdateVisibleFlags; key < 0 -> Camera_TestObjectFacingVisible (the full
 *     cone test with camera+0x19C as the half-angle); other keys keep their current flag.
 * Frame 0x70: sp+8 camera forward, sp+0x14 reference vector copy, sp+0x20 rotated reference, sp+0x2C (0,0,-1),
 * sp+0x38 centre - camera (3-D).
 * ------------------------------------------------------------------------------------------------ */
void port_RoomCull_UpdateAllAndVisibility(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x70);
    enum { L_FWD = 0x08, L_REF = 0x14, L_ROT = 0x20, L_REFZ = 0x2C, L_DELTA = 0x38 };

    /* step 1: which room is the camera in? */
    const u32 camPosOf = g_u32(ctx, K_Camera) + CAM_X;
    const s32 room = (s32)guest_call(ctx, K_RoomCull_FindNearestRoom, camPosOf);
    if (room < 0) {
        guest_call(ctx, K_RoomCull_UpdateVisibility, self);
        port_frame_leave(ctx, 0x70);
        return;
    }

    /* step 2: find the camera room's entry in the room link table */
    const u32 tab = g_u32(ctx, K_RoomLinks);
    const s32 n = g_s32(ctx, tab + ROOMTAB_COUNT);
    u32 entry = tab + ROOMTAB_ENTRIES;
    s32 idx = 0;
    while (idx < n && (s32)g_u32(ctx, entry + ENTRY_KEY) != room) { entry += ROOMTAB_ENTRY_SIZE; idx++; }
    if (idx >= n) {                                        /* camera room not in the link table */
        guest_call(ctx, K_RoomCull_UpdateVisibility, self);
        port_frame_leave(ctx, 0x70);
        return;
    }

    /* step 3: the camera's own room is visible */
    const u32 own = guest_call(ctx, K_Table5394_FindRecordByKey, (u32)room);
    if (own != 0) g_w32(ctx, own + SEC_FLAGS, g_u32(ctx, own + SEC_FLAGS) | SECF_VISIBLE);

    /* step 4: the linked rooms get the simple distance + facing test */
    const u32 links = tab + (u32)g_s32(ctx, tab + ROOMTAB_COUNT) * ROOMTAB_ENTRY_SIZE + ROOMTAB_ENTRIES;   /* s16 key array */
    for (s32 j = 0; j < g_s32(ctx, entry + ENTRY_LINKS_N); j++) {
        const u32 key = (u32)(s32)g_s16(ctx, links + 2u * (u32)(g_s32(ctx, entry + ENTRY_LINKS_FIRST) + j));
        const u32 rec = guest_call(ctx, K_Table5394_FindRecordByKey, key);
        if (rec == 0) continue;
        guest_call(ctx, K_Vec3_DistXZSq_b, rec + SEC_X, g_u32(ctx, K_Camera) + CAM_X);
        const f32 d2 = (f32)ctx->fpr[1];
        const f32 radius = g_f32(ctx, rec + SEC_RADIUS);
        if (d2 < (f32)(radius * radius)) {                 /* inside the bounding circle */
            set_visible(ctx, rec, 1);
            continue;
        }
        guest_call(ctx, K_Vec3_Copy, sp + L_DELTA, rec + SEC_X);
        guest_call(ctx, K_Nj_Vec3_Sub, sp + L_DELTA, g_u32(ctx, K_Camera) + CAM_X);
        guest_call(ctx, K_Nj_Vec3_Normalize, sp + L_DELTA);
        wf32(ctx, sp + L_REFZ + 4, r2f(ctx, R2_ZERO));     /* (0, 0, -1) */
        wf32(ctx, sp + L_REFZ, r2f(ctx, R2_ZERO));
        wf32(ctx, sp + L_REFZ + 8, r2f(ctx, R2_REFZ));
        guest_call(ctx, K_Nj_PushMatrixFrom, K_NjMatrixSrc);
        guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, K_Camera) + CAM_YAW));
        guest_call(ctx, K_Nj_CalcVector, 0, sp + L_REFZ, sp + L_ROT);
        guest_call(ctx, K_Nj_PopMatrix);
        guest_call(ctx, K_Nj_Vec3_Normalize, sp + L_ROT);
        guest_call(ctx, K_Nj_Vec3_Dot, sp + L_DELTA, sp + L_ROT);
        const f32 dot = (f32)ctx->fpr[1];
        if (dot < r2f(ctx, R2_ZERO)) {                     /* behind the camera */
            set_visible(ctx, rec, 0);
            continue;
        }
        const f32 far_d = g_f32(ctx, g_u32(ctx, K_SceneRecords) + MGR_FARDIST);
        set_visible(ctx, rec, d2 < (f32)(far_d * far_d));
    }

    /* step 5: camera forward vector for the final pass over all sections */
    copy_vec3(ctx, sp + L_REF, K_RefVectorB);
    guest_call(ctx, K_Nj_PushMatrixFrom, K_NjMatrixSrc);
    guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, K_Camera) + CAM_YAW));
    guest_call(ctx, K_Nj_CalcVector, 0, sp + L_REF, sp + L_FWD);
    guest_call(ctx, K_Nj_Vec3_Normalize, sp + L_FWD);
    guest_call(ctx, K_Nj_PopMatrix);

    u32 sec = g_u32(ctx, g_u32(ctx, K_SceneRecords) + MGR_ARRAY);
    for (s32 i = 0; i < g_s16(ctx, g_u32(ctx, K_SceneRecords) + MGR_COUNT); i++, sec += SEC_STRIDE) {
        if (g_u32(ctx, sec + SEC_FLAGS) & SECF_OWN_LIST) {
            guest_call(ctx, K_SceneObjList_UpdateVisibleFlags, self, sec);
        } else if ((s32)g_u32(ctx, sec + SEC_KEY) < 0) {
            const u32 cam = g_u32(ctx, K_Camera);
            guest_call(ctx, K_Camera_TestObjectFacingVisible, self, sec, cam + CAM_X, sp + L_FWD, g_u32(ctx, cam + CAM_HALF_ANGLE));
        }
    }
    port_frame_leave(ctx, 0x70);
}
