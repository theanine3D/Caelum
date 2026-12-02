/* Ninja collision math used against scene parts (Collision_PartListsIntersect, SweepVsObjectParts,
 * Obj_CalcScreenDistance). Every float operation follows the PPC instruction sequence: single-precision
 * operations round each result to float, the double-precision Newton steps after frsqrte stay double, and
 * frsqrte itself is the recompiler's ppc_frsqrte. Compared with the original by tools/check_ports_generic.py.
 * See pso_ep3_caelum_modkit_port_scope.md, step 3. */
#include "port.h"
#include <string.h>

typedef double f64_t;
/* lfs: float to double; a signalling NaN comes out quiet, as the recompiler's host conversion leaves it
 * (done explicitly, so an optimizer folding a load / store pair cannot keep it signalling) */
static inline f64_t lfs(CPUState* c, u32 a) {
    u32 b = mem_read32(c, a);
    if ((b & 0x7F800000u) == 0x7F800000u && (b & 0x007FFFFFu)) b |= 0x00400000u;
    float f; memcpy(&f, &b, 4); return (f64_t)f;
}
static inline f64_t lfd(CPUState* c, u32 a) { u64 b = mem_read64(c, a); f64_t d; memcpy(&d, &b, 8); return d; }
static inline void stfs(CPUState* c, u32 a, f64_t v) { float f = (float)v; u32 b; memcpy(&b, &f, 4); mem_write32(c, a, b); }
static inline f64_t fs(f64_t v) { return (f64_t)(float)v; }      /* the single-precision rounding of fadds / fmuls / frsp */
static inline f64_t fabs_(f64_t v) { u64 b; memcpy(&b, &v, 8); b &= 0x7FFFFFFFFFFFFFFFull; memcpy(&v, &b, 8); return v; }
static inline f64_t fneg(f64_t v) { u64 b; memcpy(&b, &v, 8); b ^= 0x8000000000000000ull; memcpy(&v, &b, 8); return v; }
#define K(off) lfs(ctx, ctx->gpr[2] + (u32)(s32)(off))
#define KD(off) lfd(ctx, ctx->gpr[2] + (u32)(s32)(off))
/* Constant-pool offsets from r2 (GUEST_R2): the value read there by this file (all from tools/port_peek.py). */
#define CP_NEAR_VERTICAL_EPS (-0x1F88) /* f32 0.025: tolerance for "same x" / "same slope" / on-segment tests */
#define CP_VERTICAL_LINE_A (-0x1F84) /* f32 1.0: x coefficient of a vertical line x = const */
#define CP_ZERO (-0x1F80) /* f32 0.0: sqrt threshold, vertical-line y coefficient */
#define CP_MEASURE_SCALE (-0x1F68) /* f32 0.5: scale of the point-line measure */
#define CP_QUAD_INSIDE_SCALE (-0x1F64) /* f32 1.025: slack on the quad size for the inside test */
#define CP_NOT_PERPENDICULAR_COS2 (-0x1EC8) /* f32 0.975: cos^2 limit */
#define CP_PLANE_SQRT_MIN (-0x1EF0) /* f32 0.0: sqrt threshold for the plane normal length */
#define CP_PLANE_DIST_SCALE (-0x1ED8) /* f32 1.0: numerator of the plane distance divide */
#define CP_DIRLEN_SQRT_MIN (-0x1EC0) /* f32 0.0: sqrt threshold for a direction length */
#define CP_PARALLEL_COS (-0x1EA8) /* f32 0.975: |cos| limit for parallel directions */
#define CP_LINE_DIST_MIN (-0x1F20) /* f32 0.025: squared distance below which the result is CP_LINE_DIST_TINY */
#define CP_LINE_DIST_TINY (-0x1F1C) /* f32 0.0: the result for a tiny distance, also the sqrt threshold */
#define CP_ZERO_PLANES (-0x1ED0) /* f32 0.0: zero fill / result for the plane routines */
#define CP_NORMAL_SQRT_MIN (-0x1F40) /* f32 0.0: sqrt threshold for a cross-product length */
#define CP_NORMAL_LENGTH (-0x1F28) /* f32 1.0: length the plane normals are scaled to */
#define CP_DET_EPS (-0x1F24) /* f32 0.025: smallest usable 2x2 determinant */
#define CP_FACE_SQRT_MIN (-0x1F60) /* f32 0.0: sqrt threshold in the sphere/box face tests */
#define CP_UNIT_LENGTH (-0x1F48) /* f32 1.0: length directions are normalised to */
#define CP_DIRECTION_MATCH_EPS (-0x1F44) /* f32 0.025: direction component match tolerance */
#define CP_CRAMER_ONE (-0x1ECC) /* f32 1.0: numerator of 1 / determinant */
#define CP_NEWTON_QUADS (-0x1F78) /* f64 pair 0.5, 3.0 for the Newton steps (default) */
#define CP_NEWTON_PLANE (-0x1EE8) /* f64 pair 0.5, 3.0 (plane distance) */
#define CP_NEWTON_PARALLEL (-0x1EB8) /* f64 pair 0.5, 3.0 (parallel test) */
#define CP_NEWTON_LINE (-0x1F18) /* f64 pair 0.5, 3.0 (point-line distance) */
#define CP_NEWTON_NORMAL (-0x1F38) /* f64 pair 0.5, 3.0 (unit normals) */
#define CP_NEWTON_FACE (-0x1F58) /* f64 pair 0.5, 3.0 (sphere/box faces) */

/* Field offsets of the collision records the port_Nj_Coll_* functions read (floats unless noted). */
enum {
    STK_QI_B_U = 0x50, STK_QI_B_V = 0x54, STK_QI_A_U = 0x70, STK_QI_A_V = 0x74,   /* QuadsIntersect: 2D projections of the quads */
    STK_SB_SPHERE_MAX = 0x18, STK_SB_SPHERE_MIN = 0x24, STK_SB_BOX_MAX = 0x30, STK_SB_BOX_MIN = 0x3C,   /* SphereBoxTouch: bounding boxes */
    STK_SB_EDGE_ORDER = 0x48, STK_SB_EDGE_NEXT = 0x4C, STK_SB_NEIGHBOUR_TABLE = 0x5C,    /* ... edge order (5 words), neighbour-face table */
    STK_SB_NORMALS = 0xBC, STK_SB_FACE_TABLE = 0x104,                                    /* ... face normals, face corner table */
    STK_LL_NEAR2 = 0x10, STK_LL_NEAR1 = 0x1C, STK_LL_PARALLEL_POINT = 0x28,   /* LineLineNearest: nearest points, parallel-case point copy */
    STK_LL_MEET_POINT_X = 0x34, STK_LL_MEET_POINT_Y = 0x38, STK_LL_MEET_POINT_Z = 0x3C,   /* ... the line where the two planes meet */
    STK_LL_MEET_DIR_X = 0x40, STK_LL_MEET_DIR_Y = 0x44, STK_LL_MEET_DIR_Z = 0x48,
    STK_LL_PLANE2_POINT = 0x4C, STK_LL_NORMAL2_X = 0x58, STK_LL_NORMAL2_Y = 0x5C, STK_LL_NORMAL2_Z = 0x60,
    STK_LL_PLANE1_POINT = 0x64, STK_LL_NORMAL1_X = 0x70, STK_LL_NORMAL1_Y = 0x74, STK_LL_NORMAL1_Z = 0x78,
    STK_PP_POINT = 0x08,   /* PlanePlaneLine: copy of plane A's point */
    STK_BB_B_MAX = 0x08, STK_BB_B_MIN = 0x14, STK_BB_A_MAX = 0x20, STK_BB_A_MIN = 0x2C,   /* BoxBoxIntersect: bounding boxes */
    STK_BB_FACE_B = 0x38, STK_BB_FACE_A = 0x68, STK_BB_FACE_TABLE = 0x98,             /* ... two faces being compared, the face index table */
    STK_QP_B_U = 0x08, STK_QP_B_V = 0x0C, STK_QP_A_U = 0x28, STK_QP_A_V = 0x2C,   /* QuadProjectionsOverlap: 2D copies of the quads (u, v pairs 8 bytes apart) */
    STK_Q2D_SAVED_R29 = 0x14, STK_Q2D_SAVED_R30 = 0x18, STK_Q2D_SAVED_R31 = 0x1C,   /* Quads2DOverlap: saved r29..r31 */
    NJV_Y = 0x04, NJV_Z = 0x08,                 /* 3D point / vector: x at +0 */
    NJSPHERE_RADIUS = 0x0C,                     /* sphere {x, y, z, radius} */
    NJLINE_DIR_X = 0x0C, NJLINE_DIR_Y = 0x10, NJLINE_DIR_Z = 0x14,       /* line {point, direction} */
    NJPLANE_NORMAL_X = 0x0C, NJPLANE_NORMAL_Y = 0x10, NJPLANE_NORMAL_Z = 0x14, /* plane {point, normal} */
    NJQUAD2D_P1 = 0x08, NJQUAD2D_P2 = 0x10, NJQUAD2D_P3 = 0x18,          /* 2D quad: four points 8 bytes apart */
};

