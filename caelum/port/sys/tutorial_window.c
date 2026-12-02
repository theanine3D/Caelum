/* Batch90 readable ports: 2026-11-10 recordings audit (rendering) (pso_ep3_ports_batch90.md). */
#include "port.h"
static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static void a90_g1_fnmsubs(CPUState* c, unsigned dest, unsigned a, unsigned cc, unsigned b) {
    double value;
    if (ppc_fma(c, c->fpr[a], c->fpr[cc], c->fpr[b], true, true, true, &value)) set_fpr(c, dest, value);
}

/* helper from draft 3 */
static u32 a90_g3_cvt(CPUState* c, unsigned fd, double v, u32 at) {
    u64 bits;
    if (ppc_fctiw(c, v, true, &bits)) { union { u64 u; double d; } x = { bits }; c->fpr[fd] = x.d; }
    union { double d; u64 u; } o = { c->fpr[fd] };
    g_w32(c, at, (u32)(o.u >> 32));
    g_w32(c, at + 4, (u32)o.u);
    return g_u32(c, at + 4);
}

/* helper from draft 4 */
/** fctiwz helper: converts v toward zero, stores the 64-bit result like stfd at addr, returns the low word. */
static u32 a90_g4_fctiw_store(CPUState* c, double v, u32 addr) {
    union {double d; u64 u;} bits = {v};
    u64 converted;
    if (ppc_fctiw(c, v, true, &converted)) bits.u = converted;
    g_w32(c, addr, (u32)(bits.u >> 32)); g_w32(c, addr + 4, (u32)bits.u);
    return (u32)bits.u;
}

/* helper from draft 5 */
static void a90_g5_fog(CPUState* ctx, u32 fn) {
    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) == 0) return;
    if (guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) != 0xC) {
        if (guest_call(ctx, PSO3_Scene_GetCurrentId_802304C4) != 0xD) return;
    }
    guest_call(ctx, fn);
}

/* TTextDrawBuffer (self) and the window row record (arg) it draws against; more fields next to TDB_LINES below. */
enum { TDB_X = 0x0C, TDB_Y = 0x10, TDB_HEIGHT = 0x18,                 /* f32: position and height of the buffer in the row */
       TDBROW_X = 0x10, TDBROW_Y = 0x14, TDBROW_WIDTH = 0x18,         /* row record: f32 position and width */
       TDBROW_FIELD_30 = 0x30, TDBROW_FIELD_38 = 0x38 };               /* row record: s32 (negative = skip the row), f32 */
#define TDB_POOL_FAR (GUEST_R2 - 0x3010)    /* f32 100000.0 */
#define TDB_POOL_ZERO (GUEST_R2 - 0x3008)   /* f32 0.0 */
/* object base class word and the element embedded at +0x1C of a layer / Ae object */
enum { UIOBJ_CLASS_WORD = 0x00, AE_ELEM = 0x1C };

/* helper from draft 5 */
static void a90_g5_line(CPUState* ctx, u32 sp, u32 self, u32 arg, u32 off, u32 strOff, u32 attrOff) {
    const float a = g_f32(ctx, arg + TDBROW_X);
    const float b = g_f32(ctx, self + TDB_X);
    const float c = g_f32(ctx, self + off);
    const float s1 = (float)(a + b);
    const float x = (float)(c + s1);
    set_fpr(ctx, 1, g_f32(ctx, TDB_POOL_FAR));
    set_fpr(ctx, 2, g_f32(ctx, TDB_POOL_ZERO));
    set_fpr(ctx, 3, c); set_fpr(ctx, 0, x);
    write_f32(ctx, sp + 8, x);
    guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + 8, g_u32(ctx, self + strOff), g_u32(ctx, self + attrOff), 0);
}

/* r2-relative constant-pool floats (r2-0x7D98 f32 0.0, r2-0x7D94 f32 40.0, r2-0x7D90 f32 5000.0). */
#define F32_ZERO_POOL (GUEST_R2 - 0x7D98)
#define F32_40_POOL (GUEST_R2 - 0x7D94)
#define F32_5000_POOL (GUEST_R2 - 0x7D90)

/* The camera controller block (G_GAME_CAMERA_OBJ), names as in render/camera.c. */
enum { CAMCTRL_EYE = 0x178, CAMCTRL_TARGET = 0x184, CAMCTRL_PITCH = 0x190, CAMCTRL_YAW = 0x194 };   /* vec3 eye / target, angles */

/* TCameraSpline object fields (self). */
enum { SPLINE_EYE_X = 0x3C, SPLINE_EYE_Y = 0x40, SPLINE_EYE_Z = 0x44,
       SPLINE_TARGET_X = 0x48, SPLINE_TARGET_Y = 0x4C, SPLINE_TARGET_Z = 0x50,
       SPLINE_FOV = 0x54, SPLINE_OFFSET_X = 0x6C, SPLINE_OFFSET_Y = 0x70, SPLINE_OFFSET_Z = 0x74,
       SPLINE_ROT_Y = 0x88, SPLINE_POINTS = 0x90, SPLINE_INFO = 0x94, SPLINE_STATE_FLAGS = 0x9A,
       SPLINE_TIME = 0x9C, SPLINE_SPEED = 0xA0 };

/** 8002290C PSO3_TCameraSpline_UpdateCamera (51 instructions). Builds the eye-to-target delta, calls AngleAndDistC, then the 0x8038499C helper on the camera, and copies the camera vector to 0x80496568. */
void port_TCameraSpline_UpdateCamera(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    write_f32(ctx, sp + 0x14, (float)((double)g_f32(ctx, self + SPLINE_TARGET_X) - (double)g_f32(ctx, self + SPLINE_EYE_X)));
    write_f32(ctx, sp + 0x18, (float)((double)g_f32(ctx, self + SPLINE_TARGET_Y) - (double)g_f32(ctx, self + SPLINE_EYE_Y)));
    set_fpr(ctx, 1, g_f32(ctx, self + SPLINE_TARGET_Z));
    set_fpr(ctx, 0, g_f32(ctx, self + SPLINE_EYE_Z));
    write_f32(ctx, sp + 0x1C, (float)((double)g_f32(ctx, self + SPLINE_TARGET_Z) - (double)g_f32(ctx, self + SPLINE_EYE_Z)));
    guest_call(ctx, PSO3_AngleAndDistC, sp + 0x14, cam + CAMCTRL_PITCH, cam + CAMCTRL_YAW);
    cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    const u32 tbl = 0x803E7068u; /* lis -0x7fc2; addi 0x7068 */
    write_f32(ctx, sp + 0x20, g_f32(ctx, cam + CAMCTRL_TARGET));
    const u32 w0 = g_u32(ctx, tbl);
    write_f32(ctx, sp + 0x24, g_f32(ctx, cam + CAMCTRL_TARGET + 4));
    const u32 w1 = g_u32(ctx, tbl + 4);
    const u32 w2 = g_u32(ctx, tbl + 8);
    write_f32(ctx, sp + 0x28, g_f32(ctx, cam + CAMCTRL_TARGET + 8));
    g_w32(ctx, sp + 8, w0);
    g_w32(ctx, sp + 0xC, w1);
    g_w32(ctx, sp + 0x10, w2);
    guest_call(ctx, 0x8038499Cu, cam + CAMCTRL_EYE, sp + 0x20, sp + 8);
    cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    const u32 dst = G_CAM_LOOK_BLOCK; /* lis -0x7fb7; stfsu 0x6568 */
    write_f32(ctx, dst, g_f32(ctx, cam + CAMCTRL_EYE));
    write_f32(ctx, dst + 4, g_f32(ctx, cam + CAMCTRL_EYE + 4));
    set_fpr(ctx, 0, g_f32(ctx, cam + CAMCTRL_EYE + 8));
    write_f32(ctx, dst + 8, g_f32(ctx, cam + CAMCTRL_EYE + 8));
    ctx->gpr[3] = dst;
    port_frame_leave(ctx, 0x30);
}

/* TObject fields shared by many objects in this file. */
enum { TOBJ_VTABLE = 0x18, TOBJ_FLAGS = 0x1C };

/* Camera controller table / controller / sub-record fields. */
enum { CAMTABLE_CONTROLLER = 0x14,   /* G_CAM_OBJ_TABLE + 0x14: the active camera controller (0 = none) */
       CAMCTRL_SUBRECORD = 0x98,     /* controller -> its embedded camera sub-record */
       CAMREC_FLAGS = 2,             /* sub-record: u16, bit 0 = dirty */
       CAMREC_FLAG_DIRTY = 1 };

/** 80022AC0 PSO3_TCameraCtrl_GetCurrentMode_Thunk (25 instructions). Returns the camera sub-record (obj+0x98) of the controller at 0x80434AD8+0x14, marking it dirty unless the current mode is 5; 0 when there is no controller. */
void port_TCameraCtrl_GetCurrentMode_Thunk(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* the active camera controller, if any */
    const u32 obj = g_u32(ctx, G_CAM_OBJ_TABLE + CAMTABLE_CONTROLLER); /* lis -0x7fbd; addi 0x4ad8 */
    ctx->gpr[3] = obj;
    if (obj == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 rec = obj + CAMCTRL_SUBRECORD;
        ctx->gpr[31] = rec;
        /* ask the controller for its mode; every mode except 5 marks the sub-record dirty */
        const u32 mode = guest_call(ctx, PSO3_TCameraCtrl_GetCurrentMode, obj);
        if ((mode & 0xFFFF) != 5) g_w16(ctx, rec + CAMREC_FLAGS, g_u16(ctx, rec + CAMREC_FLAGS) | CAMREC_FLAG_DIRTY);
        ctx->gpr[3] = rec;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80022B5C PSO3_TCameraSpline_Update (189 instructions). Samples the spline at the current time, sets the camera eye/target (plain, rotated or velocity-blended depending on the spline flags), advances the time and handles the end of the spline (loop to 0 or clamp and mark finished). */
void port_TCameraSpline_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xA0);
    ctx->gpr[31] = self;
    g_w32(ctx, sp + 0x2C, sp + 0x3C);
    g_w32(ctx, sp + 0x30, sp + 0x48);
    g_w32(ctx, sp + 0x34, sp + 0x54);
    g_w32(ctx, sp + 0x38, sp + 0x58);
    set_fpr(ctx, 1, g_f32(ctx, self + SPLINE_TIME));
    guest_call(ctx, 0x80384DA8u, sp + 0x64, g_u32(ctx, self + SPLINE_POINTS), sp + 0x2C);
    g_w32(ctx, self + SPLINE_FOV, g_u32(ctx, G_CAMERA_SPLINE_FOV_DEFAULT));
    guest_call(ctx, PSO3_Global_SetFieldAndBit2, 0x8F);
    const u32 flags = g_u32(ctx, g_u32(ctx, self + SPLINE_INFO) + 4);
    ctx->gpr[3] = flags;
    if (flags & 4) {
        if (flags & 0x80) {
            g_w32(ctx, self + SPLINE_FOV, 0x36C1);
            set_fpr(ctx, 1, g_f32(ctx, F32_ZERO_POOL));
            set_fpr(ctx, 2, g_f32(ctx, sp + 0x48));
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x50));
            write_f32(ctx, sp + 0x20, ctx->fpr[2]);
            write_f32(ctx, sp + 0x24, ctx->fpr[1]);
            write_f32(ctx, sp + 0x28, ctx->fpr[0]);
            guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + 0x20);
            set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_POOL));
            if (!(ctx->fpr[1] == ctx->fpr[0])) guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + 0x20);
            set_fpr(ctx, 2, g_f32(ctx, F32_40_POOL));
            set_fpr(ctx, 1, g_f32(ctx, sp + 0x20));
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x3C));
            a90_g1_fnmsubs(ctx, 0, 2, 1, 0);
            write_f32(ctx, self + SPLINE_EYE_X, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x40));
            write_f32(ctx, self + SPLINE_EYE_Y, ctx->fpr[0]);
            set_fpr(ctx, 1, g_f32(ctx, sp + 0x28));
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x44));
            a90_g1_fnmsubs(ctx, 0, 2, 1, 0);
            write_f32(ctx, self + SPLINE_EYE_Z, ctx->fpr[0]);
            set_fpr(ctx, 1, g_f32(ctx, sp + 0x48));
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x3C));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, self + SPLINE_TARGET_X, ctx->fpr[0]);
            set_fpr(ctx, 1, g_f32(ctx, sp + 0x4C));
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x40));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, self + SPLINE_TARGET_Y, ctx->fpr[0]);
            set_fpr(ctx, 1, g_f32(ctx, sp + 0x50));
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x44));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, self + SPLINE_TARGET_Z, ctx->fpr[0]);
        } else {
            write_f32(ctx, self + SPLINE_EYE_X, g_f32(ctx, sp + 0x3C));
            write_f32(ctx, self + SPLINE_EYE_Y, g_f32(ctx, sp + 0x40));
            write_f32(ctx, self + SPLINE_EYE_Z, g_f32(ctx, sp + 0x44));
            set_fpr(ctx, 0, (float)((double)g_f32(ctx, sp + 0x48) + (double)g_f32(ctx, self + SPLINE_EYE_X)));
            write_f32(ctx, self + SPLINE_TARGET_X, ctx->fpr[0]);
            set_fpr(ctx, 0, (float)((double)g_f32(ctx, sp + 0x4C) + (double)g_f32(ctx, self + SPLINE_EYE_Y)));
            write_f32(ctx, self + SPLINE_TARGET_Y, ctx->fpr[0]);
            set_fpr(ctx, 0, (float)((double)g_f32(ctx, sp + 0x50) + (double)g_f32(ctx, self + SPLINE_EYE_Z)));
            write_f32(ctx, self + SPLINE_TARGET_Z, ctx->fpr[0]);
        }
    } else {
        write_f32(ctx, sp + 0x14, g_f32(ctx, sp + 0x3C));
        write_f32(ctx, sp + 0x18, g_f32(ctx, sp + 0x40));
        write_f32(ctx, sp + 0x1C, g_f32(ctx, sp + 0x44));
        write_f32(ctx, sp + 8, g_f32(ctx, sp + 0x48));
        write_f32(ctx, sp + 0xC, g_f32(ctx, sp + 0x4C));
        write_f32(ctx, sp + 0x10, g_f32(ctx, sp + 0x50));
        guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + 8);
        set_fpr(ctx, 0, g_f32(ctx, F32_ZERO_POOL));
        if (!(ctx->fpr[0] == ctx->fpr[1])) guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + 8);
        guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX /* lis -0x7fac; addi -0x2cc0 */);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + SPLINE_ROT_Y));
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + 0x14, sp + 0x14);
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + 8, sp + 8);
        guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);
        write_f32(ctx, self + SPLINE_EYE_X, (float)((double)g_f32(ctx, sp + 0x14) + (double)g_f32(ctx, self + SPLINE_OFFSET_X)));
        write_f32(ctx, self + SPLINE_EYE_Y, (float)((double)g_f32(ctx, sp + 0x18) + (double)g_f32(ctx, self + SPLINE_OFFSET_Y)));
        write_f32(ctx, self + SPLINE_EYE_Z, (float)((double)g_f32(ctx, sp + 0x1C) + (double)g_f32(ctx, self + SPLINE_OFFSET_Z)));
        write_f32(ctx, self + SPLINE_TARGET_X, (float)((double)g_f32(ctx, sp + 8) + (double)g_f32(ctx, self + SPLINE_EYE_X)));
        write_f32(ctx, self + SPLINE_TARGET_Y, (float)((double)g_f32(ctx, sp + 0xC) + (double)g_f32(ctx, self + SPLINE_EYE_Y)));
        write_f32(ctx, self + SPLINE_TARGET_Z, (float)((double)g_f32(ctx, sp + 0x10) + (double)g_f32(ctx, self + SPLINE_EYE_Z)));
    }
    /* advance the spline time and handle the end */
    const double bias = read_f64(ctx, G_CAMSPLINE_BIAS_U32_F64); /* lis -0x7fc2; lfd 0x7078 */
    write_f32(ctx, self + SPLINE_TIME, (float)((double)g_f32(ctx, self + SPLINE_TIME) + (double)g_f32(ctx, self + SPLINE_SPEED)));
    g_w32(ctx, sp + 0x90, 0x43300000u);
    const double t = g_f32(ctx, self + SPLINE_TIME);
    const u32 count = g_u32(ctx, g_u32(ctx, self + SPLINE_POINTS) + 4);
    const u32 last = count - 1;
    g_w32(ctx, sp + 0x94, last);
    const double lastF = (float)(read_f64(ctx, sp + 0x90) - bias);
    const double lim = g_f32(ctx, F32_5000_POOL);
    ctx->fpr[1] = bias;
    ctx->gpr[3] = count;
    if (t > lastF || t > lim || t == lim) {
        const u32 rec = g_u32(ctx, self + SPLINE_INFO);
        ctx->gpr[3] = rec;
        if (g_u32(ctx, rec + 4) & 0x20) {
            write_f32(ctx, self + SPLINE_TIME, g_f32(ctx, F32_ZERO_POOL));
        } else {
            ctx->gpr[3] = 0x803E0000u; /* lis -0x7fc2 */
            g_w32(ctx, sp + 0x94, last);
            g_w32(ctx, sp + 0x90, 0x43300000u);
            write_f32(ctx, self + SPLINE_TIME, (float)(read_f64(ctx, sp + 0x90) - bias));
            g_w16(ctx, self + SPLINE_STATE_FLAGS, g_u16(ctx, self + SPLINE_STATE_FLAGS) | 1);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0xA0);
}

