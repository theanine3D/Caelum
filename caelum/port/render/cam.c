/*
 * cam.c - hand-written ports of the battle camera (TBattleCamera) and the fog update thunks.
 *
 * Conventions as in hand_drwc.c: r13 = 0x80581F20 (small data) -> SMALL_DATA(off), r2 = 0x80587340 (float
 * pool) -> pl(off). Float helpers reproduce the recompiler's single/double rounding.
 * Static file-local constants only (other drafts define the same names).
 *
 * Camera object layout used here (self = TBattleCamera):
 *   +0x18 vtable pointer       +0x1C/+0x20 floor-height values (raised by the ground probes)
 *   +0x24 height offset        +0x28 orbit radius      +0x2C vec3 orbit centre
 *   +0x38 yaw angle, +0x3C swing angle, +0x40 pitch angle (floats, scaled to Ninja units)
 *   +0x44 pivot height         +0x48 vec3 target base  +0x54 camera card (target object)
 *   +0x58 vec3 eye position    +0x64 vec3 look-at point
 *   +0x70 vec3 orbit offset    +0x7C vec3 wanted orbit offset   +0x88 vec3 view direction
 *   +0x94 "camera active"      +0x98 request flag      +0x9C/+0xA0 inputs (stick angle / card float)
 *   +0xA8 snap flag            +0xB4 flag word (1 snap offset, 4 hold, 8 ground probe)
 */
#include "port.h"
#include "layout.h"
/* TObject fields (named in readability round 3). */
enum {
    OBJ_VTABLE = 0x18,   /* vtable pointer */
};