/* the inline square root: x > 0 → frsqrte, three Newton steps in double (the constants 0.5 and 3.0, a pair of
 * doubles at r2-0x1F78 or, in later routines, their own copies), x * y rounded to single. `f0` is the register frsqrte would leave unchanged on a trap. */
static f64_t nsqrt_at(CPUState* ctx, f64_t x, f64_t f0, s32 half_at) {
    f64_t r;
    if (ppc_frsqrte(ctx, x, &r)) f0 = r;
    const f64_t half = KD(half_at), three = KD(half_at + 8);
    for (int i = 0; i < 3; i++) {
        const f64_t a = half * f0;
        f0 = a * (three - x * (f0 * f0));
    }
    return fs(x * f0);
}

static f64_t nsqrt(CPUState* ctx, f64_t x, f64_t f0) { return nsqrt_at(ctx, x, f0, CP_NEWTON_QUADS); }

/* the epilogue's psq_l restore: the second lane comes back from its single-precision copy */
static void restore_ps1(CPUState* ctx, int r, f64_t f, f64_t p) { ctx->fpr[r] = f; ctx->ps1[r] = fs(p); }

/** 8038DFBC: do the boxes [r3, r4] and [r5, r6] overlap? (x, y, z each: r4 >= r5 and r3 <= r6; the last
 * test is "not r3.z > r6.z", so a NaN there counts as overlapping) */
void port_Nj_Coll_BoxesOverlap(CPUState* ctx) {
    const u32 box_a_min = ctx->gpr[3], box_a_max = ctx->gpr[4], box_b_min = ctx->gpr[5], box_b_max = ctx->gpr[6];
    u32 result = 0;
    /* x, y (and z for the first two tests): the boxes are apart when one ends before the other starts */
    for (u32 k = 0; k < 12; k += 4) {
        if (lfs(ctx, box_a_max + k) < lfs(ctx, box_b_min + k)) goto done;
        if (k < 8 && lfs(ctx, box_a_min + k) > lfs(ctx, box_b_max + k)) goto done;
    }
    /* last axis: only "min a > max b" counts as apart, so a NaN overlaps */
    result = !(lfs(ctx, box_a_min + 8) > lfs(ctx, box_b_max + 8));
done:
    ctx->gpr[3] = result;
}

/** 8038E054: distance (scaled by r2-0x1F68) of the 2D point r5 from the line through r3 and r4, multiplied
 * by |r3 - r4|. A near-vertical line (|dx| < r2-0x1F88) uses the line x = r3.x. Returns f1. */
void port_Nj_Coll_PointLineMeasure2D(CPUState* ctx) {
    const u32 line_p = ctx->gpr[3], line_q = ctx->gpr[4], point = ctx->gpr[5];
    f64_t a, b, c;                                   /* f5, f2, f3: the line a*x + b*y + c = 0 */
    /* line through p and q as a*x + b*y + c = 0 (x = const when nearly vertical) */
    f64_t px = lfs(ctx, line_p), qx = lfs(ctx, line_q);
    if (fs(fabs_(fs(px - qx))) < K(CP_NEAR_VERTICAL_EPS)) {
        a = K(CP_VERTICAL_LINE_A); b = K(CP_ZERO); c = fneg(px);
    } else {
        const f64_t qy = lfs(ctx, line_q + NJV_Y), py = lfs(ctx, line_p + NJV_Y);
        a = fs(qy - py);
        b = fneg(fs(qx - px));
        c = fs(fs(fneg(px) * a) - fs(py * b));
    }
    /* distance of the point from the line, before scaling: |a*x + b*y + c| / sqrt(a^2 + b^2) */
    f64_t num = fs(fabs_(fs(c + fs(fs(a * lfs(ctx, point)) + fs(b * lfs(ctx, point + NJV_Y))))));
    f64_t len = fs(fs(a * a) + fs(b * b));
    f64_t k0 = K(CP_ZERO);
    if (len > k0) len = nsqrt(ctx, len, k0);
    num = fs(num / len);
    /* segment length |p - q| */
    f64_t d = fs(fs(fs(lfs(ctx, line_p) - lfs(ctx, line_q)) * fs(lfs(ctx, line_p) - lfs(ctx, line_q))) +
                 fs(fs(lfs(ctx, line_p + NJV_Y) - lfs(ctx, line_q + NJV_Y)) * fs(lfs(ctx, line_p + NJV_Y) - lfs(ctx, line_q + NJV_Y))));
    k0 = K(CP_ZERO);
    f64_t dist = d > k0 ? nsqrt(ctx, d, k0) : d;
    /* f1 = 0.5 * distance * segment length (twice the triangle area) */
    ctx->fpr[1] = ctx->ps1[1] = fs(K(CP_MEASURE_SCALE) * fs(num * dist));
}

static f64_t edge(CPUState* ctx, u32 s, u32 p, u32 q) { guest_call(ctx, 0x8038E054u, s, p, q); return ctx->fpr[1]; }

/** 8038E1E4: do the 2D quads r3 and r4 (four points each, 8 bytes apart) overlap? The larger quad (by
 * the summed point-to-edge measure of two of its points) is the reference; any corner of the other whose
 * summed measure against the reference's four edges is below r2-0x1F64 times that size is inside. */
void port_Nj_Coll_Quads2DOverlap(CPUState* ctx) {
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const f64_t saved_f30 = ctx->fpr[30], saved_ps1_30 = ctx->ps1[30], saved_f31 = ctx->fpr[31], saved_ps1_31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    mem_write32(ctx, sp + STK_Q2D_SAVED_R29, saved_r29); mem_write32(ctx, sp + STK_Q2D_SAVED_R30, saved_r30); mem_write32(ctx, sp + STK_Q2D_SAVED_R31, saved_r31);
    /* sizes of both quads: edge measure of two of their points, summed */
    u32 a = ctx->gpr[3], b = ctx->gpr[4];
    ctx->gpr[30] = a; ctx->gpr[29] = b;
    f64_t s = edge(ctx, a, a + NJQUAD2D_P2, a + NJQUAD2D_P3);
    ctx->fpr[31] = s;
    const f64_t size_a = fs(edge(ctx, a, a + NJQUAD2D_P1, a + NJQUAD2D_P2) + s);
    ctx->fpr[30] = size_a;
    s = edge(ctx, b, b + NJQUAD2D_P2, b + NJQUAD2D_P3);
    ctx->fpr[31] = s;
    const f64_t size_b = fs(edge(ctx, b, b + NJQUAD2D_P1, b + NJQUAD2D_P2) + s);
    /* the larger quad is the reference; the inside limit is its size plus slack */
    u32 ref = a, other = b;
    f64_t size = size_a;
    if (size_a < size_b) { ref = b; other = a; size = size_b; }
    ctx->gpr[30] = ref;
    ctx->gpr[29] = 0;
    const f64_t limit = fs(K(CP_QUAD_INSIDE_SCALE) * size);
    ctx->fpr[30] = limit;
    /* a corner of the other quad is inside when its summed edge measures against the four reference edges are below the limit */
    u32 result = 0;
    for (u32 i = 0; i < 4; i++) {
        const u32 corner = other + i * 8;
        ctx->gpr[31] = corner;
        f64_t sum = edge(ctx, corner, ref + NJQUAD2D_P1, ref + NJQUAD2D_P2);
        ctx->fpr[31] = sum;
        sum = fs(edge(ctx, corner, ref, ref + NJQUAD2D_P1) + sum);
        ctx->fpr[31] = sum;
        sum = fs(edge(ctx, corner, ref + NJQUAD2D_P2, ref + NJQUAD2D_P3) + sum);
        ctx->fpr[31] = sum;
        sum = fs(edge(ctx, corner, ref + NJQUAD2D_P3, ref) + sum);
        if (sum < limit) { result = 1; break; }
        ctx->gpr[29] = i + 1;
    }
    /* epilogue: put the callee-saved registers back */
    restore_ps1(ctx, 31, saved_f31, saved_ps1_31);
    restore_ps1(ctx, 30, saved_f30, saved_ps1_30);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x40);
}

