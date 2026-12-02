/* math.c - sys: 26 port(s), split out of hand_scra.c, hand_scrb.c, hand_scrc.c, render_draw.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

#include "layout.h"

#include <stdlib.h>

#include <stdio.h>

/* register-level float ops, lanes as the recompiler sets them (single ops: both; fmr / fneg: ps0) */
#define R_LFS(d, a)        set_both(ctx, d, (f64)g_f32(ctx, a))

#define R_STFS(s, a)       st_f32(ctx, a, (f32)ctx->fpr[s])

static const u32 K_Nj_PushMatrixFrom = PSO3_Nj_PushMatrixFrom_80387E78;

static const u32 K_Nj_RotateY       = PSO3_Nj_RotateY_80387898;

static const u32 K_Nj_CalcPoint     = PSO3_Nj_CalcPoint_80386F90;

/* ---- fixed objects ---- */
static const u32 K_NjStackBase      = G_NJ_ENVMAP_MATRIX;

/* ---- END OF PORTS (skipped functions are listed below) ---- */
/* SKIPPED (not ported):
 *   0x8000EE20 PSO3_GameMain             the forever game loop (scene state-table driver, per-state
 *                                        callbacks through ctr); a port would run the whole game inside one
 *                                        host guest call (dispatch budget, thread switches).
 *   0x8001C990 PSO3_TBinModel_LoadByName 385 instructions: reads whole model files through TGStream with
 *                                        Frame_RunForever / blocking sector reads, PRS decompress, GVR
 *                                        upload; reads callee-saved r21..r31 across blocking calls.
 *   0x8002B534 PSO3_Snapshot_CaptureAndSave  434 instructions: runs its own Frame_End render loop, memory
 *                                        card writes with blocking error screens and sends a network packet.
 *   0x8004C404 PSO3_Loader_WaitIdleFrames   loops Disc_DrawStatusScreen + Frame_End until the disc screen
 *                                        is done: a blocking per-frame wait that cannot run nested. */

/* File server task record fields (the record at SMALL_DATA(-0x5C00)) */
enum {
    FST_FLAGS = 0x00,      /* FSF_* bits */
    FST_NAME = 0x08,       /* file name */
    FST_DEST = 0x28,       /* destination buffer */
    FST_BYTES = 0x2C,      /* size in bytes */
    FST_SECTORS = 0x30,    /* size in sectors */
    FST_TEXLIST = 0x3C,    /* gvr texture list */
    FST_BML = 0x64,
};

enum { FSF_STARTED = 0x100, FSF_CANCEL = 0x200, FSF_GVR = 0x02, FSF_BML = 0x04 };

/* ---- the "TGStream" reader: a small stream record (0x2C bytes) the loaders below build on the stack.
 *   +0x00 char[0x20] name   +0x20 ADXF handle   +0x24 flag (0 = stream buffer in use)
 *   +0x28 AFS entry (0x30-byte record in the archive table) or 0 for a plain file */
enum { TGS_HANDLE = 0x20, TGS_FLAG = 0x24, TGS_ENTRY = 0x28 };

enum { AFS_ENTRY_SIZE = 0x30, AFS_ENTRY_SECTOR = 0x20, AFS_ENTRY_BYTES = 0x24, AFS_ENTRY_RAWSIZE = 0x28 };

static const u32 K_scrb_Nj_Vec3_Length     = PSO3_Nj_Vec3_Length_8038725C;

static const u32 K_scrb_Nj_Vec3_Normalize  = PSO3_Nj_Vec3_Normalize;

/* light state record at K_scrb_LightState */
enum {
    TLIGHT_DIR = 0x00,        /* normalised direction vector (3 floats) */
    TLIGHT_DIR2 = 0x0C,       /* direction vector used for the GX / Nj light (3 floats) */
    TLIGHT_B = 0x18,          /* 3 floats copied from source +0x18 */
    TLIGHT_COLOR = 0x28,      /* light colour r,g,b (3 floats) */
    TLIGHT_C = 0x38,          /* 3 floats copied from source +0x38 */
};

  /* 14 button masks, index = hold counter slot */

/* pad record fields (0x50-byte record) */
enum {
    PAD_HELD = 0x48,        /* buttons held this frame */
    PAD_PRESSED = 0x4C,     /* buttons newly pressed this frame */
    PAD_COUNTERS = 0x2C,    /* 14 s16 hold counters, one per entry of the repeat mask table */
};

/* CARD result codes used by the mount logic */
enum {
    CARD_READY = 0, CARD_BUSY = -1, CARD_WRONGDEVICE = -2, CARD_NOCARD = -3,
    CARD_BROKEN = -6, CARD_NOFILE = -4, CARD_IOERROR = -5,
};

     /* size of the decrypted character image */

/* class of a CARD result code, as the original's compare trees group them */
enum { CARDC_OTHER, CARDC_DONE, CARDC_BUSY, CARDC_BROKEN, CARDC_WRONG };

  /* radians -> 16-bit angle units */

/* pad record fields (0x50 bytes, see PadState_ResetAll) */
enum {
    PADR_HELD_RAW = 0x00,    /* buttons from the raw pad, 0x04 pressed, 0x08 released, 0x0C repeat */
    PADR_TRIG_L = 0x10,      /* left / right analog trigger (u16) */
    PADR_TRIG_R = 0x12,
    PADR_STICK_X = 0x14,     /* main stick x, y; C-stick x, y (s16) */
    PADR_STICK_Y = 0x16,
    PADR_CSTICK_X = 0x18,
    PADR_CSTICK_Y = 0x1A,
    PADR_ANGLE_MAIN = 0x1C,  /* stick angle (16-bit units) */
    PADR_ANGLE_C = 0x20,
    PADR_MAG_MAIN = 0x24,    /* stick magnitude 0..max (float) */
    PADR_MAG_C = 0x28,
    PADR_PREV_HELD = 0x48,   /* masked held buttons */
    PADR_PREV_PRESSED = 0x4C
};

/* SE record flag bits (word at +0 of a 0x28-byte record) */
enum {
    SE_F_PLAYING_BIT = 0x00000200,    /* cleared at the start of each update */
    SE_F_KEYED       = 0x00000400,    /* the channel has been started */
    SE_F_RETRIGGER   = 0x00001000,    /* kick it again while the countdown runs */
    SE_COUNTDOWN     = 0x18,          /* s16 frames left */
    SE_HANDLE        = 0x08           /* the voice handle / pointer */
};

/* TObject field offsets (the common object header) */
enum {
    TOBJ_FLAGS  = 0x04,   /* u16: 0x20 = being destroyed */
    TOBJ_PREV   = 0x08,   /* previous sibling; the first child's PREV is the LAST child (circular back link) */
    TOBJ_NEXT   = 0x0C,   /* next sibling, 0 at the end */
    TOBJ_PARENT = 0x10,
    TOBJ_CHILD  = 0x14,   /* first child */
    TOBJ_VTABLE = 0x18
};