/* TParticleCtrl fields (self). */
enum { PCTRL_FLAGS = 0x2C,        /* u16 */
       PCTRL_PARAM0 = 0x30, PCTRL_PARAM1 = 0x34, PCTRL_PARAM2 = 0x38,   /* ctor args 7, 8, 9 */
       PCTRL_OWNER = 0x58,        /* -> the parent object the controller follows */
       PCTRL_POS = 0x70,          /* vec3 copied from ctor arg 4 */
       PCTRL_VEC_X = 0x7C, PCTRL_VEC_Y = 0x80, PCTRL_VEC_Z = 0x84 };   /* vec3 copied from ctor arg 5 */
/* PCTRL_FLAGS bits that pick the owner when none is passed. */
enum { PCTRL_FLAG_PICK_OWNER = 0x0800, PCTRL_FLAG_ALT_OWNER = 0x4000 };
/* r2 constant pool: f32 1.0 and f32 0.0 (the defaults of the scale-like and timer-like fields). */
#define PCTRL_POOL_ONE (GUEST_R2 - 0x7A74)
#define PCTRL_POOL_ZERO (GUEST_R2 - 0x7A78)
/* more TParticleCtrl fields (same names as render/particle.c and sys/sys_init_61.c) */
enum { PARTICLE_VT_OWNER = 0x00,   /* u32 copied from small data r13-0x7F40 */
       EMIT_ACCUM = 0x1C, EMIT_PHASE = 0x20, EMIT_RATE = 0x24, EMIT_ELEM = 0x28, EMIT_ARG = 0x2E, EMIT_TICKS = 0x3C,
       PARTICLE_SCALE_X = 0x40, PARTICLE_SCALE_Y = 0x44,   /* f32, 1.0 at start */
       PARTICLE_STATE_48 = 0x48, PARTICLE_STATE_4C = 0x4C, PARTICLE_STATE_50 = 0x50, PARTICLE_STATE_54 = 0x54 };
/* stack: the halfword flags argument the caller passes on its stack */
enum { STK_PCTRL_FLAGS = 0x3A };

/** 800356FC PSO3_TParticleCtrl_Ctor (74 instructions). Base-ctor, vtable, defaults, copies a position and a vec3, picks the +0x58 owner pointer. */
void port_TParticleCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 arg7 = ctx->gpr[7], arg8 = ctx->gpr[8], arg9 = ctx->gpr[9], arg10 = ctx->gpr[10];
    u32 saved_r23_to_r31[9];
    for (unsigned i = 0; i < 9; i++) saved_r23_to_r31[i] = ctx->gpr[23 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[23] = arg4; ctx->gpr[24] = arg5; ctx->gpr[25] = arg6; ctx->gpr[26] = arg7;
    ctx->gpr[27] = arg8; ctx->gpr[28] = arg9; ctx->gpr[29] = arg10;
    const u32 flags = g_u16(ctx, sp + STK_PCTRL_FLAGS);                 /* stack-passed halfword */
    ctx->gpr[30] = flags;
    ctx->gpr[31] = self;
    /* base object ctor, then the TParticleCtrl vtable */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TParticleCtrl);
    set_fpr(ctx, 1, g_f32(ctx, PCTRL_POOL_ONE));
    set_fpr(ctx, 0, g_f32(ctx, PCTRL_POOL_ZERO));
    g_w32(ctx, self + PARTICLE_VT_OWNER, g_u32(ctx, G_PARTICLE_OWNER_WORD));
    g_w32(ctx, self + PARTICLE_STATE_4C, 0);
    g_w32(ctx, self + PARTICLE_STATE_50, 0);
    g_w32(ctx, self + PARTICLE_STATE_54, 0);
    g_w32(ctx, self + PARTICLE_STATE_48, 0);
    write_f32(ctx, self + PARTICLE_SCALE_X, ctx->fpr[1]);
    write_f32(ctx, self + PARTICLE_SCALE_Y, ctx->fpr[1]);
    write_f32(ctx, self + EMIT_ACCUM, ctx->fpr[0]);
    g_w32(ctx, self + EMIT_PHASE, 0);
    write_f32(ctx, self + EMIT_RATE, ctx->fpr[1]);
    g_w32(ctx, self + EMIT_ELEM, arg6);
    /* position = arg4; then the flags, the vec3 of arg5 and the three scalar args */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + PCTRL_POS, arg4);
    g_w16(ctx, self + PCTRL_FLAGS, flags);
    g_w16(ctx, self + EMIT_ARG, 0xFFFF);
    g_w32(ctx, self + PCTRL_VEC_X, g_u32(ctx, arg5 + 0));
    g_w32(ctx, self + PCTRL_VEC_Z, g_u32(ctx, arg5 + 8));
    g_w32(ctx, self + PCTRL_VEC_Y, g_u32(ctx, arg5 + 4));
    g_w32(ctx, self + PCTRL_PARAM0, arg7);
    g_w32(ctx, self + PCTRL_PARAM1, arg8);
    g_w32(ctx, self + PCTRL_PARAM2, arg9);
    g_w32(ctx, self + EMIT_TICKS, 0);
    /* owner: the object itself when arg10 is set, else the alt or default root depending on the flags */
    if (arg10 != 0) {
        g_w32(ctx, self + PCTRL_OWNER, self);
    } else {
        const u32 t = g_u16(ctx, self + PCTRL_FLAGS);
        if (t & PCTRL_FLAG_PICK_OWNER) {
            if (t & PCTRL_FLAG_ALT_OWNER) g_w32(ctx, self + PCTRL_OWNER, g_u32(ctx, G_PARTICLE_PARENT_ALT));
            else g_w32(ctx, self + PCTRL_OWNER, g_u32(ctx, G_GAME_OBJ_ROOT_C));
        } else {
            g_w32(ctx, self + PCTRL_OWNER, g_u32(ctx, G_GAME_OBJ_ROOT_C));
        }
    }
    ctx->gpr[3] = self;
    for (unsigned i = 0; i < 9; i++) ctx->gpr[23 + i] = saved_r23_to_r31[i];
    port_frame_leave(ctx, 0x30);
}

/* fctiwz fd, v; stfd fd, at(r1); returns the low word (lwz at+4) */

/** 80035824 PSO3_TParticleCtrlPos_Ctor (73 instructions). Builds a particle control position object: base ctor, vtable, defaults, position vector copy, flags and owner pointer. */
void port_TParticleCtrlPos_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 arg7 = ctx->gpr[7], arg8 = ctx->gpr[8], arg9 = ctx->gpr[9], arg10 = ctx->gpr[10];
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[24] = arg4; ctx->gpr[31] = self; ctx->gpr[25] = arg5; ctx->gpr[26] = arg6;
    ctx->gpr[27] = arg7; ctx->gpr[28] = arg8; ctx->gpr[29] = arg9; ctx->gpr[30] = arg10;
    /* base object ctor, then the TParticleCtrl vtable */
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TParticleCtrl);
    const float f1 = g_f32(ctx, PCTRL_POOL_ONE);
    const float f0 = g_f32(ctx, PCTRL_POOL_ZERO);
    set_fpr(ctx, 1, f1); set_fpr(ctx, 0, f0);
    const u32 r5 = g_u32(ctx, G_PARTICLE_OWNER_WORD);
    ctx->gpr[5] = r5;
    g_w32(ctx, self, r5);
    g_w32(ctx, self + PARTICLE_STATE_4C, 0);
    g_w32(ctx, self + PARTICLE_STATE_50, 0);
    g_w32(ctx, self + PARTICLE_STATE_54, 0);
    g_w32(ctx, self + PARTICLE_STATE_48, 0);
    write_f32(ctx, self + PARTICLE_SCALE_X, f1);
    write_f32(ctx, self + PARTICLE_SCALE_Y, f1);
    write_f32(ctx, self + EMIT_ACCUM, f0);
    g_w32(ctx, self + EMIT_PHASE, 0);
    write_f32(ctx, self + EMIT_RATE, f1);
    g_w32(ctx, self + EMIT_ELEM, arg6);
    /* position = arg4; then the flags, the vec3 of arg5 and the three scalar args */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + PCTRL_POS, arg4, r5);
    g_w16(ctx, self + PCTRL_FLAGS, 0);
    g_w16(ctx, self + EMIT_ARG, 0xFFFF);
    g_w32(ctx, self + PCTRL_VEC_X, g_u32(ctx, arg5));
    g_w32(ctx, self + PCTRL_VEC_Z, g_u32(ctx, arg5 + 8));
    g_w32(ctx, self + PCTRL_VEC_Y, g_u32(ctx, arg5 + 4));
    g_w32(ctx, self + PCTRL_PARAM0, arg7);
    g_w32(ctx, self + PCTRL_PARAM1, arg8);
    g_w32(ctx, self + PCTRL_PARAM2, arg9);
    g_w32(ctx, self + EMIT_TICKS, 0);
    /* owner: the object itself when arg10 is set, else the alt or default root depending on the flags */
    if (arg10 != 0) {
        g_w32(ctx, self + PCTRL_OWNER, self);
    } else {
        const u32 flags = g_u16(ctx, self + PCTRL_FLAGS);
        if (flags & PCTRL_FLAG_PICK_OWNER) {
            if (flags & PCTRL_FLAG_ALT_OWNER) g_w32(ctx, self + PCTRL_OWNER, g_u32(ctx, G_PARTICLE_PARENT_ALT));
            else g_w32(ctx, self + PCTRL_OWNER, g_u32(ctx, G_GAME_OBJ_ROOT_C));
        } else {
            g_w32(ctx, self + PCTRL_OWNER, g_u32(ctx, G_GAME_OBJ_ROOT_C));
        }
    }
    ctx->gpr[3] = self;
    ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TObjParticle fields (self) and the spawn record (rec) it is built from. */
enum { OPART_POS = 0x38,       /* vec3 copied from the record */
       OPART_VEC = 0x5C,       /* vec3 copied from the record (12 bytes) */
       OPART_PARAMS = 0x68,    /* vec3 from the record: [0] feeds the controller id, [2] picks the controller kind */
       OPART_FLAG_A = 0x84,    /* == 1: use the 0x40 variant */
       OPART_FLAG_B = 0x88,    /* == 1: add the 0x2000 variant bit */
       OPART_CTRL = 0x90,      /* -> the particle controller created below */
       OPART_ID = 0x94,        /* s32 particle id (record float +0x24 converted) */
       SPAWN_POS = 0x0C, SPAWN_VEC = 0x18, SPAWN_PARAMS = 0x24, SPAWN_FLAGS = 0x30 };
/* ParticleCtrl_Create kinds and variant bits. */
enum { PCREATE_KIND_2 = 2, PCREATE_KIND_4 = 4, PCREATE_KIND_8 = 8, PCREATE_VARIANT_A = 0x40, PCREATE_VARIANT_B = 0x2000 };
#define OPART_POOL_ZERO (GUEST_R2 - 0x6B04)   /* f32 0.0: threshold for the kind choice */
enum { STK_CVT_ID = 8, STK_CVT_KIND = 0x10 };

/** 800BDF54 PSO3_TObjParticle_Ctor (133 instructions). Copies the spawn record, then creates the particle controller whose kind depends on the first floats and the 0x84/0x88 flags. */
void port_TObjParticle_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], rec = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    ctx->gpr[29] = rec;
    /* base ctor, vtable, then copy the spawn record into the object */
    guest_call(ctx, PSO3_TObjRootBase_Ctor, self, arg4, rec);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjParticle);
    ctx->gpr[30] = 0;
    g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_PTR_CLASSNAME_TOBJPARTICLE));
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + OPART_POS, rec + SPAWN_POS);
    guest_call(ctx, PSO3_Copy12Bytes, self + OPART_VEC, rec + SPAWN_VEC);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + OPART_PARAMS, rec + SPAWN_PARAMS);
    for (u32 i = 0; i < 3; i++) g_w32(ctx, self + OPART_FLAG_A + i * 4, g_u32(ctx, rec + SPAWN_FLAGS + i * 4));
    /* particle id = the record float converted to an integer */
    set_fpr(ctx, 0, g_f32(ctx, rec + SPAWN_PARAMS));
    g_w32(ctx, self + OPART_ID, a90_g3_cvt(ctx, 0, ctx->fpr[0], sp + STK_CVT_ID));
    g_w32(ctx, self + OPART_CTRL, 0);
    set_fpr(ctx, 0, g_f32(ctx, self + OPART_PARAMS));
    /* r5 = first param converted to an integer, clamped to >= 0 */
    s32 r5 = (s32)a90_g3_cvt(ctx, 0, ctx->fpr[0], sp + STK_CVT_KIND);
    if (r5 < 0) r5 = 0;
    ctx->gpr[5] = (u32)r5;
    set_fpr(ctx, 1, g_f32(ctx, self + OPART_PARAMS + 8));
    set_fpr(ctx, 0, g_f32(ctx, OPART_POOL_ZERO));
    u32 created = 0;
    /* third param below 0.0: create kind 2; otherwise its integer value (2, 3 or other) picks the kind */
    if (ctx->fpr[1] < ctx->fpr[0]) {                         /* fcmpo f1,f0 ; bge not taken */
        u32 r3 = PCREATE_KIND_2;
        if (g_u32(ctx, self + OPART_FLAG_A) == 1) r3 = PCREATE_KIND_2 | PCREATE_VARIANT_A;
        u32 r6 = r3;
        if (g_u32(ctx, self + OPART_FLAG_B) == 1) r6 = (r3 | PCREATE_VARIANT_B) & 0xFFFF;
        created = guest_call(ctx, PSO3_ParticleCtrl_Create, self + OPART_POS, self + OPART_VEC, (u32)r5, r6);
        g_w32(ctx, self + OPART_CTRL, created);
    } else {
        const u32 kind = a90_g3_cvt(ctx, 0, ctx->fpr[1], sp + STK_CVT_KIND);
        if (kind == 2) {
            u32 r6 = PCREATE_KIND_8;
            if (g_u32(ctx, self + OPART_FLAG_A) == 1) r6 = PCREATE_KIND_8 | PCREATE_VARIANT_A;
            if (g_u32(ctx, self + OPART_FLAG_B) == 1) r6 = (r6 | PCREATE_VARIANT_B) & 0xFFFF;
            created = guest_call(ctx, PSO3_ParticleCtrl_Create, self + OPART_POS, self + OPART_VEC, (u32)r5, r6);
            g_w32(ctx, self + OPART_CTRL, created);
        } else if (kind == 3) {
            u32 r6 = PCREATE_KIND_4;
            if (g_u32(ctx, self + OPART_FLAG_A) == 1) r6 = PCREATE_KIND_4 | PCREATE_VARIANT_A;
            if (g_u32(ctx, self + OPART_FLAG_B) == 1) r6 = (r6 | PCREATE_VARIANT_B) & 0xFFFF;
            created = guest_call(ctx, PSO3_ParticleCtrl_Create, self + OPART_POS, self + OPART_VEC, (u32)r5, r6);
            g_w32(ctx, self + OPART_CTRL, created);
        } else {
            const u32 a = g_u32(ctx, self + OPART_FLAG_A);
            u32 r30 = 0;
            if (a == 1) r30 = PCREATE_VARIANT_A;
            const u32 b = g_u32(ctx, self + OPART_FLAG_B);
            if (b == 1) r30 = (r30 | PCREATE_VARIANT_B) & 0xFFFF;
            ctx->gpr[30] = r30;
            if (a == 1 || b == 1)
                created = guest_call(ctx, PSO3_ParticleCtrl_Create, self + OPART_POS, self + OPART_VEC, (u32)r5, r30 & 0xFFFF);
            else
                created = guest_call(ctx, PSO3_ParticleCtrl_NewById2, self + OPART_POS, self + OPART_VEC, (u32)r5);
            g_w32(ctx, self + OPART_CTRL, created);
        }
    }
    /* finally set the object flag 0x10 */
    guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);
    ctx->gpr[3] = self;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

#define TOBJ_FLAG_RENDER_PASS 0x40u   /* set on the object while its children are drawn */

/** 80133BCC PSO3_TObject_RenderChildrenOpaque (34 instructions). Renders the child list twice (opaque Z state with model 1, then reset Z state with model 2) with the object's 0x40 flag set. */
void port_TObject_RenderChildrenOpaque(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    g_w32(ctx, self + TOBJ_FLAGS, g_u32(ctx, self + TOBJ_FLAGS) | TOBJ_FLAG_RENDER_PASS);
    g_w32(ctx, G_GAME_DRAW_LINE_CTRL, 0);
    /* pass 1: opaque Z state, model 1, draw the children (draw-line control off) */
    guest_call(ctx, PSO3_Gfx_SetOpaqueZState);
    guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 1);
    guest_call(ctx, PSO3_RenderState_Save);
    guest_call(ctx, PSO3_TObject_RenderChildren_80134750, g_u32(ctx, G_SD_TASK_PARENT_5068));
    guest_call(ctx, PSO3_RenderState_Restore);
    g_w32(ctx, G_GAME_DRAW_LINE_CTRL, 1);
    /* pass 2: reset Z state, model 2, draw the children again (draw-line control on) */
    guest_call(ctx, PSO3_Gfx_ResetZState_8009EFB0);
    guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 2);
    guest_call(ctx, PSO3_RenderState_Save);
    guest_call(ctx, PSO3_TObject_RenderChildren_80134750, g_u32(ctx, G_SD_TASK_PARENT_5068));
    guest_call(ctx, PSO3_RenderState_Restore);
    g_w32(ctx, self + TOBJ_FLAGS, g_u32(ctx, self + TOBJ_FLAGS) & ~TOBJ_FLAG_RENDER_PASS);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { GAMECAM_POS = 0x178,    /* game camera object: eye position vec3 */
       STK_PULL_DELTA = 8 };   /* stack: vec3 camera - pos, then its normalised form */
#define PULL_POOL_ZERO (GUEST_R2 - 0x6414)   /* f32 0.0: a zero length is not normalised */