/** 80390078: do the spheres r3 and r4 ({x, y, z, radius}) touch? (squared distance <= squared radius sum) */
void port_Nj_Coll_SpheresTouch(CPUState* ctx) {
    const u32 sphere_a = ctx->gpr[3], sphere_b = ctx->gpr[4];
    /* squared center distance against squared radius sum */
    const f64_t dx = fs(lfs(ctx, sphere_b) - lfs(ctx, sphere_a)), dy = fs(lfs(ctx, sphere_b + NJV_Y) - lfs(ctx, sphere_a + NJV_Y)),
                dz = fs(lfs(ctx, sphere_b + NJV_Z) - lfs(ctx, sphere_a + NJV_Z)), radii = fs(lfs(ctx, sphere_a + NJSPHERE_RADIUS) + lfs(ctx, sphere_b + NJSPHERE_RADIUS));
    const f64_t dist2 = fs(fs(dz * dz) + fs(fs(dx * dx) + fs(dy * dy))), radii2 = fs(radii * radii);
    ctx->gpr[3] = dist2 < radii2 || dist2 == radii2;
}

/** 80390BA0: the bounding box (min r4, max r5) of the eight points at r3. */
void port_Nj_Coll_PointsBounds(CPUState* ctx) {
    u32 point = ctx->gpr[3];
    const u32 out_min = ctx->gpr[4], out_max = ctx->gpr[5];
    /* start both bounds from the first point */
    for (u32 k = 0; k < 12; k += 4) stfs(ctx, out_min + k, lfs(ctx, point + k));
    for (u32 k = 0; k < 12; k += 4) stfs(ctx, out_max + k, lfs(ctx, point + k));
    /* widen the bounds by the other seven points */
    for (int index = 0; index < 7; index++) {
        point += 12;
        for (u32 k = 0; k < 12; k += 4) { const f64_t value = lfs(ctx, point + k); if (value < lfs(ctx, out_min + k)) stfs(ctx, out_min + k, value); }
        for (u32 k = 0; k < 12; k += 4) { const f64_t value = lfs(ctx, point + k); if (value > lfs(ctx, out_max + k)) stfs(ctx, out_max + k, value); }
    }
    ctx->gpr[3] = point + 12;
    ctx->ctr = 0;
}

/** 80390C60: the box (min r4, max r5) around the sphere r3 ({x, y, z, radius}). */
void port_Nj_Coll_SphereBounds(CPUState* ctx) {
    const u32 sphere = ctx->gpr[3], out_min = ctx->gpr[4], out_max = ctx->gpr[5];
    /* center - radius */
    for (u32 k = 0; k < 12; k += 4) stfs(ctx, out_min + k, fs(lfs(ctx, sphere + k) - lfs(ctx, sphere + NJSPHERE_RADIUS)));
    /* center + radius */
    for (u32 k = 0; k < 12; k += 4) stfs(ctx, out_max + k, fs(lfs(ctx, sphere + k) + lfs(ctx, sphere + NJSPHERE_RADIUS)));
}

/** 80390CC4: are the directions at r3+0xC and r4+0xC far from perpendicular? cos² of their angle
 * (dot² / (|a|² |b|²)) compared with r2-0x1EC8; returns 1 when greater. */
void port_Nj_Coll_DirectionsNotPerpendicular(CPUState* ctx) {
    const u32 a = ctx->gpr[3] + NJLINE_DIR_X, b = ctx->gpr[4] + NJLINE_DIR_X;
    const f64_t ax = lfs(ctx, a), ay = lfs(ctx, a + NJV_Y), az = lfs(ctx, a + NJV_Z);
    const f64_t bx = lfs(ctx, b), by = lfs(ctx, b + NJV_Y), bz = lfs(ctx, b + NJV_Z);
    /* cos^2 = dot^2 / (|a|^2 |b|^2) */
    const f64_t dot = fs(fs(az * bz) + fs(fs(ax * bx) + fs(ay * by)));
    const f64_t dot2 = fs(dot * dot);
    const f64_t len_a2 = fs(fs(az * az) + fs(fs(ax * ax) + fs(ay * ay)));
    const f64_t len_b2 = fs(fs(bz * bz) + fs(fs(bx * bx) + fs(by * by)));
    const f64_t cos2 = fs(fabs_(fs(dot2 / fs(len_a2 * len_b2))));
    ctx->gpr[3] = cos2 > K(CP_NOT_PERPENDICULAR_COS2);
}

static f64_t len3(CPUState* ctx, u32 v) {
    const f64_t x = lfs(ctx, v), y = lfs(ctx, v + 4), z = lfs(ctx, v + 8);
    return fs(fs(z * z) + fs(fs(x * x) + fs(y * y)));
}

/** 8039076C: distance of the point r3 from the plane r4 ({point, normal}), divided by |normal| (times
 * r2-0x1ED8); the foot point goes to r5 when it isn't null. Returns f1. */
void port_Nj_Coll_PointPlaneDistance(CPUState* ctx) {
    const u32 point = ctx->gpr[3], plane = ctx->gpr[4], out_foot = ctx->gpr[5];
    const f64_t ny = lfs(ctx, plane + NJPLANE_NORMAL_Y), nx = lfs(ctx, plane + NJPLANE_NORMAL_X), nz = lfs(ctx, plane + NJPLANE_NORMAL_Z);
    /* signed distance times |normal|: n . (point - plane point) */
    f64_t d = fneg(fs(fs(nz * lfs(ctx, plane + NJV_Z)) + fs(fs(nx * lfs(ctx, plane)) + fs(ny * lfs(ctx, plane + NJV_Y)))));
    const f64_t px = lfs(ctx, point);
    d = fs(d + fs(fs(nz * lfs(ctx, point + NJV_Z)) + fs(fs(nx * px) + fs(ny * lfs(ctx, point + NJV_Y)))));
    const f64_t normal_len2 = fs(fs(nz * nz) + fs(fs(nx * nx) + fs(ny * ny)));
    /* the foot of the perpendicular on the plane */
    if (out_foot) {
        const f64_t foot_t = fs(fneg(d) / normal_len2);
        stfs(ctx, out_foot, fs(px + fs(nx * foot_t)));
        stfs(ctx, out_foot + NJV_Y, fs(lfs(ctx, point + NJV_Y) + fs(lfs(ctx, plane + NJPLANE_NORMAL_Y) * foot_t)));
        stfs(ctx, out_foot + NJV_Z, fs(lfs(ctx, point + NJV_Z) + fs(lfs(ctx, plane + NJPLANE_NORMAL_Z) * foot_t)));
    }
    /* result = |d| * (1.0 / |normal|) */
    const f64_t dist = fs(fabs_(d)), sqrt_min = K(CP_PLANE_SQRT_MIN);
    const f64_t len = normal_len2 > sqrt_min ? nsqrt_at(ctx, normal_len2, sqrt_min, CP_NEWTON_PLANE) : normal_len2;
    ctx->fpr[1] = ctx->ps1[1] = fs(dist * fs(K(CP_PLANE_DIST_SCALE) / len));
}

/** 80390D40: are the directions at r3+0xC and r4+0xC nearly parallel? |cos| of their angle compared with
 * r2-0x1EA8; returns 1 when greater. */
void port_Nj_Coll_DirectionsParallel(CPUState* ctx) {
    const u32 a = ctx->gpr[3] + NJLINE_DIR_X, b = ctx->gpr[4] + NJLINE_DIR_X;
    const f64_t sqrt_min = K(CP_DIRLEN_SQRT_MIN);
    /* lengths of both directions */
    f64_t len_a = len3(ctx, a);
    if (len_a > sqrt_min) len_a = nsqrt_at(ctx, len_a, sqrt_min, CP_NEWTON_PARALLEL);
    f64_t len_b = len3(ctx, b);
    if (len_b > K(CP_DIRLEN_SQRT_MIN)) len_b = nsqrt_at(ctx, len_b, K(CP_DIRLEN_SQRT_MIN), CP_NEWTON_PARALLEL);
    /* |cos| = |a . b| / (|a| |b|) */
    const f64_t dot = fs(fs(lfs(ctx, a + NJV_Z) * lfs(ctx, b + NJV_Z)) + fs(fs(lfs(ctx, a) * lfs(ctx, b)) + fs(lfs(ctx, a + NJV_Y) * lfs(ctx, b + NJV_Y))));
    const f64_t cos_abs = fs(fabs_(fs(dot / fs(len_a * len_b))));
    ctx->gpr[3] = cos_abs > K(CP_PARALLEL_COS);
}