/* camera block (the object at GAME_CAMERA_OBJ): eye / target pairs, probe state and per-split-screen-cell copies */
enum {
    CAMB_CELL_EYE = 0xD4,            /* Vec3: eye of a split-screen cell (12 bytes per cell) */
    CAMB_CELL_TARGET = 0x104,        /* Vec3: look-at target of a split-screen cell */
    CAMB_CELL_PROBE_TARGET = 0x134,  /* Vec3: probe target of a split-screen cell */
    CAMB_CELL_HIT_FLAGS = 0x164,     /* s32[4]: line-of-sight hit flag per cell */
    CAMB_HIT_FLAG = 0x174,           /* s32: hit flag when not in split screen */
    CAMB_EYE = 0x178,                /* Vec3: eye */
    CAMB_TARGET = 0x184,             /* Vec3: look-at target */
    CAMB_YAW = 0x194,                /* s32: camera yaw (16-bit angle units) */
    CAMB_PROBE_ORIGIN = 0x1A0,       /* Vec3: ray origin of the line-of-sight probe */
    CAMB_PROBE_TARGET = 0x1C8,       /* Vec3: probe target (pulled in front of an obstacle) */
    CAMB_CELL_STRIDE = 0xC           /* size of one cell's Vec3 */
};

/* follow-target fields of the object ProbeLineOfSight works on, and of its target object */
enum {
    LOS_TARGET = 0x1C,       /* the object the camera follows */
    LOS_POINT = 0x60,        /* Vec3: the point pulled in front of the obstacle */
    TGTOBJ_POS_X = 0x38,     /* f32: position x (z at +0x40) */
    TGTOBJ_POS_Z = 0x40,
    TGTOBJ_YAW = 0x60        /* s32: yaw (16-bit angle units) */
};

/* ProbeLineOfSight stack slots */
enum {
    STK_LOS_VEC_B = 0x08,    /* Vec3 rotated by the target yaw */
    STK_LOS_VEC_A = 0x14,    /* Vec3 rotated by the camera yaw */
    STK_LOS_DELTA = 0x20,    /* Vec3: target pos - object pos */
    STK_LOS_END = 0x2C,      /* Vec3 (x at +0, z at +8): probe segment end */
    STK_LOS_TGT_Y = 0x30,    /* f32 copy of the camera target y */
    STK_LOS_DIR = 0x38       /* Vec3: eye - target, normalised */
};

/* collision mesh group (as in scene_54.c) and collision object bounding circle (xz) */
enum { COLLGRP_VERTS = 4, COLLGRP_COUNT = 8, COLLGRP_TRIS = 0xC };
enum { COLLOBJ_CENTRE_X = 0x04, COLLOBJ_CENTRE_Z = 0x0C, COLLOBJ_RADIUS = 0x10, COLLOBJ_FLAGS = 0x14 };
enum { COLLHIT_POINT = 4 };   /* hit record: word 0 = hit flag, word 1 = -> hit point record (vec3 point at +0, vec3 normal at COLLHIT_NORMAL) */
enum { COLLHIT_NORMAL = 0xC };

/* collision work areas and tables */
#define COLL_HIT_RECORD     G_CSN_RESULT_OK   /* hit record: first word 0 = no hit, second word = hit point pointer */
#define COLL_CANDIDATES     G_COLL_CANDIDATES   /* table of up to 0x100 object pointers, NULL terminated */
#define COLL_CENTRE_DZ      G_COLL_CENTRE_DZ   /* last centre z delta (x delta is G_COLL_SCRATCH) */
#define COLL_MASK_PROBE     0x901         /* csnVector flag mask used by the camera probes */
#define COLL_MASK_LOS       0x100         /* csnVector flag mask used by the line-of-sight probe */
#define COLL_MAX_CANDIDATES 0x100
#define COLLTRI_SIZE        0x24
#define LOS_VEC_A_SRC       G_LOS_VEC_A_SRC   /* 3 f32 constants copied to STK_LOS_VEC_A */
#define LOS_VEC_B_SRC       G_LOS_VEC_B_SRC   /* 3 f32 constants copied to STK_LOS_VEC_B */
#define ANGLE_UNITS_K       G_ANGLE_UNITS_K   /* f64: radians -> 16-bit angle units */
#define APPROACH_LIMIT_F64  G_APPROACH_LIMIT_F64   /* f64 limit for the approach step */
#define CSN_DONE_TOKEN      G_CSN_DONE_TOKEN   /* argument of the closing Stub_Nop_FP */

/* constant pool (r2-relative) values used below */
#define CP_ONE_7E68        CONST_POOL(-0x7E68)   /* f32 1.0: distance below which the scale is not clamped */
#define CP_FAR_SCALE       CONST_POOL(-0x7E5C)   /* f32 13.0: scale multiplier */
#define CP_ZERO_7E64       CONST_POOL(-0x7E64)   /* f32 0.0 */
#define CP_DOT_LIMIT       CONST_POOL(-0x7E60)   /* f32 0.25: |dot| limit */
#define CP_PULLBACK        CONST_POOL(-0x7E58)   /* f32 2.0: how far the point is pulled back from the hit */
#define CP_ZERO_7E40       G_F32_ZERO_7E40   /* f32 0.0 */
#define CP_STEP_RATE       CONST_POOL(-0x7DA8)   /* f32 0.16: fraction of the distance moved per call */
#define CP_ZERO_7DA4       CONST_POOL(-0x7DA4)   /* f32 0.0 */
#define CP_STEP_MAX        CONST_POOL(-0x7DA0)   /* f32 12.0: largest step */
#define CP_ZERO_7CE8       CONST_POOL(-0x7CE8)   /* f32 0.0 */
#define CP_RAY_T_INIT      CONST_POOL(-0x7CE4)   /* f32 2.0: initial closest-hit parameter */
#define CP_MIN_LEN2        CONST_POOL(-0x7CDC)   /* f32 1e-5: replaces a zero squared length */
#define CP_ONE_7CCC        CONST_POOL(-0x7CCC)   /* f32 1.0 */

/* ---- float helpers ---- */
static f64 sc_lfs(CPUState* c, u32 a) { return (f64)g_f32(c, a); }

static void sc_stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; g_w32(c, a, x.u); }

static void sc_setf(CPUState* c, u32 r, f64 v) { c->fpr[r] = v; c->ps1[r] = v; }

static f64 sc_fadds(f64 a, f64 b) { return (f64)(f32)(a + b); }

static f64 sc_fsubs(f64 a, f64 b) { return (f64)(f32)(a - b); }

static f64 sc_fmuls(f64 a, f64 b) { return (f64)(f32)(a * b); }

static f64 sc_fdivs(f64 a, f64 b) { return (f64)(f32)(a / b); }

static void sc_copyf(CPUState* c, u32 dst, u32 src) { sc_stfs(c, dst, sc_lfs(c, src)); }

   /* lfs + stfs */
static f64 sc_fmadds(CPUState* c, f64 a, f64 m, f64 b) {          /* a * m + b, one rounding */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, false, false, &r)) r = (f64)(f32)(a * m + b);
    return r;
}

static f64 sc_fnmsubs(CPUState* c, f64 a, f64 m, f64 b) {         /* -(a * m - b) */
    f64 r = 0;
    if (!ppc_fma(c, a, m, b, true, true, true, &r)) r = (f64)(f32)(-(a * m - b));
    return r;
}

/* fctiwz f, v then stfd f, at(sp): the 64-bit result goes to `at`; returns its low word */
static u32 sc_ctiwz(CPUState* c, f64 v, u32 at) {
    union { f64 d; u64 u; } o; o.d = v;
    u64 r = o.u;
    if (!ppc_fctiw(c, v, true, &r)) port_branch("scra: float conversion refused");
    g_w32(c, at, (u32)(r >> 32)); g_w32(c, at + 4, (u32)r);
    return (u32)r;
}