/** 80141500 PSO3_Vec3_PullTowardCamera (50 instructions). out = pos + normalize(camera - pos) * scale (f1), only when the camera object exists. */
void port_Vec3_PullTowardCamera(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], out = ctx->gpr[4];
    const double scale = ctx->fpr[1];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double oldF31 = ctx->fpr[31], oldP31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    ctx->gpr[30] = pos;
    ctx->gpr[31] = out;
    const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    ctx->gpr[5] = cam;
    ctx->fpr[31] = scale;
    if (cam != 0) {
        /* delta = camera position - pos (kept in the stack vec3) */
        for (u32 i = 0; i < 3; i++) {
            const float cv = g_f32(ctx, cam + GAMECAM_POS + i * 4), pv = g_f32(ctx, pos + i * 4);
            set_fpr(ctx, 1, cv);
            set_fpr(ctx, 0, (float)((double)cv - (double)pv));
            write_f32(ctx, sp + STK_PULL_DELTA + i * 4, ctx->fpr[0]);
        }
        /* normalise the delta unless its squared length is zero */
        guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, sp + STK_PULL_DELTA);
        set_fpr(ctx, 0, g_f32(ctx, PULL_POOL_ZERO));
        if (!(ctx->fpr[0] == ctx->fpr[1]))                   /* fcmpu ; beq */
            guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_PULL_DELTA);
        for (u32 i = 0; i < 3; i++) {
            /* out = pos + delta * scale (fused multiply-add per axis) */
            set_fpr(ctx, 1, g_f32(ctx, sp + STK_PULL_DELTA + i * 4));
            set_fpr(ctx, 0, g_f32(ctx, pos + i * 4));
            double value;
            if (ppc_fma(ctx, ctx->fpr[1], ctx->fpr[31], ctx->fpr[0], true, false, false, &value)) set_fpr(ctx, 0, value);
            write_f32(ctx, out + i * 4, ctx->fpr[0]);
        }
    }
    ctx->fpr[31] = oldF31;
    ctx->ps1[31] = (float)oldP31;                            /* CHECK: psq_l/lfd restore of f31 (ps1 lane re-quantised by the original) */
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TWindowMenuScreen / TWindowMessageScrollBar fields (self). */
enum { WMENU_PARTS = 0x24,         /* the window parts record handed to WinParts_* */
       WMENU_SCROLL_STATE = 0x6C,  /* scroll record handed to the scrollbar draw */
       WMENU_FLAGS = 0x74,         /* u16; bit 0x10 = test the pad without the stick first */
       WMENU_SUBOBJ = 0x7C,        /* optional sub-object */
       WMENU_SCROLLBAR = 0x80,     /* optional scrollbar object */
       WMENU_FRAME = 0x60,         /* s32 counter compared with the repeat threshold */
       WMSG_SCROLLBAR = 0x94 };    /* TWindowMessageScrollBar: the scrollbar object */
enum { WMENU_FLAG_PLAIN_PAD = 0x10 };

/** 8016F224 PSO3_TWindowMenuScreen_Render (34 instructions). Builds the draw params, dispatches, updates window parts, draws cursor, optional sub-object and scrollbar. */
void port_TWindowMenuScreen_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* draw params for the scrolled window, then dispatch and refresh the window parts */
    const u32 params = guest_call(ctx, PSO3_TWindow_BuildDrawParamsScrolled, self);
    ctx->gpr[31] = params;
    guest_call(ctx, PSO3_TWindow_DispatchByFlag80000, self, params);
    guest_call(ctx, PSO3_WinParts_UpdateAll, self, self + WMENU_PARTS, params);
    guest_call(ctx, PSO3_TWindowMenu_DrawCursorIfSelectable, self, params);
    /* cursor, then the optional sub-object and scrollbar */
    u32 r3 = g_u32(ctx, self + WMENU_SUBOBJ);
    ctx->gpr[3] = r3;
    if (r3) guest_call(ctx, PSO3_Thunk_80182978, r3, params);
    r3 = g_u32(ctx, self + WMENU_SCROLLBAR);
    ctx->gpr[3] = r3;
    if (r3) guest_call(ctx, PSO3_TWindowMenu_DrawScrollbarIfNeeded, r3, params, self + WMENU_SCROLL_STATE);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define F64_INT_BIAS_803F3368 G_F64_INT_BIAS_803F3368   /* f64 2^52 + 2^31: bias of the int-to-double trick */
#define WMENU_POOL_REPEAT (GUEST_R2 - 0x5BF0)   /* f32 7.5: counter threshold for the sub-object ticks */

/** 8016F2AC PSO3_TWindowMenuScreen_Update (166 instructions). Menu pad input (cursor prev/next, A/B sounds), then the window's per-frame refresh and part drawing. */
void port_TWindowMenuScreen_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (!guest_call(ctx, PSO3_TWindowChoiceSetting_GetFlag20, self) && !guest_call(ctx, PSO3_TWindowChoiceSetting_GetFlag2, self)) {
        /* cursor up/down with repeat, A and B with sounds (skipped while the window is choosing) */
        const u32 pad = G_PAD_STATE;   /* lis -0x7fb6; addi 0x2918; addi 0x20 */
        const u32 stick = G_PAD_RECORD_COPY; /* lis -0x7fb6; addi 0x2918; addi 0x160 */
        /* with bit 0x10 of the u16 at +0x74 the first test of each pair is IsPressedRepeat, else ...WithStick */
        const u32 first = (g_u16(ctx, self + WMENU_FLAGS) & WMENU_FLAG_PLAIN_PAD) ? PSO3_Pad_IsPressedRepeat : PSO3_Pad_IsPressedRepeatWithStick;
        u32 hit;
        ctx->gpr[30] = pad;
        hit = guest_call(ctx, first, pad, 0x04000010u, 6, 1);   /* lis 0x400; addi 0x10 */
        if (!hit) hit = guest_call(ctx, PSO3_Pad_IsPressedRepeat, stick, 0x10, 6, 1);
        if (hit) guest_call(ctx, PSO3_TWindowMenu_CursorPrev, self);            /* CursorPrev */
        hit = guest_call(ctx, first, pad, 0x08000020u, 6, 1);   /* lis 0x800; addi 0x20 */
        if (!hit) hit = guest_call(ctx, PSO3_Pad_IsPressedRepeat, stick, 0x20, 6, 1);
        if (hit) guest_call(ctx, PSO3_TWindowMenu_CursorNext, self);            /* CursorNext */
        ctx->gpr[30] = pad;
        hit = guest_call(ctx, PSO3_Pad_IsPressed, pad, 4);
        if (!hit) hit = guest_call(ctx, PSO3_Pad_IsPressedWithStick, stick, 4);
        if (hit) guest_call(ctx, PSO3_TWindow_PlaySEAndRefreshWidget, self);
        hit = guest_call(ctx, PSO3_Pad_IsPressed, pad, 2);
        if (!hit) hit = guest_call(ctx, PSO3_Pad_IsPressedWithStick, stick, 2);
        if (hit) guest_call(ctx, PSO3_TWindowChoiceSetting_PlaySEOnFlag, self);
    }
    {
        /* counter >= 7.5 (via the int-to-double bias): tick the sub-object and the scrollbar */
        const u32 value = g_u32(ctx, self + WMENU_FRAME);
        g_w32(ctx, sp + 8, 0x43300000u);
        g_w32(ctx, sp + 12, value ^ 0x80000000u);
        ctx->fpr[2] = read_f64(ctx, F64_INT_BIAS_803F3368);                    /* lis -0x7fc1; lfd 0x3368 */
        set_fpr(ctx, 0, g_f32(ctx, WMENU_POOL_REPEAT));
        set_fpr(ctx, 1, (float)(read_f64(ctx, sp + 8) - ctx->fpr[2]));
        if (ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {   /* fcmpo; cror eq,gt,eq; bne */
            ctx->gpr[3] = g_u32(ctx, self + WMENU_SUBOBJ);
            if (ctx->gpr[3]) guest_call(ctx, PSO3_Object_ProcessQ, ctx->gpr[3]);
            ctx->gpr[3] = g_u32(ctx, self + WMENU_SCROLLBAR);
            if (ctx->gpr[3]) guest_call(ctx, PSO3_Object_Inc8, ctx->gpr[3]);
        }
    }
    /* per-frame window refresh, animation, then draw the window parts */
    guest_call(ctx, PSO3_TWindow_Thunk150ebc, self);
    guest_call(ctx, PSO3_TWindow_AnimateRect, self);
    guest_call(ctx, PSO3_Object_UpdateFloat70, self);
    guest_call(ctx, PSO3_Float_ClampGap_ThunkB, self);
    guest_call(ctx, PSO3_WinParts_DrawAll, self, self + WMENU_PARTS);
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80198640 PSO3_TOBiwaMushi_Render (32 instructions). Renders the dragonfly base with fog disabled in battle stages 0xC/0xD, then re-enables fog. */
void port_TOBiwaMushi_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* fog off around the dragonfly render in battle stages 0xC and 0xD */
    a90_g5_fog(ctx, PSO3_Fog_Disable_800FB938);
    guest_call(ctx, PSO3_TODragonfly_Render, self);
    a90_g5_fog(ctx, PSO3_Fog_Enable_800FB95C);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TAdSelectCurGC fields (self). */
enum { ADSEL_COUNT = 0xA8,      /* number of cursor entries */
       ADSEL_QUADS = 0xBC,      /* sprite quads, 0x20 bytes each; entry i uses quads i, i+0x10 and i+0x20 */
       ADSEL_ALPHA = 0x6BC,     /* u32 alpha per entry (stride 4) */
       ADSEL_SCALE = 0x704 };   /* f32 sprite scale */

/** 80199598 PSO3_TAdSelectCurGC_DrawCursors (48 instructions). Draws three sprite quads per cursor entry in 2D mode. */
void port_TAdSelectCurGC_DrawCursors(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 i = 0, off32 = 0, off4 = 0;
    ctx->gpr[28] = self;
    while (i < g_u32(ctx, self + ADSEL_COUNT)) {
        ctx->gpr[29] = i; ctx->gpr[30] = off4; ctx->gpr[31] = off32;
        /* per entry: 2D mode, the shared texture list, alpha colour, then the three quads */
        guest_call(ctx, PSO3_Nj_Begin2D_8038D610, 1);
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_ADSELECT_TEXLIST));
        const u32 color = (g_u32(ctx, self + off4 + ADSEL_ALPHA) << 24) | 0x00FFFFFFu;
        guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor_8038D904, 0, color);
        set_fpr(ctx, 1, g_f32(ctx, self + ADSEL_SCALE));
        guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, self + off32 + ADSEL_QUADS);
        set_fpr(ctx, 1, g_f32(ctx, self + ADSEL_SCALE));
        guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, self + ((i + 0x10) << 5) + ADSEL_QUADS);
        set_fpr(ctx, 1, g_f32(ctx, self + ADSEL_SCALE));
        guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, self + ((i + 0x20) << 5) + ADSEL_QUADS);
        guest_call(ctx, PSO3_Nj_End2D_8038D650);
        i++; off32 += 0x20; off4 += 4;
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801B3D48 PSO3_EffSlot_Dispatch_Thunk (14 instructions). Calls EffSlot_Dispatch(r3 & 0xFF, r4 & 0xFFFF, 0, 0, 0, r5). */
void port_EffSlot_Dispatch_Thunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3] & 0xFF, b = ctx->gpr[4] & 0xFFFF, c = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* forward with the byte / halfword masks applied and zero for the middle arguments */
    guest_call(ctx, PSO3_EffSlot_Dispatch, a, b, 0, 0, 0, c);
    port_frame_leave(ctx, 0x10);
}

enum { ADLINE_FLAGS = 0x1C, ADLINE_CTRL = 0x28, ADLINE_FLAG_ACTIVE = 1 };   /* TAdDrawLineCtrl holder */
#define ADLINE_POOL_ZERO (GUEST_R2 - 0x4950)   /* f32 0.0 */

/** 801D900C PSO3_TAdDrawLineCtrl_Spawn_Thunk (14 instructions). Sets flag bit 0 at +0x1C and spawns the draw-line controller held at +0x28 with id 0x11 and a float constant. */
void port_TAdDrawLineCtrl_Spawn_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    set_fpr(ctx, 1, g_f32(ctx, ADLINE_POOL_ZERO));
    /* mark active, then spawn the controller (id 0x11) */
    g_w32(ctx, self + ADLINE_FLAGS, g_u32(ctx, self + ADLINE_FLAGS) | ADLINE_FLAG_ACTIVE);
    guest_call(ctx, PSO3_TAdDrawLineCtrl_Spawn, g_u32(ctx, self + ADLINE_CTRL), 0x11);
    port_frame_leave(ctx, 0x10);
}

/* TAdDialingMessageWindow fields (self) and constants. */
enum { ADDIAL_FLAGS = 0x1C, ADDIAL_TEXT = 0x20, ADDIAL_CHILD = 0x28, ADDIAL_FLAG_SHOW = 1 };
#define ADDIAL_STRIP_A G_ADDIAL_STRIP_A   /* the two colour/geometry records of the strip */
#define ADDIAL_STRIP_B G_ADDIAL_STRIP_B
#define ADDIAL_POOL_TEXT_X (GUEST_R2 - 0x494C)   /* f32 23.0 */
#define ADDIAL_POOL_TEXT_Y (GUEST_R2 - 0x4948)   /* f32 356.0 */

/** 801D9070 PSO3_TAdDialingMessageWindow_Render (28 instructions). Draws the strip and text when bit 0 of +0x1C is set, then renders the child object. */
void port_TAdDialingMessageWindow_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* visible: coloured strip, then the text at (23, 356) */
    if (g_u32(ctx, self + ADDIAL_FLAGS) & ADDIAL_FLAG_SHOW) {
        guest_call(ctx, PSO3_Gfx_DrawColoredStrip2D_Thunk, ADDIAL_STRIP_A, ADDIAL_STRIP_B);
        ctx->gpr[3] = g_u32(ctx, self + ADDIAL_TEXT);
        if (ctx->gpr[3]) {
            set_fpr(ctx, 1, g_f32(ctx, ADDIAL_POOL_TEXT_X));
            set_fpr(ctx, 2, g_f32(ctx, ADDIAL_POOL_TEXT_Y));
            guest_call(ctx, PSO3_Font_DrawStringViaThunk, ctx->gpr[3]);
        }
    }
    /* always render the child object */
    ctx->gpr[3] = g_u32(ctx, self + ADDIAL_CHILD);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_TObject_RenderChildren_80134750, ctx->gpr[3]);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObjEneHoldEffect fields (self) and the effect ids per hold kind. */
enum { HOLDFX_POS = 0x38,           /* vec3 copied from the owner (owner + 0x38) */
       HOLDFX_PARTICLE = 0x90,      /* -> the particle created for the effect */
       HOLDFX_OWNER_VALUE = 0x94,   /* u16 taken from the owner */
       HOLDFX_EFFECT_ID = 0x98,
       HOLDFX_ARG = 0x9C,           /* ctor arg 6 */
       HOLDFX_ID_KIND1 = 0x12F, HOLDFX_ID_KIND2 = 0x20F, HOLDFX_ID_KIND3 = 0x223 };

/** 801DB5D0 PSO3_TObjEneHoldEffect_Dtor (29 instructions). Destructor: sets the vtable, releases the child at +0x90, runs the base dtor and frees the object when the delete flag (r4, signed 16-bit) is positive; returns self. */
void port_TObjEneHoldEffect_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 flag = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjEneHoldEffect); /* lis -0x7fb9; addi -0x3578 */
        const u32 child = g_u32(ctx, self + HOLDFX_PARTICLE);
        if (child != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDeleteIfNotNull, child);
            g_w32(ctx, self + HOLDFX_PARTICLE, 0);
        }
        guest_call(ctx, PSO3_TObjRootBase_Dtor, self, 0);
        if ((s32)(s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801DB694 PSO3_TObjEneHoldEffect_Ctor (61 instructions). Builds the effect for kind 1..3 from the owner object (arg4), otherwise marks the object for deletion. */
void port_TObjEneHoldEffect_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], kind = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = owner; ctx->gpr[28] = self; ctx->gpr[30] = kind; ctx->gpr[31] = arg6;
    guest_call(ctx, PSO3_TObjRootBase_Ctor, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TObjEneHoldEffect);
    g_w32(ctx, self + HOLDFX_PARTICLE, 0);
    /* no owner: nothing to attach to, delete the object */
    if (owner == 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        g_w32(ctx, self + UIOBJ_CLASS_WORD, g_u32(ctx, G_TOBJ_ENE_HOLD_EFFECT_CLASS_WORD));
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + HOLDFX_POS, owner + HOLDFX_POS);
        const u32 v = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, owner);
        g_w16(ctx, self + HOLDFX_OWNER_VALUE, v);
        g_w32(ctx, self + HOLDFX_ARG, arg6);
        /* hold kind 1..3 selects the effect id (other kinds delete the object) */
        u32 id = 0;
        if ((s32)kind == 1) id = HOLDFX_ID_KIND1;
        else if ((s32)kind == 2) id = HOLDFX_ID_KIND2;
        else if ((s32)kind == 3) id = HOLDFX_ID_KIND3;
        if (id == 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        } else {
            g_w32(ctx, self + HOLDFX_EFFECT_ID, id);
            /* spawn the effect particle at the copied position */
            const u32 p = guest_call(ctx, PSO3_Particle_CreateFlag0, self + HOLDFX_POS, g_u32(ctx, self + HOLDFX_EFFECT_ID));
            g_w32(ctx, self + HOLDFX_PARTICLE, p);
        }
    }
    ctx->gpr[3] = self;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Board cursor (self) and its constants. */