/** 80390510: distance of the point r3 from the line r4 ({point, direction}); the nearest line point goes to
 * r5 when it isn't null. Below r2-0x1F20 squared the result is r2-0x1F1C. Returns f1. */
void port_Nj_Coll_PointLineDistance(CPUState* ctx) {
    const u32 point = ctx->gpr[3], line = ctx->gpr[4], out_near = ctx->gpr[5];
    const f64_t dir_y = lfs(ctx, line + NJLINE_DIR_Y), dir_x = lfs(ctx, line + NJLINE_DIR_X), dir_z = lfs(ctx, line + NJLINE_DIR_Z);
    const f64_t point_z = lfs(ctx, point + NJV_Z), line_z = lfs(ctx, line + NJV_Z), point_x = lfs(ctx, point), line_x = lfs(ctx, line), point_y = lfs(ctx, point + NJV_Y), line_y = lfs(ctx, line + NJV_Y);
    /* position along the line of the nearest point: dir . (point - line point) / |dir|^2 */
    const f64_t dot_to_point = fs(fs(dir_z * fs(point_z - line_z)) + fs(fs(dir_x * fs(point_x - line_x)) + fs(dir_y * fs(point_y - line_y))));
    const f64_t dir_len2 = fs(fs(dir_z * dir_z) + fs(fs(dir_x * dir_x) + fs(dir_y * dir_y)));
    const f64_t along = fs(dot_to_point / dir_len2);
    /* squared distance to the nearest point (written to out_near when asked for) */
    f64_t dist2;
    if (out_near) {
        stfs(ctx, out_near, fs(line_x + fs(dir_x * along)));
        stfs(ctx, out_near + NJV_Y, fs(lfs(ctx, line + NJV_Y) + fs(lfs(ctx, line + NJLINE_DIR_Y) * along)));
        stfs(ctx, out_near + NJV_Z, fs(lfs(ctx, line + NJV_Z) + fs(lfs(ctx, line + NJLINE_DIR_Z) * along)));
        const f64_t dz = fs(lfs(ctx, point + NJV_Z) - lfs(ctx, out_near + NJV_Z)), dx = fs(lfs(ctx, point) - lfs(ctx, out_near)), dy = fs(lfs(ctx, point + NJV_Y) - lfs(ctx, out_near + NJV_Y));
        dist2 = fs(fs(dz * dz) + fs(fs(dx * dx) + fs(dy * dy)));
    } else {
        const f64_t dz = fs(point_z - fs(line_z + fs(dir_z * along))), dx = fs(point_x - fs(line_x + fs(dir_x * along))), dy = fs(point_y - fs(line_y + fs(dir_y * along)));
        dist2 = fs(fs(dz * dz) + fs(fs(dx * dx) + fs(dy * dy)));
    }
    /* tiny: fixed value; otherwise the square root */
    f64_t result;
    if (dist2 < K(CP_LINE_DIST_MIN)) result = K(CP_LINE_DIST_TINY);
    else if (dist2 > K(CP_LINE_DIST_TINY)) result = nsqrt_at(ctx, dist2, K(CP_LINE_DIST_TINY), CP_NEWTON_LINE);
    else result = dist2;
    ctx->fpr[1] = ctx->ps1[1] = result;
}

static u32 save_gprs(CPUState* ctx, u32 size, u32 first, u32 offset, u32* old) {
    for (u32 r = first; r < 32; r++) old[r - first] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, size);
    for (u32 r = first; r < 32; r++) mem_write32(ctx, sp + offset + (r - first) * 4, old[r - first]);
    return sp;
}
static void restore_gprs(CPUState* ctx, u32 first, const u32* old) { for (u32 r = first; r < 32; r++) ctx->gpr[r] = old[r - first]; }

/** 8038F4DC: which of the three axis projections of the quads r3 and r4 (four 3D points each, 12 bytes
 * apart) overlap (8038E1E4)? Bit 4 x/y, bit 2 x/z, bit 1 y/z. */
void port_Nj_Coll_QuadProjectionsOverlap(CPUState* ctx) {
    u32 saved_gprs[3];
    const u32 quad_a = ctx->gpr[3], quad_b = ctx->gpr[4];
    const u32 sp = save_gprs(ctx, 0x60, 29, 0x54, saved_gprs);
    static const u32 axes[3][2] = {{0, 4}, {0, 8}, {4, 8}};
    /* project both quads on each axis pair into 2D (x,y / x,z / y,z) and test them with 8038E1E4 */
    u32 overlap_bits = 0;
    for (int axis_pair = 0; axis_pair < 3; axis_pair++) {
        for (u32 i = 0; i < 4; i++) {
            stfs(ctx, sp + STK_QP_A_U + i * 8, lfs(ctx, quad_a + i * 12 + axes[axis_pair][0]));
            stfs(ctx, sp + STK_QP_A_V + i * 8, lfs(ctx, quad_a + i * 12 + axes[axis_pair][1]));
            stfs(ctx, sp + STK_QP_B_U + i * 8, lfs(ctx, quad_b + i * 12 + axes[axis_pair][0]));
            stfs(ctx, sp + STK_QP_B_V + i * 8, lfs(ctx, quad_b + i * 12 + axes[axis_pair][1]));
        }
        if (guest_call(ctx, 0x8038E1E4u, sp + STK_QP_A_U, sp + STK_QP_B_U)) overlap_bits |= 4u >> axis_pair;
    }
    restore_gprs(ctx, 29, saved_gprs);
    ctx->gpr[3] = overlap_bits;
    port_frame_leave(ctx, 0x60);
}

/** 8038F6E8: do the boxes r3 and r4 (eight 3D corners each) intersect? First their bounding boxes
 * (80390BA0, 8038DFBC); then each pair of faces (the corner index table at 804319A8, six faces of four)
 * is tested with 8038E330, and the projection overlaps of 8038F4DC are collected: all three seen means
 * an intersection. */
void port_Nj_Coll_BoxBoxIntersect(CPUState* ctx) {
    u32 saved_gprs[8];
    const u32 box_a = ctx->gpr[3], box_b = ctx->gpr[4];
    const u32 sp = save_gprs(ctx, 0x120, 24, 0x100, saved_gprs);
    u32 result = 0, seen = 0;
    /* bounding boxes of both corner sets; reject when they do not overlap */
    guest_call(ctx, 0x80390BA0u, box_a, sp + STK_BB_A_MIN, sp + STK_BB_A_MAX);
    guest_call(ctx, 0x80390BA0u, box_b, sp + STK_BB_B_MIN, sp + STK_BB_B_MAX);
    if (guest_call(ctx, 0x8038DFBCu, sp + STK_BB_A_MIN, sp + STK_BB_A_MAX, sp + STK_BB_B_MIN, sp + STK_BB_B_MAX)) {
        /* copy the face corner-index table (six faces of four indices) */
        for (u32 i = 0; i < 0x60; i += 4) mem_write32(ctx, sp + STK_BB_FACE_TABLE + i, mem_read32(ctx, G_NJ_COLL_BOX_FACE_TABLE + i));
        /* every face of A against every face of B */
        for (u32 face_a = 0; face_a < 6 && !result; face_a++) {
            const u32 indices_a = sp + STK_BB_FACE_TABLE + face_a * 0x10;
            for (u32 i = 0; i < 4; i++) {
                const u32 at = box_a + mem_read32(ctx, indices_a + i * 4) * 12;
                for (u32 k = 0; k < 12; k += 4) stfs(ctx, sp + STK_BB_FACE_A + i * 12 + k, lfs(ctx, at + k));
            }
            for (u32 face_b = 0; face_b < 6; face_b++) {
                const u32 indices_b = sp + STK_BB_FACE_TABLE + face_b * 0x10;
                for (u32 i = 0; i < 4; i++) {
                    const u32 at = box_b + mem_read32(ctx, indices_b + i * 4) * 12;
                    for (u32 k = 0; k < 12; k += 4) stfs(ctx, sp + STK_BB_FACE_B + i * 12 + k, lfs(ctx, at + k));
                }
                if (guest_call(ctx, 0x8038E330u, sp + STK_BB_FACE_A, sp + STK_BB_FACE_B)) { result = 1; break; }
                seen |= guest_call(ctx, 0x8038F4DCu, sp + STK_BB_FACE_A, sp + STK_BB_FACE_B);
                if (seen == 7) { result = 1; break; }
            }
        }
    }
    restore_gprs(ctx, 24, saved_gprs);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x120);
}