/* the camera state block (pointer at r13-0x5DB8; +0x178 eye, +0x184 target, +0x190 / +0x194 angles ...) */
static u32 sc_cam(CPUState* c) { return g_u32(c, G_GAME_CAMERA_OBJ); }

/* lfd: a double from guest memory */
static f64 sc_lfd(CPUState* c, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)g_u32(c, a) << 32) | g_u32(c, a + 4);
    return x.d;
}

/* set both lanes of an FPR, as the recompiled lfs does */
static void scrb_setf(CPUState* ctx, u32 r, float v) { ctx->fpr[r] = (f64)v; ctx->ps1[r] = (f64)v; }

/* write an f32 to guest memory (stfs of an already single-precision value) */
static void scrb_wf32(CPUState* ctx, u32 a, float v) {
    union { float f; u32 u; } x;
    x.f = v;
    g_w32(ctx, a, x.u);
}

static u32 rd(CPUState* ctx, u32 a) { return mem_read32(ctx, a); }

static void set_both(CPUState* ctx, u32 r, f64 v) { ctx->fpr[r] = v; ctx->ps1[r] = v; }

static void st_f32(CPUState* ctx, u32 a, f32 v) { union { f32 f; u32 u; } x = { v }; mem_write32(ctx, a, x.u); }

  /* the 0x20-byte key string of the temporary buffer in use */

/* ======================================================================================== */

/* 0x8000E4CC memmove (20 instructions): copy n bytes from src to dst byte by byte, backwards when
 * src is below dst (so overlapping ranges work). r3 = dst, r4 = src, r5 = n. Returns dst (r3). */
void port_memmove(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4], n = ctx->gpr[5];
    if (src < dst) {                                     /* cmplw r4,r3 ; blt: copy from the end */
        for (u32 i = n; i != 0; i--) g_w8(ctx, dst + i - 1, g_u8(ctx, src + i - 1));
    } else {
        for (u32 i = 0; i < n; i++) g_w8(ctx, dst + i, g_u8(ctx, src + i));
    }
}

/* 0x80013FE8 PSO3_fabsf (9 instructions): single-precision wrapper of fabs; f1 = round_to_single(fabs(f1)). */
void port_fabsf(CPUState* ctx) {
    guest_call(ctx, PSO3_fabs);                        /* PSO3_fabs, argument f1 */
    sc_setf(ctx, 1, (f64)(f32)ctx->fpr[1]);              /* frsp f1,f1 */
}

  /* camera mode flag word (0x4 / 0x8 = follow, 0x40 = dirty, 0x200 = scissor offset) */

/* 0x8001D894 PSO3_Collision_ProbeLineOfSight (174 instructions): test whether the camera's follow
 * target (this+0x1C) is visible from the camera and, when blocked, pull the point this+0x60 in
 * front of the obstacle. r3 = this. Returns 1 when the segment hit something (this+0x60 = the hit
 * point moved back by a constant along the camera-to-target direction), else 0.
 * The camera block comes from r13-0x5DB8; the eye/target pair is chosen per split-screen cell. */
void port_Collision_ProbeLineOfSight(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    u32 ret = 0;
    do {
        const u32 tgt = g_u32(ctx, self + LOS_TARGET);
        if (tgt == 0) break;
        const u32 q = guest_call(ctx, PSO3_Object_GetAt44C, tgt);                         /* Object_GetAt44C */
        const u32 pos = guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, g_u32(ctx, self + LOS_TARGET));   /* GetPosPtr */
        sc_stfs(ctx, sp + STK_LOS_DELTA, sc_fsubs(sc_lfs(ctx, pos + 0), sc_lfs(ctx, q + 0)));
        sc_stfs(ctx, sp + STK_LOS_DELTA + 4, sc_fsubs(sc_lfs(ctx, pos + 4), sc_lfs(ctx, q + 4)));
        sc_stfs(ctx, sp + STK_LOS_DELTA + 8, sc_fsubs(sc_lfs(ctx, pos + 8), sc_lfs(ctx, q + 8)));
        guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_LOS_DELTA);                        /* Nj_Vec3_Length */
        f64 scale = ctx->fpr[1];                                        /* f31 */
        if (!(scale < sc_lfs(ctx, CP_ONE_7E68))) {
            scale = sc_fmuls(scale, sc_lfs(ctx, CP_FAR_SCALE));
        } else {
            /* two constant vectors (copied to the frame) rotated through the camera / target yaw */
            g_w32(ctx, sp + STK_LOS_VEC_A, g_u32(ctx, LOS_VEC_A_SRC)); g_w32(ctx, sp + STK_LOS_VEC_A + 4, g_u32(ctx, LOS_VEC_A_SRC + 4));
            g_w32(ctx, sp + STK_LOS_VEC_A + 8, g_u32(ctx, LOS_VEC_A_SRC + 8));
            g_w32(ctx, sp + STK_LOS_VEC_B, g_u32(ctx, LOS_VEC_B_SRC)); g_w32(ctx, sp + STK_LOS_VEC_B + 4, g_u32(ctx, LOS_VEC_B_SRC + 4));
            g_w32(ctx, sp + STK_LOS_VEC_B + 8, g_u32(ctx, LOS_VEC_B_SRC + 8));
            guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
            guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, sc_cam(ctx) + CAMB_YAW));
            guest_call(ctx, K_Nj_CalcPoint, 0, sp + STK_LOS_VEC_A, sp + STK_LOS_VEC_A);
            guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);                            /* Nj_PopMatrixN(1) */
            sc_stfs(ctx, sp + STK_LOS_VEC_A + 4, sc_lfs(ctx, CP_ZERO_7E64));
            guest_call(ctx, K_Nj_PushMatrixFrom, K_NjStackBase);
            guest_call(ctx, K_Nj_RotateY, 0, g_u32(ctx, g_u32(ctx, self + LOS_TARGET) + TGTOBJ_YAW));
            guest_call(ctx, K_Nj_CalcPoint, 0, sp + STK_LOS_VEC_B, sp + STK_LOS_VEC_B);
            guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);
            guest_call(ctx, PSO3_Nj_Vec3_Dot_80387044, sp + STK_LOS_VEC_A, sp + STK_LOS_VEC_B);            /* Nj_Vec3_Dot */
            guest_call(ctx, PSO3_fabsf_80013FE8);                               /* fabsf(dot) */
            if (ctx->fpr[1] > sc_lfs(ctx, CP_DOT_LIMIT))
                scale = sc_lfs(ctx, CP_ZERO_7E64);
            else
                scale = sc_fmuls(scale, sc_lfs(ctx, CP_FAR_SCALE));
        }
        /* eye and target of this player's camera cell */
        u32 eye, tg;
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {                        /* SplitScreen_IsActive */
            const s32 cell = (s32)guest_call(ctx, PSO3_Global_GetSignedHalf5da0);         /* Global_GetSignedHalf5da0 */
            const u32 blk = sc_cam(ctx) + (u32)(cell * CAMB_CELL_STRIDE);
            sc_copyf(ctx, sp + STK_LOS_TGT_Y, blk + CAMB_CELL_TARGET + 4);
            eye = blk + CAMB_CELL_EYE; tg = blk + CAMB_CELL_TARGET;
        } else {
            const u32 blk = sc_cam(ctx);
            sc_copyf(ctx, sp + STK_LOS_TGT_Y, blk + CAMB_TARGET + 4);
            eye = blk + CAMB_EYE; tg = blk + CAMB_TARGET;
        }
        sc_stfs(ctx, sp + STK_LOS_DIR, sc_fsubs(sc_lfs(ctx, eye + 0), sc_lfs(ctx, tg + 0)));
        sc_stfs(ctx, sp + STK_LOS_DIR + 4, sc_fsubs(sc_lfs(ctx, eye + 4), sc_lfs(ctx, tg + 4)));
        sc_stfs(ctx, sp + STK_LOS_DIR + 8, sc_fsubs(sc_lfs(ctx, eye + 8), sc_lfs(ctx, tg + 8)));
        guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_LOS_DIR);                        /* Nj_Vec3_Length */
        if (!(sc_lfs(ctx, CP_ZERO_7E64) == ctx->fpr[1]))
            guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_LOS_DIR);                    /* Nj_Vec3_Normalize */
        const u32 t2 = g_u32(ctx, self + LOS_TARGET);
        const u32 cam = sc_cam(ctx);
        const f64 dx = sc_lfs(ctx, sp + STK_LOS_DIR), dz = sc_lfs(ctx, sp + STK_LOS_DIR + 8);
        sc_stfs(ctx, sp + STK_LOS_END, sc_fmadds(ctx, scale, dx, sc_lfs(ctx, t2 + TGTOBJ_POS_X)));
        sc_stfs(ctx, sp + STK_LOS_END + 8, sc_fmadds(ctx, scale, dz, sc_lfs(ctx, t2 + TGTOBJ_POS_Z)));
        if (cam == 0) break;
        const u32 hit = guest_call(ctx, PSO3_csnVector, eye, sp + STK_LOS_END, COLL_MASK_LOS);   /* csnVector */
        if (hit == 0) break;
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + LOS_POINT, g_u32(ctx, hit + COLLHIT_POINT));         /* Vec3_Copy */
        const f64 k = sc_lfs(ctx, CP_PULLBACK);
        sc_stfs(ctx, self + LOS_POINT, sc_fnmsubs(ctx, k, sc_lfs(ctx, sp + STK_LOS_DIR), sc_lfs(ctx, self + TGTOBJ_YAW)));
        sc_stfs(ctx, self + LOS_POINT + 4, sc_fnmsubs(ctx, k, sc_lfs(ctx, sp + STK_LOS_DIR + 4), sc_lfs(ctx, self + LOS_POINT + 4)));
        sc_stfs(ctx, self + LOS_POINT + 8, sc_fnmsubs(ctx, k, sc_lfs(ctx, sp + STK_LOS_DIR + 8), sc_lfs(ctx, self + LOS_POINT + 8)));
        ret = 1;
    } while (0);
    ctx->gpr[3] = ret;
    port_frame_leave(ctx, 0x60);
}