enum { BCUR_SCALE = 0x30, BCUR_POINTS = 0x3C, BCUR_POINT_COUNT = 0x44,   /* BCUR_POINTS -> point array, BCUR_POINT_COUNT its length (args of Gx_DrawAtProjectedPoint) */
       BCUR_MODE = 0x34, BCUR_PHASE = 0x38,    /* f32 scale, f32 1.0 = translated, u32 frame counter */
       STK_BCUR_SAVED_F31 = 0x10,
       NJ_DRAW_MODE_BOARD_CURSOR = 2 };                            /* bit of G_NJ_DRAW_MODE: cursor is shown */
#define BCUR_PHASE_STEP SMALL_DATA(-0x70A0)       /* u32 3500: sine angle units per frame */
#define BCUR_PULSE_AMOUNT SMALL_DATA(-0x70A4)     /* f32 0.1: pulse amplitude */
#define BCUR_TRANSLATE_Y G_BCUR_TRANSLATE_Y      /* f32 40.0 */
#define BCUR_HALF SMALL_DATA(-0x709C)             /* f32 0.5 */
#define BCUR_COLOR SMALL_DATA(-0x70A8)            /* u32 0xFFFFFFFF */
#define BCUR_POOL_ONE (GUEST_R2 - 0x4870)         /* f32 1.0 */
#define BCUR_POOL_ZERO (GUEST_R2 - 0x4868)        /* f32 0.0 */

/** 801E0D64 PSO3_BoardCursor_DrawPulse (81 instructions). When flag bit 2 of SD(-0x3214) is set, draws the pulsing board cursor: sine-scaled quad through additive blending, translate or identity matrix, then restores Z mode, blending and fog. */
void port_BoardCursor_DrawPulse(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    port_save_fpr(ctx, sp + STK_BCUR_SAVED_F31, 31);
    ctx->gpr[31] = self;
    if (g_u32(ctx, G_NJ_DRAW_MODE) & NJ_DRAW_MODE_BOARD_CURSOR) {
        /* pulse = sin(frame * 3500) * 0.1 (kept in f31) */
        ctx->gpr[3] = g_u32(ctx, self + BCUR_PHASE) * g_u32(ctx, BCUR_PHASE_STEP);
        guest_call(ctx, PSO3_Nj_Sin_80384780, ctx->gpr[3]);
        set_fpr(ctx, 0, g_f32(ctx, BCUR_PULSE_AMOUNT));
        set_fpr(ctx, 31, (float)(ctx->fpr[0] * ctx->fpr[1]));
        /* additive blending, fog off, matrix pushed */
        guest_call(ctx, PSO3_Fog_Disable_800FB938);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 0xA);
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        set_fpr(ctx, 1, g_f32(ctx, BCUR_POOL_ONE));
        set_fpr(ctx, 0, g_f32(ctx, self + BCUR_MODE));
        /* mode 1.0: translate by (0, 40); otherwise identity matrix */
        if (ctx->fpr[1] == ctx->fpr[0]) {
            set_fpr(ctx, 1, g_f32(ctx, BCUR_POOL_ZERO));
            set_fpr(ctx, 2, g_f32(ctx, BCUR_TRANSLATE_Y));
            set_fpr(ctx, 3, ctx->fpr[1]);
            guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        } else {
            guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);
        }
        /* Z compare after texture off, Z write off; draw the pulsing quad */
        guest_call(ctx, SDK_GXSetZCompLoc, 0);
        guest_call(ctx, SDK_GXSetZMode, 1, 1, 0);
        guest_call(ctx, PSO3_Nj_Begin2DWithIdentityMtx, 1);
        const double one = g_f32(ctx, BCUR_POOL_ONE);
        const double f3 = g_f32(ctx, BCUR_HALF);
        const double f1 = (float)(one - ctx->fpr[31]);
        const double f4 = g_f32(ctx, self + BCUR_SCALE);
        const double f0 = (float)(one + ctx->fpr[31]);
        const u32 r3 = g_u32(ctx, self + BCUR_POINTS), r4 = g_u32(ctx, self + BCUR_POINT_COUNT);
        double f2 = (float)(f3 * f1);
        const double f0b = (float)(f3 * f0);
        set_fpr(ctx, 1, g_f32(ctx, BCUR_POOL_ZERO));
        const u32 r5 = g_u32(ctx, BCUR_COLOR);
        f2 = (float)(f4 * f2);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 3, (float)(f4 * f0b));
        set_fpr(ctx, 4, f4);
        set_fpr(ctx, 0, f0b);
        guest_call(ctx, PSO3_Gx_DrawAtProjectedPoint, r3, r4, r5, 0);
        /* restore Z mode, matrix, blending and fog */
        guest_call(ctx, PSO3_Nj_Process);
        guest_call(ctx, SDK_GXSetZCompLoc, 1);
        guest_call(ctx, SDK_GXSetZMode, 1, 1, 1);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 0, 8);
        guest_call(ctx, PSO3_Nj_ColorBlendingMode_8038B390, 1, 6);
        guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    }
    ctx->fpr[31] = read_f64(ctx, sp + STK_BCUR_SAVED_F31);
    ctx->ps1[31] = g_f32(ctx, sp + 0x1C); /* psq_l f31 (CHECK: ps1 lane restored from the single in the frame) */
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { ANIMCTL_ENABLED = 4 };   /* AnimCtl: nonzero word at +4 */

/** 80217704 PSO3_AnimCtl_IsPlaying_Thunk (20 instructions). Returns 1 when IsPlaying(self, -1) is nonzero and self[1] is set. */
void port_AnimCtl_IsPlaying_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* playing with the "any clip" id -1 */
    const u32 playing = guest_call(ctx, PSO3_AnimCtl_IsPlaying_8021767C, self, 0xFFFFFFFFu);
    ctx->gpr[3] = (playing != 0 && g_u32(ctx, self + ANIMCTL_ENABLED) != 0) ? 1 : 0;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define COUNT_RATIO_FORMAT G_COUNT_RATIO_FORMAT   /* "%d/%d" */

/** 802233BC PSO3_LayoutElem_DrawTextCountRatio (24 instructions). sprintf("%d/%d"-style format) of the two bytes of arg, then right-aligned draw. */
void port_LayoutElem_DrawTextCountRatio(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], value = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[30] = self; ctx->gpr[31] = arg4;
    ctx->cr &= ~0x02000000u;
    /* format "<high byte>/<low byte>" into the stack buffer, then draw it right-aligned */
    guest_call(ctx, SDK_sprintf, sp + 8, COUNT_RATIO_FORMAT,
               (value >> 8) & 0xFF, value & 0xFF, value);                  /* sprintf */
    guest_call(ctx, PSO3_LayoutElem_DrawTextRightAligned, self, arg4, sp + 8);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

#define DRAW_AMOUNT_LIMIT 0x63   /* the amount is clamped to +-99 */

/** 80224C28 PSO3_LayoutElem_SetDrawCallback_Thunk (22 instructions). Clamps the signed value in r6 to +-0x63, packs it with (r5 | r7<<12) and calls SetDrawCallback with callback 0x8022269C. */
void port_LayoutElem_SetDrawCallback_Thunk(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg7 = ctx->gpr[7];
    s32 amount = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (amount > DRAW_AMOUNT_LIMIT) amount = DRAW_AMOUNT_LIMIT;
    if (amount < -DRAW_AMOUNT_LIMIT) amount = -DRAW_AMOUNT_LIMIT;
    {
        /* pack the signed amount and (r5 | r7 << 12) into one word for the callback */
        const u32 low = (u32)(s32)(s16)arg5 | (arg7 << 12);
        const u32 packed = (u32)(s32)(s16)low;
        const u32 r6 = (packed << 16) | ((u32)(s32)(s16)amount & 0xFFFFu);   /* rlwimi r6,r0,16,0,15 */
        guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, arg3, arg4, PSO3_CardDraw_DrawCardSpriteSimple /* lis -0x7fde; addi 0x269c */, r6, arg7);
    }
    port_frame_leave(ctx, 0x10);
}

/* Player/battle context (self) fields used to look at the assist list. */
enum { ASSISTCHK_PLAYER = 0x40,       /* s16 */
       ASSISTCHK_FLAGS = 0x248,       /* bit 0x80 = assists are off */
       ASSISTCHK_SERVER = 0x1ED4,     /* -> the battle server (assist list at SERVER_ASSISTS) */
       ASSISTCHK_FLAG_OFF = 0x80,
       SERVER_ASSIST_LIST = 0x1B3C,  /* server -> the assist list (layout.h SERVER_ASSISTS) */
       ASSIST_CODE_BLOCKING = 0x14 };  /* effect code that makes the check fail */

/** 802393E0 PSO3_AssistList_GetEffectCodeAt_Thunk (35 instructions). Returns 0 if flag 0x80 is set at +0x248 or any effect code equals 0x14, else 1. */
void port_AssistList_GetEffectCodeAt_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    if (g_u32(ctx, self + ASSISTCHK_FLAGS) & ASSISTCHK_FLAG_OFF) {
        ctx->gpr[3] = 0;
    } else {
        /* rebuild the list for this player, then look for the blocking effect code */
        const s32 count = (s32)guest_call(ctx, PSO3_AssistList_Rebuild_802695A4, g_u32(ctx, g_u32(ctx, self + ASSISTCHK_SERVER) + SERVER_ASSIST_LIST), (u32)g_s16(ctx, self + ASSISTCHK_PLAYER));
        ctx->gpr[31] = (u32)count;
        s32 i = 0;
        ctx->gpr[3] = 1;
        for (; i < count; i++) {
            ctx->gpr[30] = (u32)i;
            if (guest_call(ctx, PSO3_AssistList_GetEffectCodeAt_8026925C, g_u32(ctx, g_u32(ctx, self + ASSISTCHK_SERVER) + SERVER_ASSIST_LIST), (u32)i) == ASSIST_CODE_BLOCKING) {
                ctx->gpr[3] = 0;
                break;
            }
            ctx->gpr[3] = 1;
        }
        if (i >= count) ctx->gpr[3] = 1;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define AE_CLIP_PLAYER_SIZE 0x88   /* bytes of a TAeAnimClipPlayer */

/** 8024FA80 PSO3_TAeAnimClipPlayer_Create (28 instructions). If the gate passes, allocates 0x88 bytes and runs the clip-player ctor; returns the object or 0. */
void port_TAeAnimClipPlayer_Create(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4], c = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = a; ctx->gpr[30] = b; ctx->gpr[31] = c;
    if (guest_call(ctx, PSO3_Field28_Bit1_8024F884, a) == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* allocate and construct the player */
        const u32 mem = guest_call(ctx, PSO3_SysAlloc_8002C654, AE_CLIP_PLAYER_SIZE);
        if (mem != 0) guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2_8024F838, mem, a, b, c, 0);
        else ctx->gpr[3] = 0;
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* Ae object (self) fields. */
enum { AEOBJ_MODE = 0xA4,         /* set to 3 = attached to a matrix */
       AEOBJ_MATRIX_PTR = 0x160,  /* the matrix it follows */
       AEOBJ_MATRIX = 0x164,      /* its own translate+RotateY matrix */
       AEOBJ_SCALE = 0xF0, AEOBJ_FIELD_A8 = 0xA8,
       AEOBJ_F32_EC = 0xEC, AEOBJ_F32_F4 = 0xF4, AEOBJ_F32_F8 = 0xF8, AEOBJ_F32_FC = 0xFC,   /* effect defaults written by AttachToMatrix */
              /* f32 scale argument */
       AEOBJ_VEC = 0x194, AEOBJ_HAS_VEC = 0x1A0,
       STK_AEOBJ_MATRIX = 8, STK_AEOBJ_CVT = 0x38 };
#define AEOBJ_POOL_DEG_TO_ANGLE (GUEST_R2 - 0x3F88)   /* f32 182.0444: degrees to Ninja angle units */
#define AEOBJ_POOL_ZERO (GUEST_R2 - 0x3F80)           /* f32 0.0 */
#define AEOBJ_POOL_ONE (GUEST_R2 - 0x3F90)            /* f32 1.0 */

/** 80252548 PSO3_AeObj_AttachToMatrix (64 instructions). Stores a matrix pointer on the object, builds a translate+RotateY matrix into +0x164 and resets the effect fields. */
void port_AeObj_AttachToMatrix(CPUState* ctx) {
    const u32 self = ctx->gpr[3], matrix = ctx->gpr[4], pos = ctx->gpr[5], vec = ctx->gpr[6];
    const double angle = ctx->fpr[1], scale = ctx->fpr[2];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f30 = ctx->fpr[30], saved_f30_ps1 = ctx->ps1[30], saved_f31 = ctx->fpr[31], saved_f31_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->fpr[30] = angle; ctx->fpr[31] = scale;
    ctx->gpr[29] = self; ctx->gpr[30] = pos; ctx->gpr[31] = vec;
    if (matrix != 0) {
        g_w32(ctx, self + AEOBJ_MODE, 3);
        g_w32(ctx, self + AEOBJ_MATRIX_PTR, matrix);
        /* build the matrix: identity, translate by pos, rotate Y by the angle */
        guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, sp + STK_AEOBJ_MATRIX);
        if (pos != 0) {
            set_fpr(ctx, 1, g_f32(ctx, pos)); set_fpr(ctx, 2, g_f32(ctx, pos + 4)); set_fpr(ctx, 3, g_f32(ctx, pos + 8));
            guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, sp + STK_AEOBJ_MATRIX);
        }
        const float k = g_f32(ctx, AEOBJ_POOL_DEG_TO_ANGLE);
        const float prod = (float)(k * (float)angle);
        set_fpr(ctx, 0, prod);
        const u32 rot = a90_g4_fctiw_store(ctx, prod, sp + STK_AEOBJ_CVT);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, sp + STK_AEOBJ_MATRIX, rot);
        guest_call(ctx, PSO3_TCameraCtrl_CopyCameraState, self + AEOBJ_MATRIX, sp + STK_AEOBJ_MATRIX);
        set_fpr(ctx, 1, g_f32(ctx, AEOBJ_POOL_ZERO));
        set_fpr(ctx, 0, g_f32(ctx, AEOBJ_POOL_ONE));
        /* effect fields: 1.0 / scale / 0.0 defaults */
        write_f32(ctx, self + AEOBJ_F32_EC, ctx->fpr[1]);
        write_f32(ctx, self + AEOBJ_SCALE, scale);
        write_f32(ctx, self + AEOBJ_F32_F4, ctx->fpr[0]);
        write_f32(ctx, self + AEOBJ_F32_F8, ctx->fpr[0]);
        write_f32(ctx, self + AEOBJ_F32_FC, ctx->fpr[0]);
        g_w32(ctx, self + AEOBJ_FIELD_A8, 0);
        /* optional extra vector */
        if (vec != 0) {
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + AEOBJ_VEC, vec);
            g_w32(ctx, self + AEOBJ_HAS_VEC, 1);
        } else {
            g_w32(ctx, self + AEOBJ_HAS_VEC, 0);
        }
    }
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = saved_f30_ps1; ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_f31_ps1;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

enum { AELAY_HEADING = 0xD8 };   /* TCAeLayRader: vec3 (0, 0, 1) turned in place into the heading */
#define AELAY_POOL_ZERO (GUEST_R2 - 0x3E74)   /* f32 0.0 */
#define AELAY_POOL_ONE (GUEST_R2 - 0x3E54)    /* f32 1.0 */

/** 80262C90 PSO3_TCAeLayRader_RenderAndCalcHeading (20 instructions). Renders the frame, stores a 3-float vector at +0xD8 and runs Nj_CalcVector on it in place. */
void port_TCAeLayRader_RenderAndCalcHeading(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TCAeFrm_Render_8021DEB0, self);
    /* heading vector (0, 0, 1), then Nj_CalcVector transforms it in place */
    set_fpr(ctx, 1, g_f32(ctx, AELAY_POOL_ZERO));
    set_fpr(ctx, 0, g_f32(ctx, AELAY_POOL_ONE));
    write_f32(ctx, self + AELAY_HEADING, ctx->fpr[1]);
    write_f32(ctx, self + AELAY_HEADING + 4, ctx->fpr[1]);
    write_f32(ctx, self + AELAY_HEADING + 8, ctx->fpr[0]);
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, self + AELAY_HEADING, self + AELAY_HEADING);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { IDENT_LOSS_RATING = 0x364 };   /* identity record: the loss-rating display value */

/** 802A1344 PSO3_BattleStats_GetLossRatingDisplay (42 instructions). Stores the loss-rating display value into each identity record's +0x364: for every player in a scene-0E battle, else only for identity 0xFFFF / stats 0. */
void port_BattleStats_GetLossRatingDisplay(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* scene-0E battle: every player; otherwise only the local identity */
    if (guest_call(ctx, PSO3_Battle_IsScene0EAnd440CIs1) != 0) {
        u32 i = 0;
        ctx->gpr[30] = i;
        for (;;) {
            const u32 n = guest_call(ctx, PSO3_GetGlobal7A98);
            if (!((s32)i < (s32)n)) break;
            const u32 id = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, i);
            ctx->gpr[31] = id;
            const u32 stats = guest_call(ctx, PSO3_GetBattleStats, i);
            if (id != 0 && stats != 0) {
                const u32 v = guest_call(ctx, PSO3_LossRating_GetDisplay, stats);
                g_w32(ctx, id + IDENT_LOSS_RATING, v);
            }
            i++;
            ctx->gpr[30] = i;
        }
    } else {
        const u32 id = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0xFFFF);
        ctx->gpr[31] = id;
        const u32 stats = guest_call(ctx, PSO3_GetBattleStats, 0);
        if (id != 0 && stats != 0) {
            const u32 v = guest_call(ctx, PSO3_LossRating_GetDisplay, stats);
            g_w32(ctx, id + IDENT_LOSS_RATING, v);
        }
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802B52FC PSO3_TWindowMessageScrollBar_Render (26 instructions). Builds the scrolled draw params, dispatches, updates window parts and draws the scrollbar if present. */
void port_TWindowMessageScrollBar_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    /* draw params for the scrolled window, then dispatch and refresh the window parts */
    const u32 params = guest_call(ctx, PSO3_TWindow_BuildDrawParamsScrolled, self);
    ctx->gpr[31] = params;
    guest_call(ctx, PSO3_TWindow_DispatchByFlag80000, self, params);
    guest_call(ctx, PSO3_WinParts_UpdateAll, self, self + WMENU_PARTS, params);
    /* draw the scrollbar when there is one */
    const u32 bar = g_u32(ctx, self + WMSG_SCROLLBAR);
    ctx->gpr[3] = bar;
    if (bar != 0) guest_call(ctx, PSO3_TWindowMenu_DrawScrollbarIfNeeded, bar, params, self + WMENU_SCROLL_STATE);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Tutorial window frame / tooltip drawing: stack slots shared by the functions below. */