/** 803908A4: the line where the planes r3 and r4 ({point, normal}) meet, into r5 ({point, direction})
 * when r5 isn't null. Parallel planes (80390D40): r5 gets zeros and the result is the distance between
 * them (8039076C); otherwise the result is r2-0x1ED0. The point solves the three plane equations (the
 * two planes and the plane through the origin normal to the direction) by Cramer's rule. Returns f1.
 * Locals are named after the PPC registers, the expression order is the instruction order. */
void port_Nj_Coll_PlanePlaneLine(CPUState* ctx) {
    u32 saved_gprs[3];
    f64_t saved_fpr[7], saved_ps1[7];
    for (int r = 25; r < 32; r++) { saved_fpr[r - 25] = ctx->fpr[r]; saved_ps1[r - 25] = ctx->ps1[r]; }
    const u32 plane_a = ctx->gpr[3], plane_b = ctx->gpr[4], out_line = ctx->gpr[5];
    const u32 sp = save_gprs(ctx, 0xA0, 29, 0x24, saved_gprs);
    /* parallel planes: zero line, result = distance between them */
    f64_t f1;
    if (guest_call(ctx, 0x80390D40u, plane_a, plane_b, out_line)) {
        for (u32 k = 0; k < 12; k += 4) stfs(ctx, sp + STK_PP_POINT + k, lfs(ctx, plane_a + k));
        if (out_line) { const f64_t z = K(CP_ZERO_PLANES); for (u32 k = 0; k < 0x18; k += 4) stfs(ctx, out_line + k, z); }
        guest_call(ctx, 0x8039076Cu, sp + STK_PP_POINT, plane_b, 0);
        f1 = ctx->fpr[1];
    } else {
        /* direction = cross product of the two normals */
        if (out_line) {
            f64_t a = fs(lfs(ctx, plane_a + NJPLANE_NORMAL_Y) * lfs(ctx, plane_b + NJPLANE_NORMAL_Z)), b = fs(lfs(ctx, plane_b + NJPLANE_NORMAL_Y) * lfs(ctx, plane_a + NJPLANE_NORMAL_Z));
            stfs(ctx, out_line + NJLINE_DIR_X, fs(a - b));
            a = fs(lfs(ctx, plane_a + NJPLANE_NORMAL_Z) * lfs(ctx, plane_b + NJPLANE_NORMAL_X)); b = fs(lfs(ctx, plane_b + NJPLANE_NORMAL_Z) * lfs(ctx, plane_a + NJPLANE_NORMAL_X));
            stfs(ctx, out_line + NJLINE_DIR_Y, fs(a - b));
            a = fs(lfs(ctx, plane_a + NJPLANE_NORMAL_X) * lfs(ctx, plane_b + NJPLANE_NORMAL_Y)); b = fs(lfs(ctx, plane_b + NJPLANE_NORMAL_X) * lfs(ctx, plane_a + NJPLANE_NORMAL_Y));
            stfs(ctx, out_line + NJLINE_DIR_Z, fs(a - b));
            /* the point: Cramer's rule on the two plane equations plus the plane through the origin normal to the direction */
            f64_t F0, F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, F13, F25, F26, F27, F28, F29, F30, F31;
            F7 = lfs(ctx, plane_a + NJPLANE_NORMAL_Z); F0 = lfs(ctx, plane_a + NJV_Z); F3 = fs(F7 * F0);
            F4 = lfs(ctx, plane_a + NJPLANE_NORMAL_X); F0 = lfs(ctx, plane_a); F2 = fs(F4 * F0);
            F1 = lfs(ctx, plane_a + NJPLANE_NORMAL_Y); F0 = lfs(ctx, plane_a + NJV_Y); F0 = fs(F1 * F0);
            F0 = fs(F2 + F0); F30 = fs(F3 + F0);
            F0 = lfs(ctx, plane_b + NJPLANE_NORMAL_Z); F11 = lfs(ctx, plane_b + NJV_Z); F6 = fs(F0 * F11);
            F8 = lfs(ctx, plane_b + NJPLANE_NORMAL_X); F10 = lfs(ctx, plane_b); F5 = fs(F8 * F10);
            F3 = lfs(ctx, plane_b + NJPLANE_NORMAL_Y); F9 = lfs(ctx, plane_b + NJV_Y); F2 = fs(F3 * F9);
            F2 = fs(F5 + F2); F29 = fs(F6 + F2);
            F5 = lfs(ctx, out_line + NJLINE_DIR_Z); F11 = fs(F5 * F11);
            F2 = lfs(ctx, out_line + NJLINE_DIR_X); F10 = fs(F2 * F10);
            F6 = lfs(ctx, out_line + NJLINE_DIR_Y); F9 = fs(F6 * F9);
            F9 = fs(F10 + F9); F28 = fs(F11 + F9);
            F27 = K(CP_CRAMER_ONE);
            F13 = fs(F7 * F6); F25 = fs(F8 * F13); F9 = fs(F4 * F3); F11 = fs(F5 * F9);
            F12 = fs(F1 * F0); F10 = fs(F2 * F12); F10 = fs(F11 + F10); F11 = fs(F25 + F10);
            F31 = fs(F7 * F3); F10 = fs(F2 * F31); F25 = fs(F11 - F10);
            F10 = fs(F1 * F8); F11 = fs(F5 * F10); F26 = fs(F25 - F11);
            F11 = fs(F4 * F6); F25 = fs(F0 * F11); F25 = fs(F26 - F25);
            F27 = fs(F27 / F25);
            F6 = fs(F30 * F6); F25 = fs(F8 * F6); F26 = fs(F28 * F9);
            F1 = fs(F1 * F29); F9 = fs(F2 * F1); F9 = fs(F26 + F9); F9 = fs(F25 + F9);
            F25 = fs(F30 * F3); F3 = fs(F2 * F25); F9 = fs(F9 - F3);
            F3 = fs(F28 * F10); F9 = fs(F9 - F3);
            F3 = fs(F29 * F11); F3 = fs(F9 - F3);
            F11 = fs(F29 * F13); F10 = fs(F5 * F25); F9 = fs(F28 * F12); F9 = fs(F10 + F9); F10 = fs(F11 + F9);
            F9 = fs(F28 * F31); F9 = fs(F10 - F9);
            F1 = fs(F5 * F1); F9 = fs(F9 - F1);
            F1 = fs(F0 * F6); F1 = fs(F9 - F1);
            F1 = fs(F1 * F27); stfs(ctx, out_line, F1);
            F1 = fs(F7 * F28); F9 = fs(F8 * F1); F1 = fs(F4 * F29); F6 = fs(F5 * F1);
            F1 = fs(F30 * F0); F1 = fs(F2 * F1); F1 = fs(F6 + F1); F6 = fs(F9 + F1);
            F1 = fs(F7 * F29); F1 = fs(F2 * F1); F2 = fs(F6 - F1);
            F1 = fs(F30 * F8); F1 = fs(F5 * F1); F2 = fs(F2 - F1);
            F1 = fs(F4 * F28); F0 = fs(F0 * F1); F0 = fs(F2 - F0);
            F0 = fs(F0 * F27); stfs(ctx, out_line + NJV_Y, F0);
            F0 = fs(F3 * F27); stfs(ctx, out_line + NJV_Z, F0);
        }
        f1 = K(CP_ZERO_PLANES);
    }
    for (int r = 25; r < 32; r++) restore_ps1(ctx, r, saved_fpr[r - 25], saved_ps1[r - 25]);
    restore_gprs(ctx, 29, saved_gprs);
    ctx->fpr[1] = f1;
    port_frame_leave(ctx, 0xA0);
}

/* n = a x b (each component rounded as the instructions do), stored at `to`, then scaled to length
 * r2-0x1F28 (803900D4's two plane normals) */
static void unit_normal(CPUState* ctx, u32 to, f64_t len2) {
    if (len2 > K(CP_NORMAL_SQRT_MIN)) len2 = nsqrt_at(ctx, len2, K(CP_NORMAL_SQRT_MIN), CP_NEWTON_NORMAL);
    const f64_t s = fs(K(CP_NORMAL_LENGTH) / len2);
    for (u32 k = 0; k < 12; k += 4) stfs(ctx, to + k, fs(lfs(ctx, to + k) * s));
}

/** 803900D4: the nearest points of the lines r3 and r4 ({point, direction}), into r5 / r6 when both
 * aren't null; returns their distance (f1). Parallel lines (80390CC4): r3's point and its distance from
 * r4 (80390510). Otherwise: the plane through line 1 containing the common normal and the plane through
 * line 2 normal to it meet (803908A4) in a line crossing line 1 at the nearest point. */