/* 0x8001EDB0 PSO3_Collision_ProbeFromLocalPlayer (126 instructions): cast a ray (csnVector, mask
 * 0x901) from the camera block (this = r3) eye +0x1A0 toward the target slot (+0x1C8, or in split
 * screen this local player's cell at +0x134 + 12 * index); if it hits, the target becomes
 * hit - dir and the hit flag word (+0x174, or +0x164 + 4 * index) is set to 1; otherwise the target
 * is reset to the plain eye position (+0x178 / cell +0xD4) and the flag cleared. */
void port_Collision_ProbeFromLocalPlayer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 flag, hit;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {                            /* SplitScreen_IsActive */
        const u32 idx = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);                   /* Battle_GetLocalPlayerIndexEx */
        flag = self + idx * 4 + CAMB_CELL_HIT_FLAGS;
        hit = guest_call(ctx, PSO3_csnVector, self + idx * CAMB_CELL_STRIDE + CAMB_CELL_PROBE_TARGET, self + CAMB_PROBE_ORIGIN, COLL_MASK_PROBE);
    } else {
        hit = guest_call(ctx, PSO3_csnVector, self + CAMB_PROBE_TARGET, self + CAMB_PROBE_ORIGIN, COLL_MASK_PROBE);
        flag = self + CAMB_HIT_FLAG;
    }
    if (hit != 0) {
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
            const u32 idx = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);
            const u32 cell = self + idx * CAMB_CELL_STRIDE;
            sc_stfs(ctx, sp + 8, sc_fsubs(sc_lfs(ctx, self + CAMB_PROBE_ORIGIN), sc_lfs(ctx, cell + CAMB_CELL_PROBE_TARGET)));
            sc_stfs(ctx, sp + 0xC, sc_fsubs(sc_lfs(ctx, self + CAMB_PROBE_ORIGIN + 4), sc_lfs(ctx, cell + CAMB_CELL_PROBE_TARGET + 4)));
            sc_stfs(ctx, sp + 0x10, sc_fsubs(sc_lfs(ctx, self + CAMB_PROBE_ORIGIN + 8), sc_lfs(ctx, cell + CAMB_CELL_PROBE_TARGET + 8)));
        } else {
            sc_stfs(ctx, sp + 8, sc_fsubs(sc_lfs(ctx, self + CAMB_PROBE_ORIGIN), sc_lfs(ctx, self + CAMB_PROBE_TARGET)));
            sc_stfs(ctx, sp + 0xC, sc_fsubs(sc_lfs(ctx, self + CAMB_PROBE_ORIGIN + 4), sc_lfs(ctx, self + CAMB_PROBE_TARGET + 4)));
            sc_stfs(ctx, sp + 0x10, sc_fsubs(sc_lfs(ctx, self + CAMB_PROBE_ORIGIN + 8), sc_lfs(ctx, self + CAMB_PROBE_TARGET + 8)));
        }
        guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + 8);                           /* Nj_Vec3_Length */
        if (!(sc_lfs(ctx, CP_ZERO_7E40) == ctx->fpr[1]))
            guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + 8);                       /* Nj_Vec3_Normalize */
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
            const u32 idx = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);
            const u32 cell = self + idx * CAMB_CELL_STRIDE;
            sc_stfs(ctx, cell + CAMB_CELL_PROBE_TARGET, sc_fsubs(sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + 0), sc_lfs(ctx, sp + 8)));
            sc_stfs(ctx, cell + CAMB_CELL_PROBE_TARGET + 4, sc_fsubs(sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + 4), sc_lfs(ctx, sp + 0xC)));
            sc_stfs(ctx, cell + CAMB_CELL_PROBE_TARGET + 8, sc_fsubs(sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + 8), sc_lfs(ctx, sp + 0x10)));
        } else {
            sc_stfs(ctx, self + CAMB_PROBE_TARGET, sc_fsubs(sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + 0), sc_lfs(ctx, sp + 8)));
            sc_stfs(ctx, self + CAMB_PROBE_TARGET + 4, sc_fsubs(sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + 4), sc_lfs(ctx, sp + 0xC)));
            sc_stfs(ctx, self + CAMB_PROBE_TARGET + 8, sc_fsubs(sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + 8), sc_lfs(ctx, sp + 0x10)));
        }
        g_w32(ctx, flag, 1);
    } else {
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
            const u32 idx = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);
            const u32 cell = self + idx * CAMB_CELL_STRIDE;
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, cell + CAMB_CELL_PROBE_TARGET, cell + CAMB_CELL_EYE);    /* Vec3_Copy(dst, src) */
        } else {
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAMB_PROBE_TARGET, self + CAMB_EYE);
        }
        g_w32(ctx, flag, 0);
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x8001EFA8 PSO3_Collision_ProbeFromLocalPlayerAlt (105 instructions): when this cell's hit flag
 * (+0x174 or +0x164 + 4 * index) is set, ray-cast from the eye (+0x178 / cell +0xD4) to the target
 * (+0x184 / cell +0x104); on a hit, pull the eye to the hit point and put the target at
 * eye + (hit record +0xC..+0x14). r3 = camera block. */
void port_Collision_ProbeFromLocalPlayerAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 idx = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);                       /* Battle_GetLocalPlayerIndexEx */
    u32 flag;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) flag = self + idx * 4 + CAMB_CELL_HIT_FLAGS; else flag = self + CAMB_HIT_FLAG;
    if (g_s32(ctx, flag) == 0) return;
    u32 hit;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0)
        hit = guest_call(ctx, PSO3_csnVector, self + idx * CAMB_CELL_STRIDE + CAMB_CELL_TARGET, self + idx * CAMB_CELL_STRIDE + CAMB_CELL_EYE, COLL_MASK_PROBE);
    else
        hit = guest_call(ctx, PSO3_csnVector, self + CAMB_TARGET, self + CAMB_EYE, COLL_MASK_PROBE);
    if (hit == 0) return;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        const u32 cell = self + idx * CAMB_CELL_STRIDE;
        sc_copyf(ctx, cell + CAMB_CELL_EYE, g_u32(ctx, hit + COLLHIT_POINT) + 0);
        sc_copyf(ctx, cell + CAMB_CELL_EYE + 4, g_u32(ctx, hit + COLLHIT_POINT) + 4);
        sc_copyf(ctx, cell + CAMB_CELL_EYE + 8, g_u32(ctx, hit + COLLHIT_POINT) + 8);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + CAMB_EYE, cell + CAMB_CELL_EYE);
    } else {
        sc_copyf(ctx, self + CAMB_EYE, g_u32(ctx, hit + COLLHIT_POINT) + 0);
        sc_copyf(ctx, self + CAMB_EYE + 4, g_u32(ctx, hit + COLLHIT_POINT) + 4);
        sc_copyf(ctx, self + CAMB_EYE + 8, g_u32(ctx, hit + COLLHIT_POINT) + 8);
    }
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
        const u32 cell = self + idx * CAMB_CELL_STRIDE;
        sc_stfs(ctx, cell + CAMB_CELL_PROBE_TARGET, sc_fadds(sc_lfs(ctx, cell + CAMB_CELL_EYE), sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + COLLHIT_NORMAL)));
        sc_stfs(ctx, cell + CAMB_CELL_PROBE_TARGET + 4, sc_fadds(sc_lfs(ctx, cell + CAMB_CELL_EYE + 4), sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + COLLHIT_NORMAL + 4)));
        sc_stfs(ctx, cell + CAMB_CELL_PROBE_TARGET + 8, sc_fadds(sc_lfs(ctx, cell + CAMB_CELL_EYE + 8), sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + COLLHIT_NORMAL + 8)));
    } else {
        sc_stfs(ctx, self + CAMB_PROBE_TARGET, sc_fadds(sc_lfs(ctx, self + CAMB_EYE), sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + COLLHIT_NORMAL)));
        sc_stfs(ctx, self + CAMB_PROBE_TARGET + 4, sc_fadds(sc_lfs(ctx, self + CAMB_EYE + 4), sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + COLLHIT_NORMAL + 4)));
        sc_stfs(ctx, self + CAMB_PROBE_TARGET + 8, sc_fadds(sc_lfs(ctx, self + CAMB_EYE + 8), sc_lfs(ctx, g_u32(ctx, hit + COLLHIT_POINT) + COLLHIT_NORMAL + 8)));
    }
}

/* 0x800225A8 PSO3_AbsDiffFloat (35 instructions): r3 = float* a, r4 = float* b, f1 = limit.
 * Let d = |*a - *b|. When d > k * d * limit (k from the float pool) the value moves toward b by a
 * clamped step through fabsf_ThunkB(a, b, a, step) and 0 is returned; otherwise *a = *b and 1 is
 * returned. */
void port_AbsDiffFloat(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    const f64 limit = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    sc_setf(ctx, 1, sc_fsubs(sc_lfs(ctx, a), sc_lfs(ctx, b)));
    guest_call(ctx, PSO3_fabsf_80013FE8);                                   /* fabsf */
    const f64 d = ctx->fpr[1];
    const f64 thr = sc_fmuls(sc_fmuls(sc_lfs(ctx, CP_STEP_RATE), d), limit);
    if (d > thr) {
        sc_setf(ctx, 1, thr);
        guest_call(ctx, PSO3_fabsf_ThunkB, a, b, a);
        ctx->gpr[3] = 0;
    } else {
        sc_stfs(ctx, a, sc_lfs(ctx, b));
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x20);
}

/* 0x80022634 PSO3_fabsf_ThunkB (39 instructions): r3 = float* a, r4 = float* b, r5 = float* out,
 * f1 = step. Moves a toward b by at most `step` and writes the result to *out: when |a - b| equals
 * the pool constant or is <= step, *out = *b; otherwise *out = a + step (a < b) or a - step. */
void port_fabsf_ThunkB(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], out = ctx->gpr[5];
    const f64 step = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    sc_setf(ctx, 1, sc_fsubs(sc_lfs(ctx, a), sc_lfs(ctx, b)));
    guest_call(ctx, PSO3_fabsf_80013FE8);                                   /* fabsf */
    const f64 d = ctx->fpr[1];
    const f64 c = sc_lfs(ctx, CP_ZERO_7DA4);
    if (c == d || d <= step) {
        sc_stfs(ctx, out, sc_lfs(ctx, b));
    } else {
        const f64 av = sc_lfs(ctx, a), bv = sc_lfs(ctx, b);
        if (av < bv) sc_stfs(ctx, out, sc_fadds(av, step));
        else sc_stfs(ctx, out, sc_fsubs(av, step));
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x800226D0 PSO3_AngleAndDistC (41 instructions): r3 = Vec3* v, r4 = int* out_pitch, r5 = int* out_yaw.
 * *r5 = trunc(K * atan2f(-v.x, -v.z)) (a 16-bit game angle: K is the double at 0x803E7058), and
 * *r4 = trunc(K * atan2f(v.y, sqrtf(v.x^2 + v.z^2))). */
void port_AngleAndDistC(CPUState* ctx) {
    const u32 v = ctx->gpr[3], out_pitch = ctx->gpr[4], out_yaw = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x30);
    sc_setf(ctx, 1, -sc_lfs(ctx, v + 0));
    sc_setf(ctx, 2, -sc_lfs(ctx, v + 8));
    guest_call(ctx, PSO3_atan2f_8001594C);                                   /* atan2f(f1, f2) */
    g_w32(ctx, out_yaw, sc_ctiwz(ctx, sc_lfd(ctx, ANGLE_UNITS_K) * ctx->fpr[1], sp + 8));
    const f64 x = sc_lfs(ctx, v + 0), z = sc_lfs(ctx, v + 8);
    sc_setf(ctx, 1, sc_fadds(sc_fmuls(x, x), sc_fmuls(z, z)));
    guest_call(ctx, PSO3_sqrtf_80015100);                                   /* sqrtf */
    sc_setf(ctx, 2, ctx->fpr[1]);
    sc_setf(ctx, 1, sc_lfs(ctx, v + 4));
    guest_call(ctx, PSO3_atan2f_8001594C);                                   /* atan2f */
    g_w32(ctx, out_pitch, sc_ctiwz(ctx, sc_lfd(ctx, ANGLE_UNITS_K) * ctx->fpr[1], sp + 0x10));
    ctx->gpr[3] = 0x803E0000u;
    port_frame_leave(ctx, 0x30);
}