enum { STK_TW_TEXTPOS = 8,      /* vec2: where the text is drawn */
       STK_TW_SCREEN = 0x10,    /* vec2: the anchor projected to the screen (Nj_CalcPoint result) */
       STK_TW_ANCHOR = 0x1C,    /* vec3: the world-space anchor copied from a data record */
       STK_TW_TIPTEXT = 0x28 }; /* the formatted tooltip text buffer */
/* r2 pool constants. */
#define TW_POOL_ZERO (GUEST_R2 - 0x3818)       /* f32 0.0 */
#define TW_POOL_SCREEN_W (GUEST_R2 - 0x3814)   /* f32 640.0: frame width */
#define TW_POOL_SCREEN_H (GUEST_R2 - 0x3810)   /* f32 480.0: frame height */
#define TW_POOL_0_8 (GUEST_R2 - 0x380C)        /* f32 0.8 */
#define TW_POOL_1000 (GUEST_R2 - 0x3808)       /* f32 1000.0 */
#define TW_POOL_10000 (GUEST_R2 - 0x37EC)      /* f32 10000.0 */
#define TW_POOL_2_0 (GUEST_R2 - 0x37E8)        /* f32 2.0 */
#define TW_POOL_0_5 (GUEST_R2 - 0x37E0)        /* f32 0.5 */
#define TW_POOL_EMPTY_STR (GUEST_R2 - 0x37E4)  /* the empty string "" */
/* data records: the anchor (3 f32) and the text position (2 f32) of each frame */
#define TW_ANCHOR_B G_TW_ANCHOR_B
#define TW_TEXTPOS_B G_TW_TEXTPOS_B
#define TW_ANCHOR_A G_TW_ANCHOR_A
#define TW_TEXTPOS_A G_TW_TEXTPOS_A
#define TW_ANCHOR_WRAP G_TW_ANCHOR_WRAP
#define TW_TEXTPOS_WRAP G_TW_TEXTPOS_WRAP
#define TW_ANCHOR_DOWNLOAD G_TW_ANCHOR_DOWNLOAD
#define TW_TEXTPOS_DOWNLOAD G_TW_TEXTPOS_DOWNLOAD
#define TW_ANCHOR_CURSOR G_TW_ANCHOR_CURSOR
#define TW_TEXTPOS_CURSOR G_TW_TEXTPOS_CURSOR
#define TW_ANCHOR_FILE G_TW_ANCHOR_FILE
#define TW_TEXTPOS_FILE G_TW_TEXTPOS_FILE
#define TW_STR_DOWNLOAD_FILE G_TW_STR_DOWNLOAD_FILE   /* "\n(Download File)" */
#define TW_FMT_TOOLTIP G_TW_FMT_TOOLTIP         /* "%s\n%s%s" */
#define TW_COLOR_BLACK 0xFF000000u
#define TW_COLOR_WHITE 0xFFFFFFFFu
/* the window object (win/obj/owner) the tooltips read, and the layout record table (self + 4) */
enum { TWWIN_LIST = 0x90,         /* -> the file / card list object */
       TWWIN_SELECTED = 0x28,     /* selected entry index in that list */
       TWWIN_ALPHA = 0x34,        /* fade alpha 0..255 */
       TWWIN_X = 0x3C, TWWIN_Y = 0x40, TWWIN_TEXT_HEIGHT = 0x44,
       TWWIN_FADE = 0x84, TWWIN_FIELD_38 = 0x38,
       PINFO_READY = 0x78,        /* same field as PINFO_READY in stage_comp_107.c */
               /* f32 fade factor */
       TWSCR_RECORDS = 4,         /* self -> array of layout records */
       TWREC_SIZE = 0x3C, TWREC_X = 8, TWREC_Y = 0xC };

/** 802B71E8 PSO3_TutorialWindow_DrawTextFrameB (54 instructions). Computes a screen point from a 3-float constant, draws the tutorial frame there and prints string 0x25 in it. */
void port_TutorialWindow_DrawTextFrameB(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* project the world anchor to the screen */
    const u32 src = TW_ANCHOR_B;
    g_w32(ctx, sp + STK_TW_ANCHOR, g_u32(ctx, src));
    g_w32(ctx, sp + STK_TW_ANCHOR + 4, g_u32(ctx, src + 4));
    g_w32(ctx, sp + STK_TW_ANCHOR + 8, g_u32(ctx, src + 8));
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_TW_ANCHOR, sp + STK_TW_SCREEN);
    /* draw the frame (full screen size) and give it the text position */
    ctx->gpr[31] = guest_call(ctx, PSO3_TutorialWindow_DrawFrame);
    set_fpr(ctx, 1, g_f32(ctx, TW_POOL_ZERO));
    set_fpr(ctx, 3, g_f32(ctx, TW_POOL_SCREEN_W));
    set_fpr(ctx, 2, ctx->fpr[1]);
    set_fpr(ctx, 4, g_f32(ctx, TW_POOL_SCREEN_H));
    guest_call(ctx, PSO3_Obj_SetVec3C, ctx->gpr[31]);
    {
        const u32 src2 = TW_TEXTPOS_B;
        set_fpr(ctx, 3, g_f32(ctx, sp + STK_TW_SCREEN));
        set_fpr(ctx, 0, g_f32(ctx, sp + STK_TW_SCREEN + 4));
        g_w32(ctx, sp + STK_TW_TEXTPOS, g_u32(ctx, src2));
        set_fpr(ctx, 1, g_f32(ctx, TW_POOL_0_8));
        g_w32(ctx, sp + STK_TW_TEXTPOS + 4, g_u32(ctx, src2 + 4));
        set_fpr(ctx, 2, g_f32(ctx, TW_POOL_1000));
        write_f32(ctx, sp + STK_TW_TEXTPOS, ctx->fpr[3]);
        write_f32(ctx, sp + STK_TW_TEXTPOS + 4, ctx->fpr[0]);
        guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, ctx->gpr[31], 1, 0);
    }
    {
        /* print string 0x25 / 1 in black */
        const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x25, 1);
        set_fpr(ctx, 1, g_f32(ctx, TW_POOL_1000));
        set_fpr(ctx, 2, g_f32(ctx, TW_POOL_ZERO));
        guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + STK_TW_TEXTPOS, text, TW_COLOR_BLACK, 0);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802B72C0 PSO3_TutorialWindow_DrawTextFrameA (54 instructions). Draws the tutorial frame and the text string 0x25/0. */
void port_TutorialWindow_DrawTextFrameA(CPUState* ctx) {
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* project the world anchor to the screen */
    const u32 src = TW_ANCHOR_A;
    g_w32(ctx, sp + STK_TW_ANCHOR, g_u32(ctx, src));
    g_w32(ctx, sp + STK_TW_ANCHOR + 4, g_u32(ctx, src + 4));
    g_w32(ctx, sp + STK_TW_ANCHOR + 8, g_u32(ctx, src + 8));
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_TW_ANCHOR, sp + STK_TW_SCREEN);
    /* draw the frame (full screen size) and give it the text position */
    const u32 frame = guest_call(ctx, PSO3_TutorialWindow_DrawFrame);
    ctx->gpr[31] = frame;
    const float f1 = g_f32(ctx, TW_POOL_ZERO);
    set_fpr(ctx, 1, f1); set_fpr(ctx, 2, f1);
    set_fpr(ctx, 3, g_f32(ctx, TW_POOL_SCREEN_W));
    set_fpr(ctx, 4, g_f32(ctx, TW_POOL_SCREEN_H));
    guest_call(ctx, PSO3_Obj_SetVec3C, frame);
    const u32 src2 = TW_TEXTPOS_A;
    const float f3 = g_f32(ctx, sp + STK_TW_SCREEN);
    const float f0 = g_f32(ctx, sp + STK_TW_SCREEN + 4);
    g_w32(ctx, sp + STK_TW_TEXTPOS, g_u32(ctx, src2));
    g_w32(ctx, sp + STK_TW_TEXTPOS + 4, g_u32(ctx, src2 + 4));
    write_f32(ctx, sp + STK_TW_TEXTPOS, f3);
    write_f32(ctx, sp + STK_TW_TEXTPOS + 4, f0);
    set_fpr(ctx, 3, f3); set_fpr(ctx, 0, f0);
    set_fpr(ctx, 1, g_f32(ctx, TW_POOL_0_8));
    set_fpr(ctx, 2, g_f32(ctx, TW_POOL_1000));
    guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, frame, 1, 0);
    /* print string 0x25 / 0 in black */
    const u32 str = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x25, 0);
    set_fpr(ctx, 1, g_f32(ctx, TW_POOL_1000));
    set_fpr(ctx, 2, g_f32(ctx, TW_POOL_ZERO));
    guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + STK_TW_TEXTPOS, str, TW_COLOR_BLACK, 0);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 802B78DC PSO3_TutorialWindow_DrawWrappedText (131 instructions). Positions the tutorial frame from the layout rect, then draws the wrapped text and stores its height. */
void port_TutorialWindow_DrawWrappedText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4], win = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[29] = win; ctx->gpr[30] = self; ctx->gpr[28] = index;
    const u32 obj = g_u32(ctx, win + TWWIN_LIST);
    ctx->gpr[31] = obj;
    /* only when the list object is in the right state and the window is not locked */
    if (guest_call(ctx, PSO3_Object_Check4cIs4, obj) != 0 && g_u32(ctx, win + PINFO_READY) == 0) {
        /* project the anchor, then take the layout record of this index and place the window at its x/y */
        const u32 src = TW_ANCHOR_WRAP;
        const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
        g_w32(ctx, sp + STK_TW_ANCHOR, w0); g_w32(ctx, sp + STK_TW_ANCHOR + 4, w1); g_w32(ctx, sp + STK_TW_ANCHOR + 8, w2);
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_TW_ANCHOR, sp + STK_TW_SCREEN);
        const u32 rec = g_u32(ctx, self + TWSCR_RECORDS) + index * TWREC_SIZE;
        const float fx = g_f32(ctx, rec + TWREC_X), fy = g_f32(ctx, rec + TWREC_Y);
        set_fpr(ctx, 1, fx); set_fpr(ctx, 0, fy);
        a90_g4_fctiw_store(ctx, fx, sp + 0x28);
        a90_g4_fctiw_store(ctx, fy, sp + 0x30);
        const u32 ix = g_u32(ctx, sp + 0x2C), iy = g_u32(ctx, sp + 0x34);
        ctx->gpr[30] = ix; ctx->gpr[28] = iy;
        g_w32(ctx, win + TWWIN_X, ix);
        g_w32(ctx, win + TWWIN_Y, iy);
        /* draw the frame at the projected anchor + the record offset */
        const u32 frame = guest_call(ctx, PSO3_TutorialWindow_DrawFrame);
        const u32 hi = 0x43300000u;
        g_w32(ctx, sp + 0x3C, ix ^ 0x80000000u);
        g_w32(ctx, sp + 0x38, hi);
        ctx->gpr[28] = frame;
        const double bias = read_f64(ctx, G_BIAS_80420BC0); /* lis -0x7fbe; addi 0xbc0 */
        set_fpr(ctx, 1, g_f32(ctx, sp + STK_TW_SCREEN));
        g_w32(ctx, sp + 0x44, iy ^ 0x80000000u);
        const double f0a = (float)(read_f64(ctx, sp + 0x38) - bias);
        set_fpr(ctx, 2, g_f32(ctx, sp + STK_TW_SCREEN + 4));
        g_w32(ctx, sp + 0x40, hi);
        set_fpr(ctx, 3, (float)(ctx->fpr[1] + f0a));
        const double f0b = (float)(read_f64(ctx, sp + 0x40) - bias);
        set_fpr(ctx, 4, (float)(ctx->fpr[2] + f0b));
        guest_call(ctx, PSO3_Obj_SetVec3C, frame);

        /* text position inside the frame, with the frame width (win+0x38) taken off */
        const u32 src2 = TW_TEXTPOS_WRAP;
        g_w32(ctx, sp + STK_TW_TEXTPOS, g_u32(ctx, src2));
        g_w32(ctx, sp + STK_TW_TEXTPOS + 4, g_u32(ctx, src2 + 4));
        const double f5 = g_f32(ctx, sp + STK_TW_SCREEN);
        const double f4 = g_f32(ctx, sp + STK_TW_SCREEN + 4);
        write_f32(ctx, sp + STK_TW_TEXTPOS, f5);
        const double f3 = read_f64(ctx, G_BIAS_80420BC0);
        write_f32(ctx, sp + STK_TW_TEXTPOS + 4, f4);
        set_fpr(ctx, 1, g_f32(ctx, TW_POOL_0_8));
        const u32 w38 = g_u32(ctx, win + TWWIN_FIELD_38);
        g_w32(ctx, sp + 0x48, hi);
        g_w32(ctx, sp + 0x4C, w38 ^ 0x80000000u);
        double f2 = (float)(read_f64(ctx, sp + 0x48) - f3);
        g_w32(ctx, sp + 0x54, ix ^ 0x80000000u);
        g_w32(ctx, sp + 0x50, hi);
        f2 = (float)(f4 - f2);
        const double f0c = (float)(read_f64(ctx, sp + 0x50) - f3);
        write_f32(ctx, sp + STK_TW_TEXTPOS + 4, f2);
        f2 = (float)(f5 + f0c);
        set_fpr(ctx, 2, f2);
        set_fpr(ctx, 3, f3); set_fpr(ctx, 4, f4); set_fpr(ctx, 5, f5);
        guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, frame, 1, 0);

        /* entry text: alpha = fade * window alpha, drawn white, then its wrapped height is stored back */
        const u32 entry = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk7, obj, g_u32(ctx, win + TWWIN_SELECTED));
        ctx->gpr[28] = entry;
        if (entry != 0) {
            const u32 w34 = g_u32(ctx, win + TWWIN_ALPHA);
            g_w32(ctx, sp + 0x50, hi);
            g_w32(ctx, sp + 0x54, w34 ^ 0x80000000u);
            const float f0d = g_f32(ctx, win + TWWIN_FADE);
            const double v2 = read_f64(ctx, sp + 0x50);
            set_fpr(ctx, 1, g_f32(ctx, TW_POOL_10000));
            const double f3b = (float)(v2 - bias);
            set_fpr(ctx, 2, g_f32(ctx, TW_POOL_2_0));
            set_fpr(ctx, 3, f3b);
            const double f0e = (float)(f3b * f0d);
            set_fpr(ctx, 0, f0e);
            const u32 alpha = a90_g4_fctiw_store(ctx, f0e, sp + 0x48);
            const u32 color = (alpha << 24) | 0x00FFFFFFu;
            guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + STK_TW_TEXTPOS, entry, color, 0);
            const u32 height = guest_call(ctx, PSO3_Text_MeasureWrappedHeight, entry, ix, 2);
            g_w32(ctx, win + TWWIN_TEXT_HEIGHT, height);
        }
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/** 802B7B2C PSO3_TutorialWindow_DrawDownloadTooltip (117 instructions). Draws the tutorial frame and a formatted download tooltip for the selected entry. */
void port_TutorialWindow_DrawDownloadTooltip(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4], obj = ctx->gpr[5];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x150);
    ctx->gpr[30] = obj; ctx->gpr[28] = self; ctx->gpr[29] = index;
    const u32 list = g_u32(ctx, obj + TWWIN_LIST);
    ctx->gpr[31] = list;
    /* only when the list object is in the right state */
    if (guest_call(ctx, PSO3_Object_Check4cIs4, list) != 0) {
        const u32 src = TW_ANCHOR_DOWNLOAD;
        g_w32(ctx, sp + STK_TW_ANCHOR, g_u32(ctx, src));
        g_w32(ctx, sp + STK_TW_ANCHOR + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + STK_TW_ANCHOR + 8, g_u32(ctx, src + 8));
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_TW_ANCHOR, sp + STK_TW_SCREEN);
        /* draw the frame and place the tooltip text relative to the selected record */
        const u32 frame = guest_call(ctx, PSO3_TutorialWindow_DrawFrame);
        ctx->gpr[27] = frame;
        const float f1 = g_f32(ctx, TW_POOL_ZERO);
        set_fpr(ctx, 1, f1); set_fpr(ctx, 2, f1);
        set_fpr(ctx, 3, g_f32(ctx, TW_POOL_SCREEN_W));
        set_fpr(ctx, 4, g_f32(ctx, TW_POOL_SCREEN_H));
        guest_call(ctx, PSO3_Obj_SetVec3C, frame);
        const u32 src2 = TW_TEXTPOS_DOWNLOAD;
        const u32 bias_addr = G_BIAS_80420BC0; /* lis -0x7fbe; addi 0xbc0 */
        const u32 ra = g_u32(ctx, src2), rb = g_u32(ctx, src2 + 4);
        const u32 off = index * TWREC_SIZE;
        g_w32(ctx, sp + STK_TW_TEXTPOS, ra);
        const float f3 = g_f32(ctx, sp + STK_TW_SCREEN);
        g_w32(ctx, sp + STK_TW_TEXTPOS + 4, rb);
        const float f0 = g_f32(ctx, sp + STK_TW_SCREEN + 4);
        write_f32(ctx, sp + STK_TW_TEXTPOS, f3);
        const double bias = read_f64(ctx, bias_addr);
        write_f32(ctx, sp + STK_TW_TEXTPOS + 4, f0);
        set_fpr(ctx, 1, g_f32(ctx, TW_POOL_0_8));
        const u32 tbl = g_u32(ctx, self + TWSCR_RECORDS) + off;
        g_w32(ctx, sp + 0x130, 0x43300000u);
        const float v = g_f32(ctx, tbl + TWREC_X);
        u64 conv = 0;
        ppc_fctiw(ctx, (double)v, true, &conv);
        g_w32(ctx, sp + 0x128, (u32)(conv >> 32));
        g_w32(ctx, sp + 0x12C, (u32)conv);
        g_w32(ctx, sp + 0x134, g_u32(ctx, sp + 0x12C) ^ 0x80000000u);
        const double mag = read_f64(ctx, sp + 0x130);
        const float sub = (float)(mag - bias);
        set_fpr(ctx, 0, sub);
        set_fpr(ctx, 3, f3);
        set_fpr(ctx, 2, (float)((double)f3 + (double)sub));
        guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, frame, 1, 0);
        /* look up the entry text and the "(Download File)" label */
        const u32 entry = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk8, list, g_u32(ctx, obj + TWWIN_SELECTED));
        ctx->gpr[27] = entry;
        const u32 label = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x25, 2);
        ctx->gpr[29] = label;
        u32 s28 = TW_STR_DOWNLOAD_FILE;
        ctx->gpr[28] = s28;
        /* format "<name>\n<label>" (the label only when the entry is a file) and draw it in the window alpha */
        if (entry != 0 && label != 0) {
            if (guest_call(ctx, PSO3_CardList_GetEntry88_Thunk4, list, g_u32(ctx, obj + TWWIN_SELECTED)) == 0) s28 = TW_POOL_EMPTY_STR;
            ctx->gpr[28] = s28;
            u32 s6;
            if (guest_call(ctx, PSO3_TFileBrowserList_IsEntryFile, list, 0xFFFFFFFFu) != 0) s6 = label;
            else s6 = TW_POOL_EMPTY_STR;
            ctx->cr &= ~0x02000000u;
            guest_call(ctx, SDK_sprintf, sp + STK_TW_TIPTEXT, TW_FMT_TOOLTIP, entry, s6, s28);
            const u32 attr = g_u32(ctx, obj + TWWIN_ALPHA) << 24;
            set_fpr(ctx, 1, g_f32(ctx, TW_POOL_1000));
            set_fpr(ctx, 2, g_f32(ctx, TW_POOL_2_0));
            guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + STK_TW_TEXTPOS, sp + STK_TW_TIPTEXT, attr, 0);
        } else {
            ctx->gpr[3] = label;
        }
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x150);
}