void port_Nj_Coll_LineLineNearest(CPUState* ctx) {
    u32 saved_gprs[4];
    const f64_t saved_f31 = ctx->fpr[31], saved_ps1_31 = ctx->ps1[31];
    const u32 line1 = ctx->gpr[3], line2 = ctx->gpr[4], out1 = ctx->gpr[5], out2 = ctx->gpr[6];
    const u32 sp = save_gprs(ctx, 0xA0, 28, 0x80, saved_gprs);
    f64_t result;
    if (guest_call(ctx, 0x80390CC4u, line1, line2, out1, out2)) {
        /* parallel: line 1's own point, and its distance from line 2 */
        if (out1) for (u32 k = 0; k < 12; k += 4) stfs(ctx, out1 + k, lfs(ctx, line1 + k));
        for (u32 k = 0; k < 12; k += 4) stfs(ctx, sp + STK_LL_PARALLEL_POINT + k, lfs(ctx, line1 + k));
        guest_call(ctx, 0x80390510u, sp + STK_LL_PARALLEL_POINT, line2, out2);
        result = ctx->fpr[1];
    } else {
        /* normal1 = unit(dir1 x dir2), the common normal of both lines */
        f64_t F0, F1, F2, F3, F4, F5, F6, F7, F8;
        for (u32 k = 0; k < 12; k += 4) stfs(ctx, sp + STK_LL_PLANE1_POINT + k, lfs(ctx, line1 + k));
        F7 = lfs(ctx, line1 + NJLINE_DIR_Y); F3 = lfs(ctx, line2 + NJLINE_DIR_Z); F2 = fs(F7 * F3);
        F1 = lfs(ctx, line1 + NJLINE_DIR_Z); F6 = lfs(ctx, line2 + NJLINE_DIR_Y); F0 = fs(F1 * F6); F5 = fs(F2 - F0); stfs(ctx, sp + STK_LL_NORMAL1_X, F5);
        F4 = lfs(ctx, line2 + NJLINE_DIR_X); F2 = fs(F1 * F4); F1 = lfs(ctx, line1 + NJLINE_DIR_X); F0 = fs(F1 * F3); F3 = fs(F2 - F0); stfs(ctx, sp + STK_LL_NORMAL1_Y, F3);
        F1 = fs(F1 * F6); F0 = fs(F7 * F4); F0 = fs(F1 - F0); stfs(ctx, sp + STK_LL_NORMAL1_Z, F0);
        unit_normal(ctx, sp + STK_LL_NORMAL1_X, fs(fs(F0 * F0) + fs(fs(F5 * F5) + fs(F3 * F3))));
        /* normal2 = unit(normal1 x dir2): normal of the plane through line 2 containing the common normal */
        F8 = lfs(ctx, sp + STK_LL_NORMAL1_X); F7 = lfs(ctx, sp + STK_LL_NORMAL1_Y); F6 = lfs(ctx, sp + STK_LL_NORMAL1_Z);
        for (u32 k = 0; k < 12; k += 4) stfs(ctx, sp + STK_LL_PLANE2_POINT + k, lfs(ctx, line2 + k));
        F3 = lfs(ctx, line2 + NJLINE_DIR_Z); F1 = fs(F7 * F3); F5 = lfs(ctx, line2 + NJLINE_DIR_Y); F0 = fs(F6 * F5); F4 = fs(F1 - F0); stfs(ctx, sp + STK_LL_NORMAL2_X, F4);
        F2 = lfs(ctx, line2 + NJLINE_DIR_X); F1 = fs(F6 * F2); F0 = fs(F8 * F3); F3 = fs(F1 - F0); stfs(ctx, sp + STK_LL_NORMAL2_Y, F3);
        F1 = fs(F8 * F5); F0 = fs(F7 * F2); F0 = fs(F1 - F0); stfs(ctx, sp + STK_LL_NORMAL2_Z, F0);
        unit_normal(ctx, sp + STK_LL_NORMAL2_X, fs(fs(F0 * F0) + fs(fs(F4 * F4) + fs(F3 * F3))));
        /* the two planes meet in a line (the "meet" line) */
        guest_call(ctx, 0x803908A4u, sp + STK_LL_PLANE1_POINT, sp + STK_LL_PLANE2_POINT, sp + STK_LL_MEET_POINT_X);
        /* where line 1 crosses that line: solve in the coordinate pair with the best-conditioned determinant */
        F7 = lfs(ctx, line1 + NJLINE_DIR_X); F6 = fneg(lfs(ctx, sp + STK_LL_MEET_DIR_Y)); F2 = fs(F7 * F6);
        F1 = lfs(ctx, line1 + NJLINE_DIR_Y); F5 = fneg(lfs(ctx, sp + STK_LL_MEET_DIR_X)); F0 = fs(F1 * F5); F3 = fs(F2 - F0);
        F4 = K(CP_DET_EPS);
        if (fs(fabs_(F3)) > F4) {
            F0 = fs(lfs(ctx, sp + STK_LL_MEET_POINT_X) - lfs(ctx, line1)); F2 = fs(F6 * F0);
            F0 = fs(lfs(ctx, sp + STK_LL_MEET_POINT_Y) - lfs(ctx, line1 + NJV_Y)); F0 = fs(F5 * F0); F0 = fs(F2 - F0); F2 = fs(F0 / F3);
        } else {
            F3 = fneg(lfs(ctx, sp + STK_LL_MEET_DIR_Z)); F1 = fs(F1 * F3); F2 = lfs(ctx, line1 + NJLINE_DIR_Z); F0 = fs(F2 * F6); F8 = fs(F1 - F0);
            if (fs(fabs_(F8)) > F4) {
                F0 = fs(lfs(ctx, sp + STK_LL_MEET_POINT_Y) - lfs(ctx, line1 + NJV_Y)); F2 = fs(F3 * F0);
                F0 = fs(lfs(ctx, sp + STK_LL_MEET_POINT_Z) - lfs(ctx, line1 + NJV_Z)); F0 = fs(F6 * F0); F0 = fs(F2 - F0); F2 = fs(F0 / F8);
            } else {
                F1 = fs(F7 * F3); F0 = fs(F2 * F5); F4 = fs(F1 - F0);
                F0 = fs(lfs(ctx, sp + STK_LL_MEET_POINT_X) - lfs(ctx, line1)); F2 = fs(F3 * F0);
                F0 = fs(lfs(ctx, sp + STK_LL_MEET_POINT_Z) - lfs(ctx, line1 + NJV_Z)); F0 = fs(F5 * F0); F0 = fs(F2 - F0); F2 = fs(F0 / F4);
            }
        }
        /* nearest point on line 1, then the nearest point on line 2 to it, and their distance */
        for (u32 k = 0; k < 12; k += 4) stfs(ctx, sp + STK_LL_NEAR1 + k, fs(lfs(ctx, line1 + k) + fs(lfs(ctx, line1 + NJLINE_DIR_X + k) * F2)));
        guest_call(ctx, 0x80390510u, sp + STK_LL_NEAR1, line2, sp + STK_LL_NEAR2);
        guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, sp + STK_LL_NEAR1, sp + STK_LL_NEAR2);
        result = ctx->fpr[1];
        if (out1 && out2) {
            guest_call(ctx, 0x8038CF18u, out1, sp + STK_LL_NEAR1, 3);
            guest_call(ctx, 0x8038CF18u, out2, sp + STK_LL_NEAR2, 3);
        }
    }
    restore_ps1(ctx, 31, saved_f31, saved_ps1_31);
    restore_gprs(ctx, 28, saved_gprs);
    ctx->fpr[1] = result;
    port_frame_leave(ctx, 0xA0);
}

/** 8038F940: does the sphere r4 ({center, radius}) touch the box r3 (eight corners)? Bounding boxes
 * first (80390BA0, 80390C60, 8038DFBC). Then for each face (corner table 80431A08) its unit outward
 * normal; the center is projected onto each face plane, and the projection must lie on the inner side of
 * all four edges (the edge's outward direction matching the neighbouring face's normal, table 80431A68,
 * within r2-0x1F44), or within the radius of the edge, for a touch. Returns 1 also when every face's
 * normal points at the center. Locals are named after the PPC registers. */