/* 0x80022774 PSO3_Vec3_ApproachFraction (55 instructions): r3 = Vec3* cur, r4 = Vec3* target,
 * f1 = fraction. Let len = |cur - target|, step = k * len * fraction. When len > step the cur vector
 * moves toward the target by step (Vec3_MoveTowards(cur, target, cur, step); step becomes a pool
 * constant when it is >= the double at 0x803E7060); returns 0. Otherwise *target = *cur (the
 * target is overwritten) and 1 is returned. */
void port_Vec3_ApproachFraction(CPUState* ctx) {
    const u32 cur = ctx->gpr[3], tgt = ctx->gpr[4];
    const f64 fraction = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x30);
    sc_stfs(ctx, sp + 8, sc_fsubs(sc_lfs(ctx, cur + 0), sc_lfs(ctx, tgt + 0)));
    sc_stfs(ctx, sp + 0xC, sc_fsubs(sc_lfs(ctx, cur + 4), sc_lfs(ctx, tgt + 4)));
    sc_stfs(ctx, sp + 0x10, sc_fsubs(sc_lfs(ctx, cur + 8), sc_lfs(ctx, tgt + 8)));
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + 8);                           /* Nj_Vec3_Length */
    const f64 len = ctx->fpr[1];
    f64 step = sc_fmuls(sc_fmuls(sc_lfs(ctx, CP_STEP_RATE), len), fraction);
    if (len > step) {
        if (step >= sc_lfd(ctx, APPROACH_LIMIT_F64)) step = sc_lfs(ctx, CP_STEP_MAX);
        sc_setf(ctx, 1, step);
        guest_call(ctx, PSO3_Vec3_MoveTowards_8009F624, cur, tgt, cur);                /* Vec3_MoveTowards */
        ctx->gpr[3] = 0;
    } else {
        sc_copyf(ctx, tgt + 0, cur + 0);
        sc_copyf(ctx, tgt + 4, cur + 4);
        sc_copyf(ctx, tgt + 8, cur + 8);
        ctx->gpr[3] = 1;
    }
    port_frame_leave(ctx, 0x30);
}

/* 0x800273EC PSO3_Geometry_SegmentDistanceTest (37 instructions): r3 = Vec3* p, r4 = Vec3* a (segment
 * start), r5 = Vec3* b (segment end), r6 = Vec3* dir (b - a, xz used), f1 = radius, f2 = |dir|^2,
 * f3 = 1 / |dir|^2. In the xz plane: squared distance from p to the segment (to a when the
 * projection is <= 0, to b when it is >= |dir|^2, else to the foot point); returns 1 when that is
 * <= radius^2, else 0. Pure float work, no memory writes. */
void port_Geometry_SegmentDistanceTest(CPUState* ctx) {
    const u32 p = ctx->gpr[3], a = ctx->gpr[4], b = ctx->gpr[5], d = ctx->gpr[6];
    const f64 radius = ctx->fpr[1], len2 = ctx->fpr[2], inv_len2 = ctx->fpr[3];
    const f64 pz = sc_lfs(ctx, p + 8), px = sc_lfs(ctx, p + 0);
    const f64 dz = sc_fsubs(pz, sc_lfs(ctx, a + 8));              /* f6 */
    const f64 dx = sc_fsubs(px, sc_lfs(ctx, a + 0));              /* f5 */
    const f64 sz = sc_lfs(ctx, d + 8), sx = sc_lfs(ctx, d + 0);   /* f10 / f9 */
    const f64 proj = sc_fmadds(ctx, sx, dx, sc_fmuls(sz, dz));    /* f4 */
    const f64 zero = sc_lfs(ctx, CP_ZERO_7CE8);
    f64 dist2;
    if (!(proj > zero)) {
        dist2 = sc_fmadds(ctx, dx, dx, sc_fmuls(dz, dz));
    } else if (proj >= len2) {
        const f64 ez = sc_fsubs(sc_lfs(ctx, b + 8), pz);
        const f64 ex = sc_fsubs(sc_lfs(ctx, b + 0), px);
        dist2 = sc_fmadds(ctx, ex, ex, sc_fmuls(ez, ez));
    } else {
        const f64 t = sc_fmuls(proj, inv_len2);
        const f64 fz = sc_fnmsubs(ctx, t, sz, dz);
        const f64 fx = sc_fnmsubs(ctx, t, sx, dx);
        dist2 = sc_fmadds(ctx, fx, fx, sc_fmuls(fz, fz));
    }
    const f64 r2 = sc_fmuls(radius, radius);
    ctx->gpr[3] = (dist2 <= r2) ? 1u : 0u;
}

/* 0x800279D0 PSO3_Collision_RayTriangleFromVec3 (52 instructions): r3 = Vec3* a, r4 = Vec3* b,
 * r5 = float/ray parameter, r6 = pointer to a NULL-terminated list of mesh records. Resets the hit
 * result record (0x80496F58: first word = 0; its second word is mirrored to r13-0x5D44, and the
 * constant at r13-0x5D4C is set), computes sp+8 = a - b, and runs Collision_RayTriangle on every
 * triangle (0x24 bytes each) of every mesh. Returns the first word of the hit record. */
void port_Collision_RayTriangleFromVec3(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    u32 list = ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x40);
    guest_call(ctx, PSO3_Stub_Nop_FM);                                /* Stub_Nop_FM */
    g_w32(ctx, G_COLL_FOUND_PTR, COLL_HIT_RECORD);
    const f64 k = sc_lfs(ctx, CP_RAY_T_INIT);
    g_w32(ctx, COLL_HIT_RECORD, 0);
    g_w32(ctx, G_COLL_RESULT_PTR, g_u32(ctx, g_u32(ctx, G_COLL_FOUND_PTR) + 4));
    sc_stfs(ctx, G_COLL_CLOSEST_T, k);
    guest_call(ctx, PSO3_Vec3_Sub_8009FA50, a, b, sp + 8);                  /* Vec3_Sub(a, b, &tmp) */
    for (;;) {
        const u32 entry = g_u32(ctx, list);
        if (entry == 0) break;
        const u32 mesh = g_u32(ctx, entry);
        const s32 count = (s32)g_u32(ctx, mesh + COLLGRP_COUNT);
        u32 tri = g_u32(ctx, mesh + COLLGRP_TRIS);
        const u32 extra = g_u32(ctx, mesh + COLLGRP_VERTS);
        for (s32 i = 0; i < count; i++) {
            guest_call(ctx, PSO3_Collision_RayTriangle, a, sp + 8, c, tri, extra, 0);   /* Collision_RayTriangle */
            tri += COLLTRI_SIZE;
        }
        list += 4;
    }
    ctx->gpr[3] = g_u32(ctx, g_u32(ctx, G_COLL_FOUND_PTR));
    port_frame_leave(ctx, 0x40);
}