static f64 pl(CPUState* c, u32 off) { return (f64)g_f32(c, GUEST_R2 - off); }       /* lfs fD, -off(r2) */
static f64 lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }
static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }
static void setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }
static f64 fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }
static f64 fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }
static f64 fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }
static f64 fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}
/* fctiwz f, v then stfd f, at(r1): the 64-bit result goes to `at`; returns its low word */
static u32 ctiwz(CPUState* c, f64 v, u32 at) {
    u64 r = 0;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("cam: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}
static f64 lfd(CPUState* c, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(c, a) << 32) | g_u32(c, a + 4);
    return x.d;
}
/* an int through a magic double whose constant sits in guest memory at `bias`: words (0x43300000,
 * v ^ 0x80000000) go to `at`; fsubs(lfd(at), lfd(bias)) */
static f64 bias_mem(CPUState* c, u32 at, u32 v, u32 bias) {
    g_w32(c, at, 0x43300000u); g_w32(c, at + 4, v ^ 0x80000000u);
    return fsubs(lfd(c, at), lfd(c, bias));
}
/* the function pointer at vtable offset `off` of the object (its vtable pointer sits at +0x18) */
static u32 vfn(CPUState* c, u32 obj, u32 off) { return g_u32(c, g_u32(c, obj + OBJ_VTABLE) + off); }

/* ---- callees ---- */
static const u32 K_Vec3_Copy           = PSO3_Vec3_Copy_8000EF4C;   /* (dst, src) */
static const u32 K_atan2f              = PSO3_atan2f_8001594C;   /* (f1, f2) -> f1 */
static const u32 K_csnVector           = PSO3_csnVector;   /* (from, to, mask) -> hit record or 0 */
static const u32 K_SplitScreen_IsActive = PSO3_SplitScreen_IsActive_800C64F0;
static const u32 K_FogSetWithAdjTableThunk = PSO3_Nj_FogSetWithAdjTableThunk;
static const u32 K_FogUpdateAll        = PSO3_TFogCtrl_EOR_UpdateAll;
static const u32 K_Nj_PushMatrix       = PSO3_Nj_PushMatrix_803881B4;
static const u32 K_Nj_PopMatrix        = PSO3_Nj_PopMatrix_80388200;
static const u32 K_Nj_UnitMatrix       = PSO3_Nj_UnitMatrix_80387358;
static const u32 K_Nj_RotateX          = PSO3_Nj_RotateX_80387D2C;
static const u32 K_Nj_RotateY          = PSO3_Nj_RotateY_80387898;
static const u32 K_Nj_Translate        = PSO3_Nj_Translate_80388288;
static const u32 K_Nj_CalcPointCur     = PSO3_Nj_CalcPointCur_80387F0C;   /* (src, dst) */
static const u32 K_Nj_Sin              = PSO3_Nj_Sin_80384780;
static const u32 K_Nj_Cos              = PSO3_Nj_Cos_8038479C;
static const u32 K_Nj_Vec3_Add         = PSO3_Nj_Vec3_Add_80386F6C;   /* (a, b): a += b */
static const u32 K_Nj_Vec3_Normalize   = PSO3_Nj_Vec3_Normalize;
static const u32 K_Nj_Vec3_Distance    = PSO3_Nj_Vec3_Distance_803906A8;   /* (a, b) -> f1 */
static const u32 K_Object_Check6B      = PSO3_Object_Check6B;
static const u32 K_CamCard_SetMoveTarget = PSO3_CamCard_SetMoveTarget;
static const u32 K_TBattleCamera_GetGlobal4348 = PSO3_TBattleCamera_GetGlobal4348;
static const u32 K_TBattleCamera_ResolveCameraCollision = PSO3_TBattleCamera_ResolveCameraCollision;
static const u32 K_TBattleCamera_UpdateOrbitCamera = PSO3_TBattleCamera_UpdateOrbitCamera;

/* ---- fixed guest addresses ---- */
static const u32 K_FogSlots        = G_FOG_SLOTS;   /* 4 pointers to fog controllers (0 = unused) */
static const u32 K_BattleCardTable = G_BATTLE_CARD_TABLE;   /* per-seat float table, stride 0x50 (+0x48 read) */
static const u32 K_BattleSeatTable = G_BATTLE_SEAT_TABLE;   /* per-seat input table, stride 0x50 (+0x38/+0x3A stick x/y) */
static const u32 K_OrbitInitVec    = G_ORBIT_INIT_VEC;   /* 3 floats: initial pivot vector */
static const u32 K_OrbitProbeVec   = G_ORBIT_PROBE_VEC;   /* 3 floats: reference point of the distance test */
static const u32 K_DblTwoTo52      = G_DBL_TWO_TO52;   /* magic double 2^52 + 2^31 */
static const u32 K_DblAngleScale   = G_DBL_ANGLE_SCALE;   /* double: atan2 result -> angle units */
static const u32 K_DblInvAngleScale = G_DBL_INV_ANGLE_SCALE;  /* double: angle units -> output scale */

/* camera object field offsets */
enum {
    CAM_FLOOR_A = 0x1C, CAM_FLOOR_B = 0x20, CAM_HEIGHT = 0x24, CAM_RADIUS = 0x28,
    CAM_CENTRE = 0x2C, CAM_ANG_Y = 0x38, CAM_ANG_B = 0x3C, CAM_ANG_X = 0x40, CAM_PIVOT_H = 0x44,
    CAM_TARGET_BASE = 0x48, CAM_CARD = 0x54, CAM_EYE = 0x58, CAM_LOOKAT = 0x64, CAM_OFFSET = 0x70,
    CAM_WANT_OFFSET = 0x7C, CAM_DIR = 0x88, CAM_ACTIVE = 0x94, CAM_REQUEST = 0x98, CAM_INPUT_A = 0x9C,
    CAM_INPUT_B = 0xA0, CAM_SNAP = 0xA8, CAM_FLAGS = 0xB4
};
enum { CF_SNAP_OFFSET = 0x1, CF_HOLD = 0x4, CF_GROUND_PROBE = 0x8 };

/* camera card (target object) fields used by SetMoveTarget */
enum {
    CAMCARD_TARGET_FLAGS = 0x54,   /* set to 0x31C7 when a move target is given */
    CAMCARD_MOVE_MODE = 0xA4,      /* 6 = immediate, 0 = timed blend */
    CAMCARD_POS_A = 0xCC, CAMCARD_POS_B = 0xD8,   /* vec3 pair: current (eye / look-at) */
    CAMCARD_ELAPSED = 0xE4, CAMCARD_FRAMES = 0xE8,   /* blend progress / length in frames */
    CAMCARD_SAVED_A = 0x114, CAMCARD_NEW_A = 0x120,   /* blend start / end of pair A */
    CAMCARD_SAVED_B = 0x12C, CAMCARD_NEW_B = 0x138    /* blend start / end of pair B */
};
/* float constant pool (r2 - x) */
enum {
    POOL_ANGLE_SCALE = 0x3DF8,   /* f32 182.0444: degrees -> Ninja angle units (65536/360) */
    POOL_PROBE_UP = 0x3DF4,      /* f32 50.0: ground probe start height above the point */
    POOL_PROBE_DOWN = 0x3DF0,    /* f32 -50.0: ground probe end depth below the point */
    POOL_ONE = 0x3DEC,           /* f32 1.0: minimum eye height above the floor */
    POOL_LOOKAT_DIST = 0x3DE8,   /* f32 20.0: look-at distance along the view direction */
    POOL_MIN_DIST = 0x3DE4,      /* f32 0.001: distance threshold before the orbit offset eases */
    POOL_ZERO = 0x3DD8           /* f32 0.0: stick angle when centred / no seat */
};
enum { SD_EASE_FACTOR = 0x6C40 };   /* r13 - x: f32 0.1, orbit offset easing factor */
/* battle input / card tables */
enum { SEAT_STRIDE = 0x50u, SEAT_STICK_X = 0x38, SEAT_STICK_Y = 0x3A, SEATCARD_FLOAT = 0x48 };
/* camera vtable slots */
enum { VT_CAM_PREPARE = 0x18, VT_CAM_UPDATE_TARGET = 0x1C };
/* stack slots of UpdateOrbitCamera (sp + x) */
enum {
    STK_PIVOT = 0x50, STK_PIVOT_Y = 0x54, STK_PIVOT_Z = 0x58,               /* pivot vector */
    STK_ROT_PIVOT = 0x44, STK_ROT_PIVOT_Y = 0x48, STK_ROT_PIVOT_Z = 0x4C,   /* pivot rotated by pitch */
    STK_ORBIT_X = 0x38, STK_ORBIT_Y = 0x3C, STK_ORBIT_Z = 0x40,             /* offset from the centre */
    STK_CENTRE = 0x2C, STK_CENTRE_Y = 0x30, STK_CENTRE_Z = 0x34,            /* orbit centre + offset */
    STK_CONV_PITCH = 0x60, STK_CONV_SIN = 0x68, STK_CONV_COS = 0x70, STK_CONV_YAW = 0x78,   /* fctiwz scratch */
    STK_PROBE_A = 0x14, STK_PROBE_A_Y = 0x18,                               /* probe end point (y = -50) */
    STK_PROBE_B = 0x20, STK_PROBE_B_Y = 0x24,                               /* probe start point (y = +50) */
    STK_REF = 8, STK_REF_Y = 12, STK_REF_Z = 16                             /* distance-test reference */
};
/* stack slots of Update (sp + x) */
enum {
    STK_STICK_X = 8, STK_STICK_Y = 0x10,      /* magic-double scratch of the two stick values */
    STK_ATAN_INT = 0x18,                      /* fctiwz scratch of the angle */
    STK_ANGLE_BIAS = 0x20, STK_ANGLE_BIAS_LO = 0x24   /* magic double 0x43300000 : (angle ^ 0x80000000) */
};

/* PSO3_TFogCtrl_EOR_UpdateAll() (original: 0x8004E6C0, 24 ins, frame 0x20): unless the split-screen
 * mode is active, calls FogSetWithAdjTableThunk on each of the 4 fog controllers at 0x80497930 that
 * is non-null, in order. */
void port_TFogCtrl_EOR_UpdateAll(CPUState* ctx) {
    if (guest_call(ctx, K_SplitScreen_IsActive) != 0) return;
    for (u32 i = 0; i < 4; i++) {
        const u32 fog = g_u32(ctx, K_FogSlots + 4 * i);
        if (fog != 0) guest_call(ctx, K_FogSetWithAdjTableThunk, fog);
    }
}

/* PSO3_TFogCtrl_EOR_Update() (original: 0x8004E05C, 8 ins, frame 0x10): per-frame update of the
 * fog controllers - just runs UpdateAll. */
void port_TFogCtrl_EOR_Update(CPUState* ctx) {
    guest_call(ctx, K_FogUpdateAll);
}

/* PSO3_CamCard_SetMoveTarget(card, to_a, to_b, blend, frames) (original: 0x80252AD0, 43 ins, frame
 * 0x20): sets the camera card's move target. card+0x54 is set to 0x31C7. With blend == 0 or frames
 * < 0 the move is immediate (mode 6): card+0xCC = to_a, card+0xD8 = to_b. Otherwise a timed blend
 * (mode 0): +0xE4 = 0 (elapsed), +0xE8 = frames, the current pair (+0xCC/+0xD8) is saved to
 * +0x114/+0x12C and the new pair stored to +0x120/+0x138. */
void port_CamCard_SetMoveTarget(CPUState* ctx) {
    const u32 card = ctx->gpr[3], toA = ctx->gpr[4], toB = ctx->gpr[5];
    const u32 blend = ctx->gpr[6], frames = ctx->gpr[7];
    /* mark the card as having a move target */
    g_w32(ctx, card + CAMCARD_TARGET_FLAGS, 0x31C7);
    /* immediate move: store the new pair directly */
    if (blend == 0 || (s32)frames < 0) {
        g_w32(ctx, card + CAMCARD_MOVE_MODE, 6);
        guest_call(ctx, K_Vec3_Copy, card + CAMCARD_POS_A, toA);
        guest_call(ctx, K_Vec3_Copy, card + CAMCARD_POS_B, toB);
    } else {   /* timed blend: remember the start pair and the new end pair */
        g_w32(ctx, card + CAMCARD_MOVE_MODE, 0);
        g_w32(ctx, card + CAMCARD_ELAPSED, 0);
        g_w32(ctx, card + CAMCARD_FRAMES, frames);
        guest_call(ctx, K_Vec3_Copy, card + CAMCARD_SAVED_A, card + CAMCARD_POS_A);
        guest_call(ctx, K_Vec3_Copy, card + CAMCARD_NEW_A, toA);
        guest_call(ctx, K_Vec3_Copy, card + CAMCARD_SAVED_B, card + CAMCARD_POS_B);
        guest_call(ctx, K_Vec3_Copy, card + CAMCARD_NEW_B, toB);
    }
}

/* PSO3_TBattleCamera_UpdateOrbitCamera(self) (original: 0x80267BD4, 223 ins, frame 0x90): computes the
 * orbit camera. Builds a pivot vector (constant, y = +0x44, z = +0x24), rotates it by the pitch
 * (+0x40), derives the offset from the radius (+0x28) and the swing angle (+0x3C) with sin/cos, adds
 * the centre (+0x2C) and the orbit offset (+0x70), rotates by the yaw (+0x38) into the eye (+0x58)
 * and sets look-at (+0x64) = target base (+0x48) + offset. With the ground-probe flag (8) it raises
 * the eye (+0x5C) and look-at (+0x68) heights using two csnVector floor probes. Finally it normalises
 * the view direction (+0x88), places the look-at along it and eases the orbit offset (+0x70) toward
 * the wanted offset (+0x7C) once that is far enough from a reference point (snapping when flag 1). */
void port_TBattleCamera_UpdateOrbitCamera(CPUState* ctx) {
    enum { FRAME = 0x90 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);

    /* sp+0x50: pivot vector (initial constant, then +0x44 / +0x24 overwrite y and z) */
    g_w32(ctx, sp + STK_PIVOT, g_u32(ctx, K_OrbitInitVec));
    g_w32(ctx, sp + STK_PIVOT_Y, g_u32(ctx, K_OrbitInitVec + 4));
    g_w32(ctx, sp + STK_PIVOT_Z, g_u32(ctx, K_OrbitInitVec + 8));
    g_w32(ctx, sp + STK_PIVOT_Y, g_u32(ctx, self + CAM_PIVOT_H));
    g_w32(ctx, sp + STK_PIVOT_Z, g_u32(ctx, self + CAM_HEIGHT));

    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_UnitMatrix, 0);
    {
        const f64 f0 = fmuls(pl(ctx, POOL_ANGLE_SCALE), lfs(ctx, self + CAM_ANG_X));
        const u32 ang = ctiwz(ctx, f0, sp + STK_CONV_PITCH);
        guest_call(ctx, K_Nj_RotateX, 0, ang);
    }
    guest_call(ctx, K_Nj_CalcPointCur, sp + STK_PIVOT, sp + STK_ROT_PIVOT);
    guest_call(ctx, K_Nj_PopMatrix);

    {   /* sin of the swing angle */
        const f64 f0 = fmuls(pl(ctx, POOL_ANGLE_SCALE), lfs(ctx, self + CAM_ANG_B));
        const u32 ang = ctiwz(ctx, f0, sp + STK_CONV_SIN);
        guest_call(ctx, K_Nj_Sin, ang);
    }
    {
        const f64 sn = ctx->fpr[1];
        f64 f3 = lfs(ctx, sp + STK_ROT_PIVOT_Z);
        const f64 f2 = lfs(ctx, self + CAM_RADIUS);
        const f64 f0 = lfs(ctx, sp + STK_ROT_PIVOT_Y);
        f3 = fmuls(f3, f2);
        stfs(ctx, sp + STK_ORBIT_Y, f0);
        stfs(ctx, sp + STK_ORBIT_X, fmuls(f3, sn));
    }
    {   /* cos of the swing angle */
        const f64 f0 = fmuls(pl(ctx, POOL_ANGLE_SCALE), lfs(ctx, self + CAM_ANG_B));
        const u32 ang = ctiwz(ctx, f0, sp + STK_CONV_COS);
        guest_call(ctx, K_Nj_Cos, ang);
        stfs(ctx, sp + STK_ORBIT_Z, fmuls(lfs(ctx, sp + STK_ROT_PIVOT_Z), ctx->fpr[1]));
    }
    /* sp+0x2C = centre; then centre += orbit offset */
    g_w32(ctx, sp + STK_CENTRE, g_u32(ctx, self + CAM_CENTRE));
    g_w32(ctx, sp + STK_CENTRE_Y, g_u32(ctx, self + CAM_CENTRE + 4));
    g_w32(ctx, sp + STK_CENTRE_Z, g_u32(ctx, self + CAM_CENTRE + 8));
    guest_call(ctx, K_Nj_Vec3_Add, sp + STK_CENTRE, self + CAM_OFFSET);

    guest_call(ctx, K_Nj_PushMatrix);
    guest_call(ctx, K_Nj_UnitMatrix, 0);
    guest_call(ctx, K_Nj_Translate, sp + STK_CENTRE);
    {
        const f64 f0 = fmuls(pl(ctx, POOL_ANGLE_SCALE), lfs(ctx, self + CAM_ANG_Y));
        const u32 ang = ctiwz(ctx, f0, sp + STK_CONV_YAW);
        guest_call(ctx, K_Nj_RotateY, 0, ang);
    }
    guest_call(ctx, K_Nj_CalcPointCur, sp + STK_ORBIT_X, self + CAM_EYE);
    guest_call(ctx, K_Nj_PopMatrix);

    guest_call(ctx, K_Vec3_Copy, self + CAM_LOOKAT, self + CAM_TARGET_BASE);
    guest_call(ctx, K_Nj_Vec3_Add, self + CAM_LOOKAT, self + CAM_OFFSET);

    if (g_u32(ctx, self + CAM_FLAGS) & CF_GROUND_PROBE) {
        /* probe 1: from the eye */
        guest_call(ctx, K_Vec3_Copy, sp + STK_PROBE_A, self + CAM_EYE);
        guest_call(ctx, K_Vec3_Copy, sp + STK_PROBE_B, sp + STK_PROBE_A);
        stfs(ctx, sp + STK_PROBE_B_Y, pl(ctx, POOL_PROBE_UP));
        stfs(ctx, sp + STK_PROBE_A_Y, pl(ctx, POOL_PROBE_DOWN));
        u32 hit = guest_call(ctx, K_csnVector, sp + STK_PROBE_B, sp + STK_PROBE_A, 0xFFFFFFFFu);
        if (hit != 0) {
            const u32 rec = g_u32(ctx, hit + 4);
            const f64 f0 = lfs(ctx, self + CAM_FLOOR_A);
            const f64 f3 = lfs(ctx, rec + 4);
            if (f3 > f0) stfs(ctx, self + CAM_FLOOR_A, f3);
            const f64 f2 = lfs(ctx, self + CAM_EYE + 4);
            const f64 f1 = lfs(ctx, self + CAM_FLOOR_A);
            const f64 c = pl(ctx, POOL_ONE);
            const f64 sum = fadds(f2, f1);
            const f64 minY = fadds(c, f3);
            stfs(ctx, self + CAM_EYE + 4, sum);
            if (lfs(ctx, self + CAM_EYE + 4) < minY) stfs(ctx, self + CAM_EYE + 4, minY);
        }
        /* probe 2: from the orbit centre (sp+0x2C) */
        guest_call(ctx, K_Vec3_Copy, sp + STK_PROBE_A, sp + STK_CENTRE);
        guest_call(ctx, K_Vec3_Copy, sp + STK_PROBE_B, sp + STK_PROBE_A);
        stfs(ctx, sp + STK_PROBE_B_Y, pl(ctx, POOL_PROBE_UP));
        stfs(ctx, sp + STK_PROBE_A_Y, pl(ctx, POOL_PROBE_DOWN));
        hit = guest_call(ctx, K_csnVector, sp + STK_PROBE_B, sp + STK_PROBE_A, 0xFFFFFFFFu);
        if (hit != 0) {
            const u32 rec = g_u32(ctx, hit + 4);
            const f64 f0 = lfs(ctx, self + CAM_FLOOR_B);
            const f64 f1 = lfs(ctx, rec + 4);
            if (f1 > f0) stfs(ctx, self + CAM_FLOOR_B, f1);
            const f64 y = lfs(ctx, self + CAM_LOOKAT + 4);
            stfs(ctx, self + CAM_LOOKAT + 4, fadds(y, lfs(ctx, self + CAM_FLOOR_B)));
        }
    }

    /* view direction = lookat - eye, normalised; lookat = eye + dir * k */
    stfs(ctx, self + CAM_DIR,     fsubs(lfs(ctx, self + CAM_LOOKAT),     lfs(ctx, self + CAM_EYE)));
    stfs(ctx, self + CAM_DIR + 4, fsubs(lfs(ctx, self + CAM_LOOKAT + 4), lfs(ctx, self + CAM_EYE + 4)));
    stfs(ctx, self + CAM_DIR + 8, fsubs(lfs(ctx, self + CAM_LOOKAT + 8), lfs(ctx, self + CAM_EYE + 8)));
    guest_call(ctx, K_Nj_Vec3_Normalize, self + CAM_DIR);
    {
        const f64 k = pl(ctx, POOL_LOOKAT_DIST);
        for (u32 i = 0; i < 3; i++) {
            const f64 d = lfs(ctx, self + CAM_DIR + 4 * i);
            const f64 e = lfs(ctx, self + CAM_EYE + 4 * i);
            stfs(ctx, self + CAM_LOOKAT + 4 * i, fmadds(ctx, k, d, e));
        }
    }
    /* sp+8: the reference point for the distance test */
    g_w32(ctx, sp + STK_REF,  g_u32(ctx, K_OrbitProbeVec));
    g_w32(ctx, sp + STK_REF_Y, g_u32(ctx, K_OrbitProbeVec + 4));
    g_w32(ctx, sp + STK_REF_Z, g_u32(ctx, K_OrbitProbeVec + 8));
    guest_call(ctx, K_Nj_Vec3_Distance, self + CAM_WANT_OFFSET, sp + STK_REF);
    if (ctx->fpr[1] > pl(ctx, POOL_MIN_DIST)) {
        if (g_u32(ctx, self + CAM_FLAGS) & CF_SNAP_OFFSET) {
            guest_call(ctx, K_Vec3_Copy, self + CAM_OFFSET, self + CAM_WANT_OFFSET);
            g_w32(ctx, self + CAM_FLAGS, g_u32(ctx, self + CAM_FLAGS) & ~(u32)CF_SNAP_OFFSET);
        } else {
            for (u32 i = 0; i < 3; i++) {
                const f64 want = lfs(ctx, self + CAM_WANT_OFFSET + 4 * i);
                const f64 cur = lfs(ctx, self + CAM_OFFSET + 4 * i);
                const f64 k = lfs(ctx, SMALL_DATA(-SD_EASE_FACTOR));
                stfs(ctx, self + CAM_OFFSET + 4 * i, fmadds(ctx, k, fsubs(want, cur), cur));
            }
        }
    }
    port_frame_leave(ctx, FRAME);
}