void port_Nj_Coll_SphereBoxTouch(CPUState* ctx) {
    u32 saved_gprs[7];
    f64_t saved_fpr[5], saved_ps1[5];
    for (int r = 27; r < 32; r++) { saved_fpr[r - 27] = ctx->fpr[r]; saved_ps1[r - 27] = ctx->ps1[r]; }
    const u32 box = ctx->gpr[3], sphere = ctx->gpr[4];
    const u32 sp = save_gprs(ctx, 0x1E0, 25, 0x174, saved_gprs);
    u32 result = 0;
    /* bounding boxes of the corners and of the sphere; reject when they do not overlap */
    guest_call(ctx, 0x80390BA0u, box, sp + STK_SB_BOX_MIN, sp + STK_SB_BOX_MAX);
    guest_call(ctx, 0x80390C60u, sphere, sp + STK_SB_SPHERE_MIN, sp + STK_SB_SPHERE_MAX);
    if (guest_call(ctx, 0x8038DFBCu, sp + STK_SB_BOX_MIN, sp + STK_SB_BOX_MAX, sp + STK_SB_SPHERE_MIN, sp + STK_SB_SPHERE_MAX)) {
        /* copy the face corner table and the neighbour-face table */
        for (u32 i = 0; i < 0x60; i += 4) mem_write32(ctx, sp + STK_SB_FACE_TABLE + i, mem_read32(ctx, G_NJ_COLL_SPHEREBOX_FACE_TABLE + i));
        for (u32 i = 0; i < 0x60; i += 4) mem_write32(ctx, sp + STK_SB_NEIGHBOUR_TABLE + i, mem_read32(ctx, G_NJ_COLL_SPHEREBOX_NEIGHBOUR_TABLE + i));
        const u32 faces = sp + STK_SB_FACE_TABLE, normals = sp + STK_SB_NORMALS, neighbours = sp + STK_SB_NEIGHBOUR_TABLE;
        f64_t F0, F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12, F13, F27, F28, F29, F30, F31;
        /* unit outward normal of every face (cross product of two edges, scaled to length 1) */
        F5 = K(CP_FACE_SQRT_MIN); F1 = K(CP_UNIT_LENGTH);
        for (u32 f = 0; f < 6; f++) {
            const u32 idx = faces + f * 16, n = normals + f * 12;
            const u32 r5 = box + mem_read32(ctx, idx) * 12, r6 = box + mem_read32(ctx, idx + 8) * 12, r7 = box + mem_read32(ctx, idx + 4) * 12;
            F2 = lfs(ctx, r5 + NJV_Z); F4 = lfs(ctx, r5 + NJV_Y);
            F8 = fs(lfs(ctx, r7 + NJV_Y) - F4); F7 = fs(lfs(ctx, r6 + NJV_Z) - F2); F3 = fs(F8 * F7);
            F2 = fs(lfs(ctx, r7 + NJV_Z) - F2); F6 = fs(lfs(ctx, r6 + NJV_Y) - F4); F0 = fs(F2 * F6);
            stfs(ctx, n, fneg(fs(F3 - F0)));
            F9 = lfs(ctx, r5); F4 = fs(lfs(ctx, r6) - F9); F3 = fs(F2 * F4); F2 = fs(lfs(ctx, r7) - F9); F0 = fs(F2 * F7);
            stfs(ctx, n + 4, fneg(fs(F3 - F0)));
            F2 = fs(F2 * F6); F0 = fs(F8 * F4);
            stfs(ctx, n + 8, fneg(fs(F2 - F0)));
            F3 = fs(lfs(ctx, n + 8) * lfs(ctx, n + 8)); F2 = fs(lfs(ctx, n) * lfs(ctx, n)); F0 = fs(lfs(ctx, n + 4) * lfs(ctx, n + 4));
            F0 = fs(F2 + F0); F6 = fs(F3 + F0);
            if (F6 > F5) F6 = nsqrt_at(ctx, F6, F0, CP_NEWTON_FACE);
            F2 = fs(F1 / F6);
            for (u32 k = 0; k < 12; k += 4) stfs(ctx, n + k, fs(lfs(ctx, n + k) * F2));
        }
        /* per face: project the sphere center on the face plane, then test the four edges */
        u32 edges[5];
        for (int i = 0; i < 5; i++) edges[i] = mem_read32(ctx, G_NJ_COLL_SPHEREBOX_EDGE_ORDER + i * 4);
        F2 = K(CP_FACE_SQRT_MIN); F1 = K(CP_UNIT_LENGTH); F0 = K(CP_DIRECTION_MATCH_EPS);
        u32 all = 1;
        for (u32 f = 0; f < 6; f++) {
            const u32 r10 = faces + f * 16, r9 = normals + f * 12, r8 = neighbours + f * 16;
            u32 inside = 1;
            F7 = lfs(ctx, r9 + 4); F8 = lfs(ctx, r9); F9 = lfs(ctx, r9 + 8);
            const u32 c0 = box + mem_read32(ctx, r10) * 12;
            F5 = fs(F9 * lfs(ctx, c0 + NJV_Z)); F4 = fs(F8 * lfs(ctx, c0)); F3 = fs(F7 * lfs(ctx, c0 + NJV_Y));
            F3 = fs(F4 + F3); F3 = fs(F5 + F3); F6 = fneg(F3);
            F12 = lfs(ctx, sphere + NJV_Z); F5 = fs(F12 * F9); F10 = lfs(ctx, sphere); F4 = fs(F10 * F8); F11 = lfs(ctx, sphere + NJV_Y); F3 = fs(F11 * F7);
            F3 = fs(F4 + F3); F3 = fs(F5 + F3); F3 = fs(F6 + F3); F6 = fneg(F3);
            F5 = fs(F9 * F9); F4 = fs(F8 * F8); F3 = fs(F7 * F7); F3 = fs(F4 + F3); F3 = fs(F5 + F3);
            F6 = fs(F6 / F3);
            F3 = fs(F6 * F8); F4 = fs(F10 + F3); F3 = fs(F6 * F7); F5 = fs(F11 + F3); F3 = fs(F6 * F9); F6 = fs(F12 + F3);
            F3 = fs(F6 - F12); F8 = fs(F3 * F3); F3 = fs(F4 - F10); F7 = fs(F3 * F3); F3 = fs(F5 - F11); F3 = fs(F3 * F3);
            F3 = fs(F7 + F3); F3 = fs(F8 + F3);
            if (F3 > F2) F3 = nsqrt_at(ctx, F3, F7, CP_NEWTON_FACE);
            F10 = fs(F3 * F3);
            for (u32 i = 0; i < 5; i++) mem_write32(ctx, sp + STK_SB_EDGE_ORDER + i * 4, edges[i]);
            for (u32 e = 0; e < 4; e++) {
                const u32 r25 = mem_read32(ctx, sp + STK_SB_EDGE_ORDER + e * 4) * 4;
                const u32 a = box + mem_read32(ctx, r10 + r25) * 12;
                const u32 b = box + mem_read32(ctx, r10 + mem_read32(ctx, sp + STK_SB_EDGE_NEXT + e * 4) * 4) * 12;
                F30 = lfs(ctx, a); F7 = lfs(ctx, b); F13 = fs(F30 - F7);
                F29 = lfs(ctx, a + NJV_Y); F7 = lfs(ctx, b + NJV_Y); F27 = fs(F29 - F7);
                F9 = lfs(ctx, a + NJV_Z); F7 = lfs(ctx, b + NJV_Z); F28 = fs(F9 - F7);
                F7 = fs(F6 - F9); F11 = fs(F28 * F7); F7 = fs(F4 - F30); F8 = fs(F13 * F7); F7 = fs(F5 - F29); F7 = fs(F27 * F7);
                F7 = fs(F8 + F7); F12 = fs(F11 + F7);
                F11 = fs(F28 * F28); F8 = fs(F13 * F13); F7 = fs(F27 * F27); F7 = fs(F8 + F7); F7 = fs(F11 + F7);
                F11 = fs(F12 / F7);
                F7 = fs(F13 * F11); F7 = fs(F7 + F30); F8 = fs(F27 * F11); F8 = fs(F8 + F29); F11 = fs(F28 * F11); F9 = fs(F11 + F9);
                F11 = fs(F7 - F4); F12 = fs(F8 - F5); F13 = fs(F9 - F6);
                F30 = fs(F13 * F13); F29 = fs(F11 * F11); F28 = fs(F12 * F12); F28 = fs(F29 + F28); F27 = fs(F30 + F28);
                if (F27 > F2) F27 = nsqrt_at(ctx, F27, F30, CP_NEWTON_FACE);
                F27 = fs(F1 / F27);
                F11 = fs(F11 * F27); F12 = fs(F12 * F27); F13 = fs(F13 * F27);
                const u32 r26 = mem_read32(ctx, r8 + r25) * 12;
                F31 = lfs(ctx, normals + r26);
                int matches = 0;
                if (fs(fabs_(fs(F31 - F11))) <= F0 && fs(fabs_(fs(lfs(ctx, normals + r26 + 4) - F12))) <= F0 &&
                    fs(fabs_(fs(lfs(ctx, normals + r26 + 8) - F13))) <= F0 && lfs(ctx, sphere + NJSPHERE_RADIUS) >= F3)
                    matches = 1;
                if (matches) { inside &= 1; continue; }
                F12 = lfs(ctx, sphere + NJSPHERE_RADIUS);
                if (F3 <= F12) {
                    F9 = fs(F6 - F9); F11 = fs(F9 * F9); F7 = fs(F4 - F7); F9 = fs(F7 * F7); F7 = fs(F5 - F8); F7 = fs(F7 * F7);
                    F7 = fs(F9 + F7); F8 = fs(F11 + F7);
                    F7 = fs(F12 * F12); F7 = fs(F7 - F10);
                    if (F8 <= F7) inside &= 1; else inside = 0;
                } else {
                    inside = 0;
                }
            }
            if (inside) { result = 1; goto done; }
            F3 = fs(F4 - lfs(ctx, sphere)); F4 = fs(F5 - lfs(ctx, sphere + NJV_Y)); F5 = fs(F6 - lfs(ctx, sphere + NJV_Z));
            F8 = fs(F5 * F5); F7 = fs(F3 * F3); F6 = fs(F4 * F4); F6 = fs(F7 + F6); F10 = fs(F8 + F6);
            if (F10 > F2) F10 = nsqrt_at(ctx, F10, F6, CP_NEWTON_FACE);
            F6 = fs(F1 / F10);
            F3 = fs(F3 * F6); F4 = fs(F4 * F6); F5 = fs(F5 * F6);
            if (fs(fabs_(fs(lfs(ctx, r9) - F3))) <= F0 && fs(fabs_(fs(lfs(ctx, r9 + 4) - F4))) <= F0 &&
                fs(fabs_(fs(lfs(ctx, r9 + 8) - F5))) <= F0)
                all &= 1;
            else
                all = 0;
        }
        result = all != 0;
    }
done:
    for (int r = 27; r < 32; r++) restore_ps1(ctx, r, saved_fpr[r - 27], saved_ps1[r - 27]);
    restore_gprs(ctx, 25, saved_gprs);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x1E0);
}