/* 0x8002840C PSO3_Vec3_DistanceToGlobal58B8 (102 instructions): r3 = Vec3* a, r4 = Vec3* b,
 * r5 = flag mask. Gathers every object of the global list (GetGlobal58B8 -> Object_GetAt1c, a
 * NULL-terminated pointer array) whose flag word (+0x14) matches the mask and whose bounding circle
 * (centre +4 / +0xC xz, radius +0x10) can touch the segment a..b (squared-distance prefilter, then
 * Geometry_SegmentDistanceTest), and stores up to 0x100 of them in the table 0x80496B58 (NULL
 * terminated). Also leaves the last centre delta at 0x804A0680 / 0x804A0688. Returns the table's
 * first entry. */
void port_Vec3_DistanceToGlobal58B8(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], mask = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x70);
    s32 count = 0;
    guest_call(ctx, PSO3_GetGlobal58B8);                                /* GetGlobal58B8 */
    u32 list = guest_call(ctx, PSO3_Object_GetAt1c);                     /* Object_GetAt1c(global) */
    u32 out = COLL_CANDIDATES;
    guest_call(ctx, PSO3_Vec3_Sub_8009FA50, a, b, sp + 8);                  /* Vec3_Sub(a, b, &d) */
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + 8);                        /* Nj_Vec3_Length */
    const f64 len = ctx->fpr[1];                                 /* f31 */
    f64 len2 = sc_fadds(sc_fmuls(sc_lfs(ctx, sp + 8), sc_lfs(ctx, sp + 8)),
                        sc_fmuls(sc_lfs(ctx, sp + 0x10), sc_lfs(ctx, sp + 0x10)));   /* f30 */
    if (sc_lfs(ctx, CP_ZERO_7CE8) == len2) len2 = sc_lfs(ctx, CP_MIN_LEN2);
    const f64 inv_len2 = sc_fdivs(sc_lfs(ctx, CP_ONE_7CCC), len2);                  /* f29 */
    sc_setf(ctx, 1, len2);
    guest_call(ctx, PSO3_sqrtf_80015100);                                /* sqrtf (result unused) */
    for (;;) {
        const u32 obj = g_u32(ctx, list);
        list += 4;
        if (obj == 0) break;
        if ((g_u32(ctx, obj + COLLOBJ_FLAGS) & mask) == 0) continue;
        const f64 dx = sc_fsubs(sc_lfs(ctx, obj + COLLOBJ_CENTRE_X), sc_lfs(ctx, a + 0));
        sc_stfs(ctx, G_COLL_SCRATCH, dx);
        const f64 dz = sc_fsubs(sc_lfs(ctx, obj + COLLOBJ_CENTRE_Z), sc_lfs(ctx, a + 8));
        sc_stfs(ctx, COLL_CENTRE_DZ, dz);
        const f64 radius = sc_lfs(ctx, obj + COLLOBJ_RADIUS);
        const f64 sum = sc_fadds(sc_fmuls(dx, dx), sc_fmuls(dz, dz));
        const f64 reach = sc_fadds(len, radius);
        const f64 reach2 = sc_fmuls(reach, reach);
        if (!(sum <= reach2)) continue;
        sc_setf(ctx, 1, radius);
        sc_setf(ctx, 2, len2);
        sc_setf(ctx, 3, inv_len2);
        if (guest_call(ctx, PSO3_Geometry_SegmentDistanceTest, obj + COLLOBJ_CENTRE_X, a, b, sp + 8) == 0) continue;
        count++;
        if (count >= COLL_MAX_CANDIDATES) break;
        g_w32(ctx, out, obj);
        out += 4;
    }
    g_w32(ctx, out, 0);
    guest_call(ctx, PSO3_Stub_Nop_FQ, COLL_CANDIDATES);                   /* Stub_Nop_FQ */
    ctx->gpr[3] = g_u32(ctx, COLL_CANDIDATES);
    port_frame_leave(ctx, 0x70);
}

/* 0x800288AC PSO3_csnVector (37 instructions): r3 = Vec3* a, r4 = Vec3* b, r5 = flag mask. Casts the
 * segment a..b against the collision objects: the object prefilter (DistanceToGlobal58B8) and, when
 * any object passed, RayTriangleFromVec3 into the table 0x80496B58. Returns the hit record
 * 0x80496F58 when something was hit, else 0. */
void port_csnVector(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], mask = ctx->gpr[5];
    u32 ret = COLL_HIT_RECORD;
    guest_call(ctx, PSO3_Stub_Nop_FO);                                /* Stub_Nop_FO */
    if (guest_call(ctx, PSO3_Vec3_DistanceToGlobal58B8, a, b, mask) == 0) {
        ret = 0;
    } else if (guest_call(ctx, PSO3_Collision_RayTriangleFromVec3, a, b, mask, COLL_CANDIDATES) == 0) {
        ret = 0;
    }
    guest_call(ctx, PSO3_Stub_Nop_FP, CSN_DONE_TOKEN);                   /* Stub_Nop_FP */
    ctx->gpr[3] = ret;
}

/* 0x80028E0C PSO3_Nop_Thunk15ViaThunk2 / 0x80028E3C PSO3_Nop_Thunk15_Thunk / 0x80028E6C
 * PSO3_Nop_Thunk15 (12 instructions each): chain of three thunks ending in the empty function
 * 0x80026208; each returns its argument (r3). */
void port_Nop_Thunk15ViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_Nop_Thunk15_Thunk, self);
    ctx->gpr[3] = self;
}

void port_Nop_Thunk15_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_Nop_Thunk15, self);
    ctx->gpr[3] = self;
}

void port_Nop_Thunk15(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_Nop_80026208, self);
    ctx->gpr[3] = self;
}

/* 0x8004CE3C PSO3_Blob_DecryptDecompressAlt (36 instructions): r3 = blob (word 0 = decompressed
 * size, word 4 = key, data from +8), r4 = blob size, r5 = pointer receiving the decompressed
 * size (may be 0). Allocates the output (SysAlloc2), decrypts the data with a V2 cipher keyed with
 * the blob key, PRS-decompresses it into the output and returns it (0 when the allocation
 * failed). */
void port_Blob_DecryptDecompressAlt(CPUState* ctx) {
    const u32 blob = ctx->gpr[3], size = ctx->gpr[4], out_size = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x110);
    const u32 unpacked = g_u32(ctx, blob + 0), key = g_u32(ctx, blob + 4);
    const u32 buf = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, unpacked);             /* SysAlloc2 */
    if (buf == 0) {
        ctx->gpr[3] = 0;
    } else {
        guest_call(ctx, PSO3_V2Crypt_InitZero, sp + 8);                           /* V2Crypt_InitZero */
        guest_call(ctx, PSO3_V2Crypt_Init, sp + 8, key);                      /* V2Crypt_Init */
        guest_call(ctx, PSO3_V2Crypt_Crypt, sp + 8, blob + 8, size - 8);       /* V2Crypt_Crypt */
        guest_call(ctx, PSO3_PRS_Decompress, blob + 8, buf);                    /* PRS_Decompress */
        if (out_size != 0) g_w32(ctx, out_size, unpacked);
        ctx->gpr[3] = buf;
    }
    port_frame_leave(ctx, 0x110);
}

/* PSO3_Vec3_MoveTowards (original: 0x8009F624, 76 instructions, frame 0x50).
 * Moves a point towards a target by at most `step`: out = target when the distance is <= step (or
 * exactly 0.0), else out = pos + normalise(target - pos) * step.
 * Args: r3 = current position (3 floats), r4 = target (3 floats), r5 = out (3 floats),
 * f1 = step. Result f1 = the remaining distance before the move (0.0 constant when snapped).
 * The difference vector lives in the frame at sp+8 (the Nj vector functions read it there). */