/** 802B7D00 PSO3_TPagedInfoScreen_DrawCursorLabel (85 instructions). When the page object accepts, draws a frame and a text label centred on a list entry's width. */
void port_TPagedInfoScreen_DrawCursorLabel(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4], owner = ctx->gpr[5];
    const u32 saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[29] = owner;
    ctx->gpr[27] = self;
    ctx->gpr[28] = index;
    ctx->gpr[31] = g_u32(ctx, owner + TWWIN_LIST);
    const u32 list = ctx->gpr[31];
    /* only when the list object is in the right state */
    if (guest_call(ctx, PSO3_Object_Check4cIs4, list)) {
        const u32 src = TW_ANCHOR_CURSOR;
        g_w32(ctx, sp + STK_TW_ANCHOR, g_u32(ctx, src));
        g_w32(ctx, sp + STK_TW_ANCHOR + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + STK_TW_ANCHOR + 8, g_u32(ctx, src + 8));
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_TW_ANCHOR, sp + STK_TW_SCREEN);
        ctx->gpr[30] = guest_call(ctx, PSO3_TutorialWindow_DrawFrame);
        set_fpr(ctx, 1, g_f32(ctx, TW_POOL_ZERO));
        set_fpr(ctx, 3, g_f32(ctx, TW_POOL_SCREEN_W));
        set_fpr(ctx, 2, ctx->fpr[1]);
        set_fpr(ctx, 4, g_f32(ctx, TW_POOL_SCREEN_H));
        guest_call(ctx, PSO3_Obj_SetVec3C, ctx->gpr[30]);
        /* the layout record of this index, and the entry text (its width centres the label) */
        const u32 entry = g_u32(ctx, self + TWSCR_RECORDS) + index * TWREC_SIZE;
        ctx->gpr[31] = entry;
        ctx->gpr[29] = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk6, list, g_u32(ctx, owner + TWWIN_SELECTED));
        const s32 width = (s32)guest_call(ctx, PSO3_Text_MeasureWidth, ctx->gpr[29]);
        const u32 half = (u32)(width / 2);   /* srawi 1; addze */
        g_w32(ctx, sp + 0x2C, half ^ 0x80000000u);
        g_w32(ctx, sp + 0x28, 0x43300000u);
        ctx->fpr[1] = read_f64(ctx, G_BIAS_80420BC0);   /* lis -0x7fbe; lfd 0xbc0 */
        set_fpr(ctx, 3, g_f32(ctx, entry + TWREC_X));
        const u32 src2 = TW_TEXTPOS_CURSOR;
        ctx->fpr[0] = read_f64(ctx, sp + 0x28);
        set_fpr(ctx, 2, g_f32(ctx, TW_POOL_0_5));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
        set_fpr(ctx, 4, g_f32(ctx, sp + STK_TW_SCREEN));
        g_w32(ctx, sp + STK_TW_TEXTPOS, g_u32(ctx, src2));
        {   /* fmsubs f1 = f3*f2 - f0 */
            double value;
            if (ppc_fma(ctx, ctx->fpr[3], ctx->fpr[2], ctx->fpr[0], true, true, false, &value)) set_fpr(ctx, 1, value);
        }
        set_fpr(ctx, 2, g_f32(ctx, sp + STK_TW_SCREEN + 4));
        set_fpr(ctx, 0, g_f32(ctx, TW_POOL_2_0));
        g_w32(ctx, sp + STK_TW_TEXTPOS + 4, g_u32(ctx, src2 + 4));
        set_fpr(ctx, 3, (float)(ctx->fpr[4] + ctx->fpr[1]));
        set_fpr(ctx, 1, g_f32(ctx, TW_POOL_0_8));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] - ctx->fpr[0]));
        set_fpr(ctx, 2, g_f32(ctx, TW_POOL_1000));
        write_f32(ctx, sp + STK_TW_SCREEN, ctx->fpr[3]);
        write_f32(ctx, sp + STK_TW_SCREEN + 4, ctx->fpr[0]);
        write_f32(ctx, sp + STK_TW_TEXTPOS, ctx->fpr[3]);
        write_f32(ctx, sp + STK_TW_TEXTPOS + 4, ctx->fpr[0]);
        /* x = record x - half the text width * 0.5 scale; y = text y - 2.0; then draw the white label */
        guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, ctx->gpr[30], 1, 0);
        set_fpr(ctx, 1, g_f32(ctx, TW_POOL_1000));
        set_fpr(ctx, 2, g_f32(ctx, TW_POOL_ZERO));
        guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + STK_TW_TEXTPOS, ctx->gpr[29], TW_COLOR_WHITE, 0);
    }
    ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 802B7E54 PSO3_TutorialWindow_DrawFileTooltip (70 instructions). For a file entry in the browser list, draws the tooltip frame and the entry's text in the owner's alpha colour. */
void port_TutorialWindow_DrawFileTooltip(CPUState* ctx) {
    const u32 owner = ctx->gpr[5];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[29] = owner;
    ctx->gpr[31] = g_u32(ctx, owner + TWWIN_LIST);
    const u32 list = ctx->gpr[31];
    /* only for a file entry of a ready list */
    if (guest_call(ctx, PSO3_Object_Check4cIs4, list) && guest_call(ctx, PSO3_TFileBrowserList_IsEntryFile, list, 0xFFFFFFFFu)) {
        const u32 src = TW_ANCHOR_FILE;
        g_w32(ctx, sp + STK_TW_ANCHOR, g_u32(ctx, src));
        g_w32(ctx, sp + STK_TW_ANCHOR + 4, g_u32(ctx, src + 4));
        g_w32(ctx, sp + STK_TW_ANCHOR + 8, g_u32(ctx, src + 8));
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, sp + STK_TW_ANCHOR, sp + STK_TW_SCREEN);
        ctx->gpr[30] = guest_call(ctx, PSO3_TutorialWindow_DrawFrame);
        set_fpr(ctx, 1, g_f32(ctx, TW_POOL_ZERO));
        set_fpr(ctx, 3, g_f32(ctx, TW_POOL_SCREEN_W));
        set_fpr(ctx, 2, ctx->fpr[1]);
        set_fpr(ctx, 4, g_f32(ctx, TW_POOL_SCREEN_H));
        guest_call(ctx, PSO3_Obj_SetVec3C, ctx->gpr[30]);
        {
            const u32 src2 = TW_TEXTPOS_FILE;
            set_fpr(ctx, 3, g_f32(ctx, sp + STK_TW_SCREEN));
            set_fpr(ctx, 0, g_f32(ctx, sp + STK_TW_SCREEN + 4));
            g_w32(ctx, sp + STK_TW_TEXTPOS, g_u32(ctx, src2));
            g_w32(ctx, sp + STK_TW_TEXTPOS + 4, g_u32(ctx, src2 + 4));
            set_fpr(ctx, 1, g_f32(ctx, TW_POOL_0_8));
            set_fpr(ctx, 2, g_f32(ctx, TW_POOL_1000));
            write_f32(ctx, sp + STK_TW_TEXTPOS, ctx->fpr[3]);
            write_f32(ctx, sp + STK_TW_TEXTPOS + 4, ctx->fpr[0]);
            guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, ctx->gpr[30], 1, 0);
        }
        /* the entry text, drawn in the owner alpha colour (alpha << 24 | 0xFFFFFF) */
        const u32 text = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk5, list, g_u32(ctx, owner + TWWIN_SELECTED));
        if (text) {
            const u32 color = (g_u32(ctx, owner + TWWIN_ALPHA) << 24) | 0x00FFFFFFu;   /* slwi 24; oris 0xff; ori 0xffff */
            set_fpr(ctx, 1, g_f32(ctx, TW_POOL_1000));
            set_fpr(ctx, 2, g_f32(ctx, TW_POOL_ZERO));
            guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + STK_TW_TEXTPOS, text, color, 0);
        } else {
            ctx->gpr[3] = 0;
        }
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/* TPagedInfoScreen fields (self). */
enum { PAGED_LAYERS = 0x1C,         /* 15 layer object pointers */
       PAGED_LAYER_COUNT = 15,
       PAGED_LAYOUT = 0x2C,         /* -> the layout object whose element (+0x1C) holds the sprites */
       PAGED_DETAIL_LAYER = 0x34,   /* -> the detail layer recreated by SetupDetailPage */
       PAGED_ARG = 0x5C,            /* ctor arg 5 */
       PAGED_AE_PACKAGE = 0x64,
       PAGED_FRAME_COUNTER = 0x58, PAGED_PAGE_STATE = 0x60, PAGED_FIELD_68 = 0x68, PAGED_FIELD_6C = 0x6C,   /* names as in paged_info_screen.c */
       PINFO_YAW = 0x74, PAGED_FIELD_7C = 0x7C, PAGED_FIELD_80 = 0x80, PAGED_SELF_FC = 0xFC, PAGED_ARG_100 = 0x100,   /* PINFO_YAW / PINFO_READY: as in stage_comp_107.c */
       PAGED_POS_X = 0x70, PAGED_POS_Y = 0x72,   /* s16 position of the sprite (from its transform) */
       STK_PAGED_RECT = 8,          /* the 4-word sprite rect copied from the data record */
       STK_PAGED_POS = 0x18 };      /* vec2 filled by TAeLayer_DrawTransformed */
#define PAGED_SPRITE_RECT G_PAGED_SPRITE_RECT
#define PAGED_VTABLE G_PAGED_VTABLE_804807C0

/** 802B9064 PSO3_TPagedInfoScreen_SetupDetailPage (97 instructions). Recreates the detail layer, positions the sprite and stores its draw callback. */
void port_TPagedInfoScreen_SetupDetailPage(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    ctx->gpr[31] = self;
    /* drop the old detail layer, if any */
    u32 layer = g_u32(ctx, self + PAGED_DETAIL_LAYER);
    ctx->gpr[3] = layer;
    if (layer) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, layer);
        g_w32(ctx, self + PAGED_DETAIL_LAYER, 0);
    }
    /* create the new detail layer and mark it */
    layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + PAGED_AE_PACKAGE), 0xB6, 1);
    g_w32(ctx, self + PAGED_DETAIL_LAYER, layer);
    guest_call(ctx, PSO3_CardObjFlags_Set80, g_u32(ctx, self + PAGED_DETAIL_LAYER) + AE_ELEM);
    const u32 src = PAGED_SPRITE_RECT;
    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8), w3 = g_u32(ctx, src + 12);
    g_w32(ctx, sp + STK_PAGED_RECT, w0); g_w32(ctx, sp + STK_PAGED_RECT + 4, w1); g_w32(ctx, sp + STK_PAGED_RECT + 8, w2); g_w32(ctx, sp + STK_PAGED_RECT + 0xC, w3);
    guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, g_u32(ctx, self + PAGED_DETAIL_LAYER) + AE_ELEM, sp + STK_PAGED_RECT);
    u32 r5 = g_u32(ctx, self + PAGED_DETAIL_LAYER);
    if (r5) r5 += AE_ELEM;
    /* attach the layer as a sprite and read the position of the transformed sprite 0x41 / 0x43 */
    guest_call(ctx, PSO3_LayoutElem_SetAeSprite, g_u32(ctx, self + PAGED_LAYOUT) + AE_ELEM, 0x27, r5, 0);
    guest_call(ctx, PSO3_TAeLayer_DrawTransformed_8024ED4C, g_u32(ctx, self + PAGED_LAYOUT) + AE_ELEM, 0x41, sp + STK_PAGED_POS);
    set_fpr(ctx, 0, g_f32(ctx, sp + STK_PAGED_POS));
    g_w16(ctx, self + PAGED_POS_X, a90_g3_cvt(ctx, 0, ctx->fpr[0], sp + 0x48));
    set_fpr(ctx, 0, g_f32(ctx, sp + STK_PAGED_POS + 4));
    g_w16(ctx, self + PAGED_POS_Y, a90_g3_cvt(ctx, 0, ctx->fpr[0], sp + 0x50));
    guest_call(ctx, PSO3_TAeLayer_DrawTransformed_8024ED4C, g_u32(ctx, self + PAGED_LAYOUT) + AE_ELEM, 0x43, sp + STK_PAGED_POS);
    const s32 h = g_s16(ctx, self + PAGED_POS_Y);
    g_w32(ctx, sp + 0x58, 0x43300000u);
    set_fpr(ctx, 2, g_f32(ctx, sp + STK_PAGED_POS + 4));
    g_w32(ctx, sp + 0x5C, (u32)h ^ 0x80000000u);
    ctx->fpr[1] = read_f64(ctx, G_BIAS_80420BC0 /* lis -0x7fbe; addi 0xbc0 */);
    ctx->fpr[0] = read_f64(ctx, sp + 0x58);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] - ctx->fpr[0]));
    g_w32(ctx, self + PAGED_FIELD_7C, a90_g3_cvt(ctx, 0, ctx->fpr[0], sp + 0x60));
    /* reset the scroll state and hook the entry-list draw callback */
    g_w32(ctx, self + PINFO_YAW, 0);
    g_w32(ctx, self + PINFO_READY, 0);
    g_w32(ctx, self + PAGED_FIELD_80, 0);
    g_w32(ctx, self + PAGED_ARG_100, g_u32(ctx, self + PAGED_ARG));
    g_w32(ctx, self + PAGED_SELF_FC, self);
    guest_call(ctx, PSO3_LayoutElem_SetDrawCallback_8024EF14, g_u32(ctx, self + PAGED_LAYOUT) + AE_ELEM, 0x41, PSO3_TPagedInfoScreen_DrawEntryList /* lis -0x7fd5; addi 0x7398 */, self + PAGED_POS_X);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/** 802B9740 PSO3_TPagedInfoScreen_DeleteLayers (23 instructions). Marks the 15 layer objects at +0x1C for deletion and clears their slots. */