/* sqrt as 8038E330 inlines it: only above r2-0x1F80 */
static f64_t root(CPUState* ctx, f64_t x) { return x > K(CP_ZERO) ? nsqrt(ctx, x, x) : x; }

/* one projection of 8038E330: does any edge of the 2D polygon A (four points 12 bytes apart, coordinates at
 * +u / +v) cross an edge of B? Each edge is a line y = k*x + c, or x = const when nearly vertical (within
 * r2-0x1F88); the crossing point must lie on both segments (the two distances to its ends add up to the
 * segment's length, within r2-0x1F88). Nearly parallel edges are skipped. */
static int edges_cross(CPUState* ctx, u32 A, u32 B, u32 u, u32 v) {
    const f64_t E = K(CP_NEAR_VERTICAL_EPS);
    f64_t ax0 = lfs(ctx, A + 36 + u), ay0 = lfs(ctx, A + 36 + v);
    for (u32 i = 0; i < 4; i++) {
        const f64_t ax1 = lfs(ctx, A + i * 12 + u), ay1 = lfs(ctx, A + i * 12 + v);
        f64_t kA = 0, cA = 0, xA = 0;
        int vA;
        if (ax0 < fs(ax1 - E) || ax0 > fs(E + ax1)) { kA = fs(fs(ay1 - ay0) / fs(ax1 - ax0)); cA = fs(ay0 - fs(kA * ax0)); vA = 0; }
        else { xA = ax0; vA = 1; }
        const f64_t lenA2 = fs(fs(fs(ax0 - ax1) * fs(ax0 - ax1)) + fs(fs(ay0 - ay1) * fs(ay0 - ay1)));
        f64_t bx0 = lfs(ctx, B + 36 + u), by0 = lfs(ctx, B + 36 + v);
        for (u32 j = 0; j < 4; j++) {
            const f64_t bx1 = lfs(ctx, B + j * 12 + u), by1 = lfs(ctx, B + j * 12 + v);
            f64_t kB = 0, cB = 0, xB = 0, X = 0, Y = 0;
            int vB, skip = 0;
            if (bx0 < fs(bx1 - E) || bx0 > fs(E + bx1)) { kB = fs(fs(by1 - by0) / fs(bx1 - bx0)); cB = fs(by0 - fs(kB * bx0)); vB = 0; }
            else { xB = bx0; vB = 1; }
            if (!vA && !vB) {
                if (kA < fs(kB - E) || kA > fs(E + kB)) { X = fs(fs(cB - cA) / fs(kA - kB)); Y = fs(cA + fs(kA * X)); }
                else skip = 1;
            } else if (!vB) { X = xA; Y = fs(cB + fs(kB * X)); }
            else if (!vA) { X = xB; Y = fs(cA + fs(kA * xB)); }
            else skip = 1;
            if (!skip) {
                const f64_t d1 = root(ctx, fs(fs(fs(ax0 - X) * fs(ax0 - X)) + fs(fs(ay0 - Y) * fs(ay0 - Y))));
                const f64_t d2 = root(ctx, fs(fs(fs(ax1 - X) * fs(ax1 - X)) + fs(fs(ay1 - Y) * fs(ay1 - Y))));
                const f64_t la = root(ctx, lenA2);
                const int onA = fs(E + la) >= fs(fs(d1 + d2) - E);
                const f64_t d3 = root(ctx, fs(fs(fs(bx0 - X) * fs(bx0 - X)) + fs(fs(by0 - Y) * fs(by0 - Y))));
                const f64_t d4 = root(ctx, fs(fs(fs(bx1 - X) * fs(bx1 - X)) + fs(fs(by1 - Y) * fs(by1 - Y))));
                const f64_t lb = root(ctx, fs(fs(fs(bx0 - bx1) * fs(bx0 - bx1)) + fs(fs(by0 - by1) * fs(by0 - by1))));
                const int onB = fs(E + lb) >= fs(fs(d3 + d4) - E);
                if (onA && onB) return 1;
            }
            bx0 = bx1; by0 = by1;
        }
        ax0 = ax1; ay0 = ay1;
    }
    return 0;
}

/** 8038E330: do the quads r3 and r4 (four 3D points each, 12 bytes apart) intersect? In each of the three
 * axis projections (x/y, x/z, y/z) either two edges cross or the projected quads overlap (8038E1E4);
 * all three must hold. */
void port_Nj_Coll_QuadsIntersect(CPUState* ctx) {
    u32 saved_gprs[7];
    f64_t saved_fpr[18], saved_ps1[18];
    for (int r = 14; r < 32; r++) { saved_fpr[r - 14] = ctx->fpr[r]; saved_ps1[r - 14] = ctx->ps1[r]; }
    const u32 quad_a = ctx->gpr[3], quad_b = ctx->gpr[4];
    const u32 sp = save_gprs(ctx, 0x200, 25, 0xC4, saved_gprs);
    static const u32 axes[3][2] = {{0, 4}, {0, 8}, {4, 8}};
    /* per axis pair: do two edges cross, or do the projected quads overlap? */
    int cross[3], overlap[3];
    for (int k = 0; k < 3; k++) cross[k] = edges_cross(ctx, quad_a, quad_b, axes[k][0], axes[k][1]);
    for (int k = 0; k < 3; k++) {
        for (u32 i = 0; i < 4; i++) {
            stfs(ctx, sp + STK_QI_A_U + i * 8, lfs(ctx, quad_a + i * 12 + axes[k][0]));
            stfs(ctx, sp + STK_QI_A_V + i * 8, lfs(ctx, quad_a + i * 12 + axes[k][1]));
            stfs(ctx, sp + STK_QI_B_U + i * 8, lfs(ctx, quad_b + i * 12 + axes[k][0]));
            stfs(ctx, sp + STK_QI_B_V + i * 8, lfs(ctx, quad_b + i * 12 + axes[k][1]));
        }
        overlap[k] = guest_call(ctx, 0x8038E1E4u, sp + STK_QI_A_U, sp + STK_QI_B_U) != 0;
    }
    /* all three projections must intersect */
    const u32 result = (cross[0] || overlap[0]) && (cross[1] || overlap[1]) && (cross[2] || overlap[2]);
    for (int r = 14; r < 32; r++) restore_ps1(ctx, r, saved_fpr[r - 14], saved_ps1[r - 14]);
    restore_gprs(ctx, 25, saved_gprs);
    ctx->gpr[3] = result;
    port_frame_leave(ctx, 0x200);
}