void port_Vec3_MoveTowards(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], target = ctx->gpr[4], out = ctx->gpr[5];
    const f64 step = ctx->fpr[1];
    const u32 sp = port_frame_enter(ctx, 0x50);
    const u32 v = sp + 8;
    for (u32 i = 0; i < 3; i++) {
        const f64 d = (f64)g_f32(ctx, target + 4 * i) - (f64)g_f32(ctx, pos + 4 * i);
        scrb_wf32(ctx, v + 4 * i, (float)d);
    }
    guest_call(ctx, K_scrb_Nj_Vec3_Length, v);
    const f64 len = ctx->fpr[1];
    const float zero = g_f32(ctx, GUEST_R2 - 0x6E20);
    if (len <= step || (f64)zero == len) {
        for (u32 i = 0; i < 3; i++) g_w32(ctx, out + 4 * i, g_u32(ctx, target + 4 * i));
        scrb_setf(ctx, 1, zero);
    } else {
        guest_call(ctx, K_scrb_Nj_Vec3_Normalize, v);
        float scaled[3], moved[3];
        for (u32 i = 0; i < 3; i++) scaled[i] = (float)((f64)g_f32(ctx, v + 4 * i) * step);
        for (u32 i = 0; i < 3; i++) moved[i] = (float)((f64)scaled[i] + (f64)g_f32(ctx, pos + 4 * i));
        for (u32 i = 0; i < 3; i++) scrb_wf32(ctx, v + 4 * i, scaled[i]);
        for (u32 i = 0; i < 3; i++) scrb_wf32(ctx, v + 4 * i, moved[i]);
        for (u32 i = 0; i < 3; i++) scrb_wf32(ctx, out + 4 * i, moved[i]);
        ctx->fpr[1] = len;
        ctx->ps1[1] = len;
    }
    port_frame_leave(ctx, 0x50);
}

/* PSO3_GetCalendarTime (original: 0x800FB610, 31 instructions, frame 0x40).
 * Fills a 9-byte time record at r3 from the console clock: u16 year, month (1..12), day, hour,
 * minute, second, weekday, 0. Result r3 = 1. */
void port_GetCalendarTime(CPUState* ctx) {
    const u32 out = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 hi = guest_call(ctx, SDK_OSGetTime);
    const u32 lo = ctx->gpr[4];
    guest_call(ctx, SDK___OSTimeToCalendar, hi, lo, sp + 8);
    g_w16(ctx, out, g_u32(ctx, sp + 0x1C));
    g_w8(ctx, out + 2, g_u32(ctx, sp + 0x18) + 1);
    g_w8(ctx, out + 3, g_u32(ctx, sp + 0x14));
    g_w8(ctx, out + 4, g_u32(ctx, sp + 0x10));
    g_w8(ctx, out + 5, g_u32(ctx, sp + 0xC));
    g_w8(ctx, out + 6, g_u32(ctx, sp + 8));
    g_w8(ctx, out + 7, g_u32(ctx, sp + 0x20));
    g_w8(ctx, out + 8, 0);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_ByteSwap16InPlace (original: 0x800FC900, 3 instructions, leaf). Args: r3 = address. */
void port_ByteSwap16InPlace(CPUState* ctx) {
    const u32 p = ctx->gpr[3], v = g_u16(ctx, p);
    g_w16(ctx, p, ((v & 0xFF) << 8) | (v >> 8));
    ctx->gpr[4] = v;
}

/* PSO3_ByteSwap32InPlace (original: 0x800FC90C, 3 instructions, leaf). Args: r3 = address. */
void port_ByteSwap32InPlace(CPUState* ctx) {
    const u32 p = ctx->gpr[3], v = g_u32(ctx, p);
    g_w32(ctx, p, (v << 24) | ((v & 0xFF00) << 8) | ((v >> 8) & 0xFF00) | (v >> 24));
    ctx->gpr[4] = v;
}

/* PvmHeader fields (named in readability round 3). */
enum {
    PVMH_TEXTURE_COUNT = 0xA,   /* u16 texture count of the PVM header (after swap) */
};

/* PSO3_ByteSwap32And16Alt10 (original: 0x800FD534, 27 instructions, frame 0x10).
 * Reads a 8-byte header from the byte stream at r3 into the record r4: 4 raw bytes (+0), a
 * little-endian u32 (+4), two big-endian u16 (+8, +0xA); the u32 and the two u16 are then
 * byte-swapped in place. The stream cursor is SMALL_DATA(-0x5528). Args: r3 = stream, r4 = record.
 * Result r3 = the u16 at +0xA. */
void port_ByteSwap32And16Alt10(CPUState* ctx) {
    const u32 stream = ctx->gpr[3], rec = ctx->gpr[4];
    g_w32(ctx, G_NJ_STREAM_CURSOR, stream);
    guest_call(ctx, PSO3_Nj_MemCopyViaThunk, rec, 4);                            /* copy 4 bytes, advance */
    g_w32(ctx, rec + 4, guest_call(ctx, PSO3_Stream_ReadU32LE));               /* ReadU32LE */
    g_w16(ctx, rec + 8, guest_call(ctx, PSO3_Stream_ReadU16BE));               /* ReadU16BE */
    g_w16(ctx, rec + PVMH_TEXTURE_COUNT, guest_call(ctx, PSO3_Stream_ReadU16BE));
    guest_call(ctx, PSO3_ByteSwap32InPlace, rec + 4);
    guest_call(ctx, PSO3_ByteSwap16InPlace, rec + 8);
    guest_call(ctx, PSO3_ByteSwap16InPlace, rec + PVMH_TEXTURE_COUNT);
    ctx->gpr[3] = g_u16(ctx, rec + PVMH_TEXTURE_COUNT);
}

/* PSO3_Nop_Thunk15_Thunk2 (original: 0x8011B884, 12 ins).
 * Calls PSO3_Nop_Thunk15 (0x80028E6C) on this and returns this. */
void port_Nop_Thunk15_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    guest_call(ctx, PSO3_Nop_Thunk15, self);
    ctx->gpr[3] = self;
}

/* PSO3_Rand_Skip (original: 0x8014A20C, 16 ins).
 * Calls rand() (0x80346500) (r3 & 0x1F) times, discarding the values - used to mix a clock field into
 * the random sequence. Arg r3. Returns the last rand() value (r3 unchanged when 0 calls). */
void port_Rand_Skip(CPUState* ctx) {
    const s32 count = (s32)(ctx->gpr[3] & 0x1Fu);
    u32 result = ctx->gpr[3];
    for (s32 i = 0; i < count; i++)
        result = guest_call(ctx, SDK_rand);
    ctx->gpr[3] = result;
}

/* PSO3_BitsToFloat(bits) (original: 0x8009F508): f1 = the bits as a float */
void port_BitsToFloat(CPUState* ctx) {
    const u32 f = ctx->gpr[1] - 0x10;
    mem_write32(ctx, f, ctx->gpr[1]);
    mem_write32(ctx, f + 8, ctx->gpr[3]);
    R_LFS(1, f + 8);
}

/* PSO3_Math_FloatBits(f1) (original: 0x8009F4F4): r3 = the float's bits */
void port_Math_FloatBits(CPUState* ctx) {
    const u32 f = ctx->gpr[1] - 0x10;
    mem_write32(ctx, f, ctx->gpr[1]);
    R_STFS(1, f + 8);
    ctx->gpr[3] = rd(ctx, f + 8);
}