void port_TPagedInfoScreen_DeleteLayers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[27] = self; ctx->gpr[30] = 0;
    for (u32 i = 0; i < PAGED_LAYER_COUNT; i++) {
        const u32 slot = self + PAGED_LAYERS + i * 4;
        ctx->gpr[28] = i; ctx->gpr[31] = i * 4; ctx->gpr[29] = PAGED_LAYERS + i * 4;
        const u32 obj = g_u32(ctx, slot);
        ctx->gpr[3] = obj;
        if (obj != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
            g_w32(ctx, slot, 0);
        }
    }
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802B9830 PSO3_TPagedInfoScreen_Ctor (35 instructions). Base-object ctor, sets the vtable, clears the fields and 15-word table, stores arg5 at +0x5C and creates the AE package. Returns self. */
void port_TPagedInfoScreen_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg5 = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + TOBJ_VTABLE, PAGED_VTABLE);   /* lis -0x7fb8; addi 0x7c0 */
    g_w32(ctx, self + PAGED_FRAME_COUNTER, 0);
    g_w32(ctx, self + PAGED_AE_PACKAGE, 0);
    g_w32(ctx, self + PAGED_FIELD_68, 0);
    /* clear the layer table and the other fields */
    for (u32 i = 0; i < PAGED_LAYER_COUNT; i++) g_w32(ctx, self + PAGED_LAYERS + i * 4, 0);
    g_w32(ctx, self + PAGED_ARG, arg5);
    g_w32(ctx, self + PAGED_FIELD_6C, 0);
    g_w32(ctx, self + PAGED_PAGE_STATE, 0);
    /* create the AE package, then init the fields at +0xE0 */
    guest_call(ctx, PSO3_AePackage_CreateForCbMapSel, self);
    guest_call(ctx, PSO3_Object_InitFieldsE0, self);
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Fade-by-distance objects: the table of 64 object pointers and their fields. */
#define SCRDIST_TABLE G_SCRDIST_TABLE      /* -> u32[64] object pointers (0 = unused) */
enum { SCRDIST_COUNT = 0x40,
       SCRDIST_POS = 0x38,       /* vec3 world position */
       SCRDIST_RADIUS = 0x68, SCRDIST_INNER = 0x6C,
       SCRDIST_KIND = 0x84,      /* 0 or 1 selects how the distance is measured */
       SCRDIST_MATRIX = 0xB0 };
#define SCRDIST_POOL_ONE (GUEST_R2 - 0x3728)     /* f32 1.0 */
#define SCRDIST_POOL_ZERO (GUEST_R2 - 0x3724)    /* f32 0.0 */
#define SCRDIST_POOL_EIGHT (GUEST_R2 - 0x3720)   /* f32 8.0: width of the fade band */
#define SCRDIST_POOL_EIGHTH (GUEST_R2 - 0x371C)  /* f32 0.125: 1 / band width */

/** 802BD374 PSO3_Obj_CalcScreenDistance (122 instructions). Scans 64 objects and returns a fade factor from their screen-space distance to the given point. */
void port_Obj_CalcScreenDistance(CPUState* ctx) {
    const u32 pa = ctx->gpr[3], pb = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f30 = ctx->fpr[30], saved_f30_ps1 = ctx->ps1[30], saved_f31 = ctx->fpr[31], saved_f31_ps1 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x80);
    if (g_u32(ctx, SCRDIST_TABLE) == 0) {
        set_fpr(ctx, 1, g_f32(ctx, SCRDIST_POOL_ONE));
    } else {
        /* f31 = the fade factor (starts at 1.0), f30 = the distance to the object */
        double f31 = g_f32(ctx, SCRDIST_POOL_ONE);
        double f30 = 0;
        const float f3 = g_f32(ctx, pa), f2 = g_f32(ctx, pa + 4), f1 = g_f32(ctx, pa + 8);
        write_f32(ctx, sp + 0x44, (float)(f3 - g_f32(ctx, pb)));
        write_f32(ctx, sp + 0x48, (float)(f2 - g_f32(ctx, pb + 4)));
        const float dz = (float)(f1 - g_f32(ctx, pb + 8));
        write_f32(ctx, sp + 0x38, f3);
        write_f32(ctx, sp + 0x3C, f2);
        write_f32(ctx, sp + 0x4C, dz);
        write_f32(ctx, sp + 0x40, f1);
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        u32 i = 0, off = 0;
        ctx->gpr[29] = 0; ctx->gpr[31] = 0;
        /* every object in front of the camera scales the factor by how deep the point is inside its fade band */
        for (; (s32)i < SCRDIST_COUNT; i++, off += 4) {
            ctx->gpr[29] = i; ctx->gpr[31] = off;
            const u32 obj = g_u32(ctx, g_u32(ctx, SCRDIST_TABLE) + off);
            ctx->gpr[30] = obj;
            if (obj == 0) continue;
            guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, obj + SCRDIST_POS, sp + 0x2C);
            const float depth = g_f32(ctx, sp + 0x34);
            const float zero = g_f32(ctx, SCRDIST_POOL_ZERO);
            set_fpr(ctx, 1, depth); set_fpr(ctx, 0, zero);
            if (depth > zero || depth == zero) continue;
            const s32 kind = g_s32(ctx, obj + SCRDIST_KIND);
            if (kind == 1) {
                guest_call(ctx, 0x80390510u, obj + SCRDIST_POS, sp + 0x38, sp + 8);
                const double r1 = ctx->fpr[1];
                const float r2 = g_f32(ctx, obj + SCRDIST_RADIUS);
                const float c20 = g_f32(ctx, SCRDIST_POOL_EIGHT);
                const float lim = (float)(r2 - c20);
                if (r1 < lim) {
                    f31 = g_f32(ctx, SCRDIST_POOL_ZERO);
                    continue;
                }
                if (!(r1 < r2)) continue;
                const float d = (float)(r1 - lim);
                const float m = (float)(d * g_f32(ctx, SCRDIST_POOL_EIGHTH));
                f31 = (float)(f31 * m);
            } else if (kind == 0) {
                guest_call(ctx, 0x803900D4u, obj + SCRDIST_MATRIX, sp + 0x38, sp + 0x20, sp + 0x14);
                f30 = ctx->fpr[1];
                guest_call(ctx, PSO3_Nj_Vec3_Distance_803906A8, obj + SCRDIST_POS, sp + 0x20);
                const double dist = ctx->fpr[1];
                const float g2 = g_f32(ctx, obj + SCRDIST_INNER), g3 = g_f32(ctx, obj + SCRDIST_RADIUS);
                const float sum = (float)(g2 + g3);
                if (!(dist < sum)) continue;
                float g4 = g_f32(ctx, SCRDIST_POOL_ONE);
                if (dist > g2) {
                    const float q = (float)((float)(dist - g2) / g3);
                    g4 = (float)(g4 - q);
                }
                const float h1 = (float)(g3 * g4);
                const float h0 = (float)(h1 - g_f32(ctx, SCRDIST_POOL_EIGHT));
                if (f30 < h0) {
                    f31 = g_f32(ctx, SCRDIST_POOL_ZERO);
                    continue;
                }
                if (!(f30 < h1)) continue;
                const float e1 = (float)(f30 - h0);
                const float e0 = g_f32(ctx, SCRDIST_POOL_ZERO);
                if (!(e1 > e0 || e1 == e0)) continue;
                const float m = (float)(e1 * g_f32(ctx, SCRDIST_POOL_EIGHTH));
                f31 = (float)(f31 * m);
            }
        }
        /* result in f1 */
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        set_fpr(ctx, 1, f31);
    }
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = saved_f30_ps1; ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_f31_ps1;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x80);
}

/* TCCTitleSelPlayerSide fields (self). */
enum { TCSEL_ELEM = 0x6C,      /* -> the layout element (0 = not created yet) */
       TCSEL_BOX_A = 0x9C, TCSEL_BOX_B = 0xAC,     /* two text-box records of 0x10 bytes */
       TCSEL_BOX_COLOR = 4, TCSEL_BOX_VALUE = 0xC,
       TCSEL_VALUE_A = 0xE8, TCSEL_VALUE_B = 0xEC,
       TCSEL_ALPHA_A = 0xF0, TCSEL_ALPHA_B = 0xF4,
       TCSEL_FADE = 0xDC,      /* -> the fade object */
       TCSEL_VARIANT_SIZE = 0x18, TCSEL_VARIANT_TEXT_A = 8, TCSEL_VARIANT_TEXT_B = 0xC };
#define TCSEL_VARIANT_TABLE G_TSEL_TABLE_TEXT   /* per layout variant: text pointers for the two boxes */
#define FADE_OBJ_SIZE 0x4C                /* bytes of the fade object (TObj8047f230) */
#define FADE_FRAMES 0xF

/** 802C7694 PSO3_TCCTitleSelPlayerSide_Render (50 instructions). When the layout element exists, copies the two colours/values into the text-box records and sets both text boxes from the layout-variant table. */
void port_TCCTitleSelPlayerSide_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + TCSEL_ELEM)) {
        /* the layout variant picks the texts; colours are alpha << 24 | 0xFFFFFF */
        const u32 variant = guest_call(ctx, PSO3_TCCTitleSelPlayerSide_GetLayoutVariant, self);
        g_w32(ctx, self + TCSEL_BOX_A + TCSEL_BOX_COLOR, (g_u32(ctx, self + TCSEL_ALPHA_A) << 24) | 0x00FFFFFFu);
        g_w32(ctx, self + TCSEL_BOX_B + TCSEL_BOX_COLOR, (g_u32(ctx, self + TCSEL_ALPHA_B) << 24) | 0x00FFFFFFu);
        g_w32(ctx, self + TCSEL_BOX_A + TCSEL_BOX_VALUE, g_u32(ctx, self + TCSEL_VALUE_A));
        g_w32(ctx, self + TCSEL_BOX_B + TCSEL_BOX_VALUE, g_u32(ctx, self + TCSEL_VALUE_B));
        /* set both text boxes on the layout element (the element sits at +0x1C of the object) */
        u32 elem = g_u32(ctx, self + TCSEL_ELEM);
        if (elem) elem += 0x1C;
        ctx->gpr[30] = variant * TCSEL_VARIANT_SIZE;
        const u32 table = TCSEL_VARIANT_TABLE + variant * TCSEL_VARIANT_SIZE;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, g_u32(ctx, table + TCSEL_VARIANT_TEXT_A), self + TCSEL_BOX_A);
        elem = g_u32(ctx, self + TCSEL_ELEM);
        if (elem) elem += 0x1C;
        guest_call(ctx, PSO3_LayoutElem_SetTextBoxed_80224D64, elem, g_u32(ctx, table + TCSEL_VARIANT_TEXT_B), self + TCSEL_BOX_B);
    }
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C775C PSO3_TCCTitleSelPlayerSide_State3_FadeOut (32 instructions). On first frame allocates a fade object, starts a 15-frame fade, then goes to state 4 when the fade is done. */
void port_TCCTitleSelPlayerSide_State3_FadeOut(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* first frame of the state: create the fade object and start a fade-out */
    if (guest_call(ctx, PSO3_TCCMenuSeqBase_IsStateJustChanged, self) != 0) {
        u32 fade = guest_call(ctx, PSO3_Heap_Alloc_80134514, FADE_OBJ_SIZE);
        if (fade != 0) fade = guest_call(ctx, PSO3_TObj8047f230_Ctor, fade, self);
        g_w32(ctx, self + TCSEL_FADE, fade);
        guest_call(ctx, PSO3_UiFade_Start, g_u32(ctx, self + TCSEL_FADE), 0, FADE_FRAMES);
    }
    /* when the fade has finished go to state 4 */
    if (guest_call(ctx, PSO3_Field20_IsZero, g_u32(ctx, self + TCSEL_FADE)) == 0)
        guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TCCPlayerTexLoad fields (self). */
enum { TEXLOAD_BIG_BUF = 0x1C,    /* 0x8000-byte read buffer */
       TEXLOAD_STATE = 0x20,      /* 0 idle, 1 ADX file open, 2 texture loaded */
       TEXLOAD_ID = 0x24,         /* s32, -1 = none */
       TEXLOAD_ADX_HANDLE = 0x28,
       TEXLOAD_TEX = 0x2C,        /* texture record */
       TEXLOAD_LIST_COUNT = 0x30,
       TEXLOAD_LIST_BUF = 0x34,   /* 0x60-byte list buffer */
       PTL_TIMER = 0x38, PTL_QUEUED = 0x3C, PTL_ARG = 0x40,   /* names as in render/cardhud.c */
       TEXLOAD_STATE_ADX = 1, TEXLOAD_STATE_TEXTURE = 2 };
enum { TEXLOAD_LIST_BYTES = 0x60, TEXLOAD_BIG_BYTES = 0x8000, TEXLOAD_LIST_ENTRIES = 8 };

/** 802C88E4 PSO3_TCCPlayerTexLoad_Reset (24 instructions). Releases the texture (state 2) or closes the ADX file (state 1), then resets state to 0 / -1. */
void port_TCCPlayerTexLoad_Reset(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* release whatever the current state holds */
    if ((s32)g_u32(ctx, self + TEXLOAD_STATE) == TEXLOAD_STATE_TEXTURE) guest_call(ctx, PSO3_Nj_ReleaseTexture_Thunk2, self + TEXLOAD_TEX);
    if ((s32)g_u32(ctx, self + TEXLOAD_STATE) == TEXLOAD_STATE_ADX) guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, self + TEXLOAD_ADX_HANDLE));
    ctx->gpr[3] = 0;
    /* back to idle with no id */
    g_w32(ctx, self + TEXLOAD_STATE, 0);
    g_w32(ctx, self + TEXLOAD_ID, 0xFFFFFFFFu);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802C8BF0 PSO3_TCCPlayerTexLoad_Ctor (44 instructions). Constructs the CC player texture loader: allocates a 0x60 buffer, inits the list and a 0x8000 buffer. */
void port_TCCPlayerTexLoad_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCCPlayerTexLoad);
    g_w32(ctx, self, g_u32(ctx, G_TCCPLAYERTEXLOAD_CLASS_PTR));
    /* allocate and clear the 0x60-byte list, init the texture list on it */
    const u32 buf = guest_call(ctx, PSO3_OperatorNew_800A5494, TEXLOAD_LIST_BYTES);
    g_w32(ctx, self + TEXLOAD_LIST_BUF, buf);
    guest_call(ctx, SDK_memset, g_u32(ctx, self + TEXLOAD_LIST_BUF), 0, TEXLOAD_LIST_BYTES);
    guest_call(ctx, 0x8038BD44u, self + TEXLOAD_TEX, g_u32(ctx, self + TEXLOAD_LIST_BUF), g_u32(ctx, G_PLAYERTEX_BLOCK_B), TEXLOAD_LIST_ENTRIES);
    g_w32(ctx, self + TEXLOAD_LIST_COUNT, TEXLOAD_LIST_ENTRIES);
    g_w32(ctx, self + TEXLOAD_ID, 0xFFFFFFFFu);
    g_w32(ctx, self + TEXLOAD_STATE, 0);
    /* allocate the 0x8000-byte read buffer and clear the remaining fields */
    const u32 big = guest_call(ctx, PSO3_OperatorNew_800A5494, TEXLOAD_BIG_BYTES);
    g_w32(ctx, self + TEXLOAD_BIG_BUF, big);
    g_w32(ctx, self + PTL_ARG, 0);
    g_w32(ctx, self + PTL_TIMER, 0);
    g_w32(ctx, self + PTL_QUEUED, 0xFFFFFFFFu);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { TEXCTRL_PLAYER = 0x34, TEXCTRL_OBJ = 0x38,   /* TCCPlayerTexCtrl: the player object / the other object */
       PLAYER_PORTRAIT = 0x8AC };                  /* player object: the portrait source record */