/* PSO3_TBattleCamera_Update(self) (original: 0x802681C4, 122 ins, frame 0x30): per-frame camera
 * update. Without a camera card (+0x54 == 0) it just clears the active flag (+0x94). Otherwise it
 * reads the local seat (global at r13-0x4348; negative = none): +0xA0 = the seat's card float +0x48
 * and +0x9C = the stick angle (atan2 of the two stick shorts at seat+0x38/+0x3A, scaled) or a
 * constant when the stick is centred; with no seat both are that constant. With no request pending
 * (+0x98 == 0) it resolves camera collision and stops if that returns 0; then calls vtable slot
 * +0x18 and stops on flag 4; stops (active = 0) when the card passes Object_Check6B and no request
 * is pending; else calls vtable slot +0x1C, the orbit update, SetMoveTarget(card, eye, lookat,
 * snap, 10), sets active = 1, clears the snap flag (+0xA8) and the request (+0x98). */
void port_TBattleCamera_Update(CPUState* ctx) {
    enum { FRAME = 0x30 };
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, FRAME);

    if (g_u32(ctx, self + CAM_CARD) == 0) {
        g_w32(ctx, self + CAM_ACTIVE, 0);
        port_frame_leave(ctx, FRAME);
        return;
    }
    /* local seat index (negative = none); feeds the two camera inputs */
    const s32 seat = (s32)guest_call(ctx, K_TBattleCamera_GetGlobal4348);
    if (seat >= 0) {
        const u32 off = (u32)seat * SEAT_STRIDE;
        const u32 in = K_BattleSeatTable + off, card = K_BattleCardTable + off;
        const s32 sx = g_s16(ctx, in + SEAT_STICK_X), sy = g_s16(ctx, in + SEAT_STICK_Y);
        stfs(ctx, self + CAM_INPUT_B, lfs(ctx, card + SEATCARD_FLOAT));
        if (sx == 0 && sy == 0) {
            stfs(ctx, self + CAM_INPUT_A, pl(ctx, POOL_ZERO));
        } else {
            const f64 fx = bias_mem(ctx, sp + STK_STICK_X, (u32)sx, K_DblTwoTo52);
            const f64 fy = bias_mem(ctx, sp + STK_STICK_Y, (u32)sy, K_DblTwoTo52);
            setf(ctx, 1, fx);
            setf(ctx, 2, fy);
            guest_call(ctx, K_atan2f);
            const f64 prod = lfd(ctx, K_DblAngleScale) * ctx->fpr[1];
            const u32 iv = ctiwz(ctx, prod, sp + STK_ATAN_INT);
            g_w32(ctx, sp + STK_ANGLE_BIAS, 0x43300000u);
            g_w32(ctx, sp + STK_ANGLE_BIAS_LO, iv ^ 0x80000000u);
            const f64 d = lfd(ctx, sp + STK_ANGLE_BIAS) - lfd(ctx, K_DblTwoTo52);
            const f64 r = lfd(ctx, K_DblInvAngleScale) * d;
            stfs(ctx, self + CAM_INPUT_A, r);
        }
    } else {
        const f64 c = pl(ctx, POOL_ZERO);
        stfs(ctx, self + CAM_INPUT_B, c);
        stfs(ctx, self + CAM_INPUT_A, c);
    }

    /* no request pending: stop unless the collision resolver says to go on */
    if (g_u32(ctx, self + CAM_REQUEST) == 0) {
        if (guest_call(ctx, K_TBattleCamera_ResolveCameraCollision, self) == 0) goto done;
    }
    /* vtable slot 0x18, called with self */
    {
        const u32 slot18 = vfn(ctx, self, VT_CAM_PREPARE);
        ctx->gpr[12] = slot18;
        guest_call(ctx, slot18, self);
    }
    /* hold flag: keep the camera as it is */
    if (g_u32(ctx, self + CAM_FLAGS) & CF_HOLD) goto done;
    if (guest_call(ctx, K_Object_Check6B, g_u32(ctx, self + CAM_CARD)) != 0 &&
        g_u32(ctx, self + CAM_REQUEST) == 0) {
        g_w32(ctx, self + CAM_ACTIVE, 0);
        goto done;
    }
    /* vtable slot 0x1C, then the orbit camera, then hand eye/look-at to the card */
    {
        const u32 slot1c = vfn(ctx, self, VT_CAM_UPDATE_TARGET);
        ctx->gpr[12] = slot1c;
        guest_call(ctx, slot1c, self);
    }
    guest_call(ctx, K_TBattleCamera_UpdateOrbitCamera, self);
    guest_call(ctx, K_CamCard_SetMoveTarget, g_u32(ctx, self + CAM_CARD), self + CAM_EYE,
               self + CAM_LOOKAT, g_u32(ctx, self + CAM_SNAP), 10);
    /* camera is now active; consume the snap flag and the request */
    g_w32(ctx, self + CAM_ACTIVE, 1);
    g_w32(ctx, self + CAM_SNAP, 0);
    if (g_u32(ctx, self + CAM_REQUEST) != 0) g_w32(ctx, self + CAM_REQUEST, 0);
done:
    port_frame_leave(ctx, FRAME);
}

/* SKIPPED: none. */