/** 802C9AB8 PSO3_TCCPlayerTexCtrl_GetPortraitSource (36 instructions). Stores into *out the portrait source pointer (object +0x8AC, or the +0x38 object's +0x498 source), else 0. */
void port_TCCPlayerTexCtrl_GetPortraitSource(CPUState* ctx) {
    const u32 self = ctx->gpr[3], out = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = out;
    g_w32(ctx, out, 0);
    /* with a player object: its portrait record (if the check passes); otherwise the +0x498 source of the other object; else 0 */
    u32 r3 = g_u32(ctx, self + TEXCTRL_PLAYER);
    ctx->gpr[3] = r3;
    if (r3 != 0) {
        if (guest_call(ctx, PSO3_TObjPlayer_IsCFCNull_80032164, r3) == 0) {
            g_w32(ctx, out, 0);
        } else {
            r3 = g_u32(ctx, self + TEXCTRL_PLAYER);
            ctx->gpr[3] = r3;
            g_w32(ctx, out, r3 + PLAYER_PORTRAIT);
        }
    } else {
        r3 = g_u32(ctx, self + TEXCTRL_OBJ);
        if (guest_call(ctx, PSO3_Object_Check4a8Zero, r3) == 0) {
            g_w32(ctx, out, 0);
        } else {
            const u32 src = guest_call(ctx, PSO3_Object_GetAt498, g_u32(ctx, self + TEXCTRL_OBJ));
            g_w32(ctx, out, src);
        }
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

enum { FXQ_BUSY = 0x20, FXQ_FX = 0x28 };   /* TFxQueue: nonzero while busy / the effect object */
#define FXQ_POOL_F20 (GUEST_R2 - 0x34FC)   /* f32 0.99 */

/** 802CFCEC PSO3_TFxQueue_Render (20 instructions). If the queue is idle and has an effect object, sets its f20 and queues the battle UI fx. */
void port_TFxQueue_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* idle with an effect object: set its f20 to 0.99 and queue the battle UI fx */
    if ((s32)g_u32(ctx, self + FXQ_BUSY) == 0) {
        const u32 fx = g_u32(ctx, self + FXQ_FX);
        ctx->gpr[3] = fx;
        if (fx != 0) {
            set_fpr(ctx, 1, g_f32(ctx, FXQ_POOL_F20));
            guest_call(ctx, PSO3_Ae_SetF20_8024F264, fx);
            guest_call(ctx, PSO3_BattleUi_QueueFx12_80226B48, g_u32(ctx, self + FXQ_FX));
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* one text line: x = arg[0x10] + self[0xC] + self[off] */

/* TTextDrawBuffer: four text lines of 0x10 bytes from +0x1C, and the row record it draws against. */
enum { TDB_LINES = 0x1C, TDB_LINE_COUNT = 4, TDB_LINE_STRIDE = 0x10,
       TDB_LINE_STR = 0,       /* line: -> text */
       TDB_LINE_ATTR = 4,      /* line: attribute / colour word */
       TDB_LINE_XOFF = 8,      /* line: f32 x offset */
       TDB_FLAGS = 2,          /* u16 */
       TDB_FLAG_RIGHT_ALIGN = 0x10,
       TDBROW_CLIP_LO = 0x40, TDBROW_CLIP_HI = 0x48 };   /* row record: visible range */

/** 802F56E8 PSO3_TTextDrawBuffer_FreeBuffers (21 instructions). Deletes and clears the four buffer pointers (stride 0x10 from +0x1C). */
void port_TTextDrawBuffer_FreeBuffers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 slot = self + TDB_LINES;
    ctx->gpr[31] = 0;
    /* free and clear the buffer of each of the four lines */
    for (u32 i = 0; (s32)i < TDB_LINE_COUNT; i++, slot += TDB_LINE_STRIDE) {
        ctx->gpr[29] = i; ctx->gpr[30] = slot;
        const u32 buffer = g_u32(ctx, slot);
        ctx->gpr[3] = buffer;
        if (buffer != 0) {
            guest_call(ctx, PSO3_OperatorDelete_800A546C, buffer);
            g_w32(ctx, slot, 0);
        }
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

#define F64_INT_BIAS_2P52 G_F64_INT_BIAS_2P52   /* f64 2^52: bias of the unsigned int-to-double trick */
#define TDB_POOL_BIAS (GUEST_R2 - 0x3014)   /* f32 0.1495 */
#define TDB_POOL_M1 (GUEST_R2 - 0x3018)     /* f32 -1.0 */


#define TDB_POOL_HALF (GUEST_R2 - 0x300C)   /* f32 0.5 */

/** 802F589C PSO3_TTextDrawBuffer_DrawText (131 instructions). Draws the buffered text lines (right-aligned or four columns) when the row is inside the clip range. */
void port_TTextDrawBuffer_DrawText(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self; ctx->gpr[31] = arg;
    /* skip rows whose y range lies outside the clip range [lo, hi] */
    const float fa = g_f32(ctx, arg + TDBROW_Y);
    const float fb = g_f32(ctx, self + TDB_Y);
    const float fc = g_f32(ctx, self + TDB_HEIGHT);
    const float f3 = (float)(fa + fb);
    float lo = g_f32(ctx, arg + TDBROW_CLIP_LO);
    const float f1 = (float)(fc + f3);
    set_fpr(ctx, 3, f3); set_fpr(ctx, 2, fc); set_fpr(ctx, 0, lo); set_fpr(ctx, 1, f1);
    if (f1 < lo) goto done;                                  /* fcmpo cr0, f1, f0; blt */
    lo = g_f32(ctx, arg + TDBROW_CLIP_HI);
    set_fpr(ctx, 0, lo);
    if (f3 > lo) goto done;                                  /* fcmpo cr0, f3, f0; bgt */
    if ((s32)g_u32(ctx, arg + TDBROW_FIELD_30) < 0) goto done;
    write_f32(ctx, sp + 0xC, f3);
    {
        const float k0 = g_f32(ctx, TDB_POOL_BIAS);
        const float w = g_f32(ctx, arg + TDBROW_FIELD_38);
        const float k3 = g_f32(ctx, TDB_POOL_M1);
        const float den = (float)(k0 + w);
        const float k2 = g_f32(ctx, TDB_POOL_FAR);
        set_fpr(ctx, 0, den); set_fpr(ctx, 3, k3); set_fpr(ctx, 2, k2);
        set_fpr(ctx, 1, (float)(k3 / den));
        guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, arg, 1, 1);
    }
    /* right-aligned single line (x minus the measured width) ... */
    if (g_u16(ctx, self + TDB_FLAGS) & TDB_FLAG_RIGHT_ALIGN) {
        const float x1 = g_f32(ctx, arg + TDBROW_X);
        const float x0 = g_f32(ctx, self + TDB_X);
        const float k = g_f32(ctx, TDB_POOL_HALF);
        const float sum = (float)(x1 + x0);
        const float y = g_f32(ctx, arg + TDBROW_WIDTH);
        set_fpr(ctx, 2, k); set_fpr(ctx, 1, y);
        double pos;
        if (!ppc_fma(ctx, k, y, sum, true, false, false, &pos)) pos = (float)((double)k * y + sum);
        set_fpr(ctx, 0, pos);
        write_f32(ctx, sp + 8, pos);
        const u32 w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, g_u32(ctx, self + TDB_LINES + TDB_LINE_STR));
        g_w32(ctx, sp + 0x14, w);
        const float k3b = g_f32(ctx, TDB_POOL_HALF);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        const double bias = read_f64(ctx, F64_INT_BIAS_2P52 /* lis -0x7fbd; lfd -0x3c88 */);
        const double mag = read_f64(ctx, sp + 0x10);
        const float f0v = g_f32(ctx, sp + 8);
        const float f4 = (float)(mag - bias);
        set_fpr(ctx, 4, f4);
        set_fpr(ctx, 1, g_f32(ctx, TDB_POOL_FAR));
        set_fpr(ctx, 2, g_f32(ctx, TDB_POOL_ZERO));
        double nx;
        if (!ppc_fma(ctx, (double)k3b, (double)f4, (double)f0v, true, true, true, &nx)) nx = (float)(-((double)k3b * f4 - f0v));
        set_fpr(ctx, 0, nx); set_fpr(ctx, 3, k3b);
        write_f32(ctx, sp + 8, nx);
        guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + 8, g_u32(ctx, self + TDB_LINES + TDB_LINE_STR), g_u32(ctx, self + TDB_LINES + TDB_LINE_ATTR), 0);
    /* ... or four columns: line 0 at its x offset, then the three other lines through a90_g5_line */
    } else {
        const float x1 = g_f32(ctx, arg + TDBROW_X);
        const float x0 = g_f32(ctx, self + TDB_X);
        const float x2 = g_f32(ctx, self + TDB_LINES + TDB_LINE_XOFF);
        const float s1 = (float)(x1 + x0);
        const float s2 = (float)(x2 + s1);
        set_fpr(ctx, 0, s2);
        write_f32(ctx, sp + 8, s2);
        const u32 w = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, g_u32(ctx, self + TDB_LINES + TDB_LINE_STR));
        g_w32(ctx, sp + 0x14, w);
        const float f0v = g_f32(ctx, sp + 8);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        const double bias = read_f64(ctx, F64_INT_BIAS_2P52 /* lis -0x7fbd; lfd -0x3c88 */);
        const double mag = read_f64(ctx, sp + 0x10);
        set_fpr(ctx, 1, g_f32(ctx, TDB_POOL_FAR));
        const float f3b = (float)(mag - bias);
        set_fpr(ctx, 2, g_f32(ctx, TDB_POOL_ZERO));
        const float nx = (float)(f0v - f3b);
        set_fpr(ctx, 3, f3b); set_fpr(ctx, 0, nx);
        write_f32(ctx, sp + 8, nx);
        guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + 8, g_u32(ctx, self + TDB_LINES + TDB_LINE_STR), g_u32(ctx, self + TDB_LINES + TDB_LINE_ATTR), 0);
        a90_g5_line(ctx, sp, self, arg, TDB_LINES + TDB_LINE_STRIDE + TDB_LINE_XOFF, TDB_LINES + TDB_LINE_STRIDE + TDB_LINE_STR, TDB_LINES + TDB_LINE_STRIDE + TDB_LINE_ATTR);
        a90_g5_line(ctx, sp, self, arg, TDB_LINES + 2 * TDB_LINE_STRIDE + TDB_LINE_XOFF, TDB_LINES + 2 * TDB_LINE_STRIDE + TDB_LINE_STR, TDB_LINES + 2 * TDB_LINE_STRIDE + TDB_LINE_ATTR);
        a90_g5_line(ctx, sp, self, arg, TDB_LINES + 3 * TDB_LINE_STRIDE + TDB_LINE_XOFF, TDB_LINES + 3 * TDB_LINE_STRIDE + TDB_LINE_STR, TDB_LINES + 3 * TDB_LINE_STRIDE + TDB_LINE_ATTR);
    }
done:
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

enum { WMSL_CURRENT = 0x7C };   /* TWindowMenuStringLayout: s16 index of the current entry */

/** 802F7760 PSO3_TWindowMenuStringLayout_DrawCursor (23 instructions). Looks up the current entry (halfword +0x7C); if it is selectable, draws the cursor bar for it with the layout's confirmed state. */
void port_TWindowMenuStringLayout_DrawCursor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = arg;
    ctx->gpr[29] = self;
    const u32 entry = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, (u32)g_s16(ctx, self + WMSL_CURRENT));
    ctx->gpr[31] = entry;
    /* selectable entry: draw the cursor bar, lit when the layout is confirmed */
    if (guest_call(ctx, PSO3_TWindowMenu_Entry_IsSelectable, entry) != 0) {
        const u32 confirmed = guest_call(ctx, PSO3_TWindowMenuStringLayout_IsConfirmed, self);
        guest_call(ctx, PSO3_TWindowMenu_DrawCursorBar, arg, entry, confirmed);
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TCAeDispSub fields and data. */
enum { DISPSUB_PLAYERS = 0x20,      /* -> array of 6 TAeAnimClipPlayer pointers */
       DISPSUB_PLAYER_COUNT = 6, DISPSUB_PLAYERS_BYTES = 0x18 };
#define DISPSUB_TABLE G_DISPSUB_TABLE       /* 6 x { battle resource id, clip arg } */
#define DISPSUB_SINGLETON SMALL_DATA(-0x3B60)   /* the one live TCAeDispSub */

/** 802F9FE8 PSO3_TCAeDispSub_Ctor (58 instructions). Constructs the object, sets vtable and singleton, allocates 6 animation clip players. Returns self. */
void port_TCAeDispSub_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self);
    g_w32(ctx, self + TOBJ_VTABLE, VTABLE_TCAeDispSub);
    g_w32(ctx, self, g_u32(ctx, G_TCAE_DISP_SUB_VTABLE_PTR));
    /* register as the singleton */
    if (g_u32(ctx, DISPSUB_SINGLETON) == 0) g_w32(ctx, DISPSUB_SINGLETON, self);
    /* allocate the player array, then one clip player per table entry (when its resource loads) */
    const u32 mem = guest_call(ctx, PSO3_OperatorNew_800A5494, DISPSUB_PLAYERS_BYTES);
    g_w32(ctx, self + DISPSUB_PLAYERS, mem);
    if (g_u32(ctx, self + DISPSUB_PLAYERS) != 0) {
        const u32 table = DISPSUB_TABLE;
        ctx->gpr[28] = table;
        for (u32 i = 0; (s32)i < DISPSUB_PLAYER_COUNT; i++) {
            const u32 off8 = i * 8, off4 = i * 4;
            const u32 entry = table + off8;
            ctx->gpr[26] = i; ctx->gpr[27] = entry; ctx->gpr[29] = off8; ctx->gpr[30] = off4;
            const u32 res = guest_call(ctx, PSO3_BattleRes_GetLazy_802255C4, g_u32(ctx, entry), 1);
            ctx->gpr[25] = res;
            g_w32(ctx, g_u32(ctx, self + DISPSUB_PLAYERS) + off4, 0);
            if (res != 0) {
                u32 player = guest_call(ctx, PSO3_SysAlloc_8002C654, AE_CLIP_PLAYER_SIZE);
                if (player != 0)
                    player = guest_call(ctx, PSO3_TAeAnimClipPlayer_Ctor2_8024F838, player, res, g_u32(ctx, entry + 4), 0, 1);
                g_w32(ctx, g_u32(ctx, self + DISPSUB_PLAYERS) + off4, player);
            }
        }
    }
    ctx->gpr[3] = self;
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* Ae holder (self): two arrays of objects whose embedded element (+0x1C) takes the particle ctrl update. */
enum { AEHOLDER_CTRLS_A = 0x4C, AEHOLDER_COUNT_A = 9, AEHOLDER_CTRLS_B = 0x70, AEHOLDER_COUNT_B = 12,
       AEHOLDER_TARGET = 0x28 };

/** 802FA4C8 PSO3_AeObj_UpdateParticleCtrl34_Thunk (36 instructions). Updates the 9 particle controls at +0x4C and the 12 at +0x70 against this+0x28. */
void port_AeObj_UpdateParticleCtrl34_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* update each object of the first array against the target, then the second array */
    for (u32 i = 0; i < AEHOLDER_COUNT_A; i++) {
        const u32 obj = g_u32(ctx, self + AEHOLDER_CTRLS_A + i * 4);
        ctx->gpr[3] = obj;
        if (obj != 0) guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, obj + AE_ELEM, self + AEHOLDER_TARGET);
    }
    for (u32 i = 0; i < AEHOLDER_COUNT_B; i++) {
        const u32 obj = g_u32(ctx, self + AEHOLDER_CTRLS_B + i * 4);
        ctx->gpr[3] = obj;
        if (obj != 0) guest_call(ctx, PSO3_AeObj_UpdateParticleCtrl34_8024F2A0, obj + AE_ELEM, self + AEHOLDER_TARGET);
    }
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TCCAeEffLoadingBase fields (self). */
enum { LOAD_STARTED = 0x1C, LOAD_FADE = 0x20, LOAD_FRAMES = 0x24,
       LOAD_COLOR_R = 0x2C, LOAD_COLOR_G = 0x30, LOAD_COLOR_B = 0x34 };   /* f32 colour channels, 0..1 */

/** 802FB218 PSO3_TCCAeEffLoadingBase_StartFadeIn (26 instructions). Allocates and constructs the 0x4C fade object into +0x20, starts the fade-in on it, and sets +0x1C to 1. */
void port_TCCAeEffLoadingBase_StartFadeIn(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* create the fade object, start the fade-in with the frame count, and mark started */
    u32 fade = guest_call(ctx, PSO3_Heap_Alloc_80134514, FADE_OBJ_SIZE);
    if (fade) fade = guest_call(ctx, PSO3_TObj8047f230_Ctor, fade, self);
    g_w32(ctx, self + LOAD_FADE, fade);
    ctx->gpr[3] = g_u32(ctx, self + LOAD_FADE);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_UiFade_Start, ctx->gpr[3], 1, g_u32(ctx, self + LOAD_FRAMES));
    g_w32(ctx, self + LOAD_STARTED, 1);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

#define LOAD_QUAD_TEMPLATE G_LOAD_QUAD_TEMPLATE   /* 16 words: the four vertices of the full-screen quad */
#define LOAD_DEPTH SMALL_DATA(-0x3B54)   /* f32 depth of the quad, set to 0.1 on the first draw */
#define LOAD_DEPTH_INIT SMALL_DATA(-0x3B50)   /* u8: LOAD_DEPTH is initialised */
#define LOAD_POOL_DEPTH (GUEST_R2 - 0x2F78)   /* f32 0.1 */
#define LOAD_POOL_255 (GUEST_R2 - 0x2F74)     /* f32 255.0 */
enum { STK_LOAD_QUAD = 8 };   /* stack copy of the vertex template; the colour sits at +0x24 and +0x44 */

/** 802FB280 PSO3_TCCAeEffLoadingBase_Render (63 instructions). Draws a 4-vertex 2D sprite quad whose colour is 0xFF000000 | (R<<16) | (G<<8) | B from three float colour fields (+0x2C/+0x30/+0x34, scaled by a pool constant); the vertex template is copied from 0x8042C734. */
void port_TCCAeEffLoadingBase_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* first call: initialise the quad depth */
    if ((s8)g_u8(ctx, LOAD_DEPTH_INIT) == 0) {
        const double init = g_f32(ctx, LOAD_POOL_DEPTH);
        g_w8(ctx, LOAD_DEPTH_INIT, 1);
        write_f32(ctx, LOAD_DEPTH, init);
    }
    /* colour = 0xFF000000 | R << 16 | G << 8 | B, each channel = 255 * the float field */
    const double scale = g_f32(ctx, LOAD_POOL_255);
    const double f1 = (float)(scale * g_f32(ctx, self + LOAD_COLOR_R));
    const double f0 = (float)(scale * g_f32(ctx, self + LOAD_COLOR_G));
    const double f2 = (float)(scale * g_f32(ctx, self + LOAD_COLOR_B));
    u64 v1 = 0, v0 = 0, v2 = 0;
    ppc_fctiw(ctx, f1, true, &v1);
    ppc_fctiw(ctx, f0, true, &v0);
    ppc_fctiw(ctx, f2, true, &v2);
    g_w32(ctx, sp + 0x50, (u32)(v1 >> 32)); g_w32(ctx, sp + 0x54, (u32)v1);
    g_w32(ctx, sp + 0x58, (u32)(v0 >> 32)); g_w32(ctx, sp + 0x5C, (u32)v0);
    g_w32(ctx, sp + 0x48, (u32)(v2 >> 32)); g_w32(ctx, sp + 0x4C, (u32)v2);
    u32 color = ((u32)v1 << 16) | 0xFF000000u;
    color = color | ((u32)v0 << 8);
    color = (u32)v2 | color;
    /* copy the vertex template, set colour and depth in each vertex */
    for (u32 j = 0; j < 16; j++) g_w32(ctx, sp + STK_LOAD_QUAD + 4 * j, g_u32(ctx, LOAD_QUAD_TEMPLATE + 4 * j));
    const double pos = g_f32(ctx, LOAD_DEPTH);
    ctx->gpr[6] = color;
    g_w32(ctx, sp + 0x24, color);
    write_f32(ctx, sp + 0x10, pos);
    write_f32(ctx, sp + 0x20, pos);
    write_f32(ctx, sp + 0x30, pos);
    write_f32(ctx, sp + 0x40, pos);
    g_w32(ctx, sp + 0x44, color);
    set_fpr(ctx, 0, pos);
    /* draw the quad with an identity matrix */
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, 0);
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);
    guest_call(ctx, PSO3_Nj_Draw2DSprites, sp + STK_LOAD_QUAD, 4, 1);
    guest_call(ctx, PSO3_Nj_PopMatrixN_80387EE0, 1);
    port_frame_leave(ctx, 0x60);
}
