/* Hot-function batch110 (2026-11-25 recordings audit): next 50 most-called unported functions (pso_ep3_ports_batch110.md). */
#include "port.h"
/* PadRecord fields (named in readability round 3). */
enum {
    PAD_BUTTON_STATE = 0x20,   /* button state of a pad record (0x50 bytes each) */
};


#define I2F_MAGIC_HI   0x43300000u   /* high word of the double 2^52: int-to-float trick (word pair stored on the stack) */
#define I2F_SIGN_FLIP  0x80000000u   /* low word = (s32 value) ^ this -> the double is 2^52 + 2^31 + value */

/* r13 small-data slots */
#define SDA_KFI_TEXLIST      SMALL_DATA(-0x4988)   /* texture list set before the keyframe sprite quad is drawn */
#define SDA_RBS_FRAME_OBJ    G_RADAR_CURRENT   /* default frame object (angle at RBS_FRAME_ANGLE_GLOBAL) */
#define SDA_KZ_NODE_INDEX    SMALL_DATA(-0x42C8)   /* Kazari card: node index of the extra pass, set to 4 on first use */
#define SDA_KZ_NODE_INIT     SMALL_DATA(-0x42C4)   /* its "initialised" byte */

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
static void h110_g1_lerp(CPUState* ctx, u32 self, u32 a, u32 b, u32 t, u32 dst) {
    set_fpr(ctx, 2, g_f32(ctx, self + a));
    set_fpr(ctx, 0, g_f32(ctx, self + b));
    set_fpr(ctx, 1, g_f32(ctx, self + t));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[2]));
    fmadds_to_fpr(ctx, 0, 1, 0, 2);
    write_f32(ctx, self + dst, ctx->fpr[0]);
}

/* -(a * m - b), one rounding to single (fnmsubs) */
static double h110_g1_fnmsubs(CPUState* ctx, double a, double m, double b) {
    double r = 0;
    if (!ppc_fma(ctx, a, m, b, true, true, true, &r)) r = (double)(float)(-(a * m - b));
    return r;
}

/* helper from draft 1 */
static u32 h110_g1_padRepeat(CPUState* ctx, u32 pad, u32 mask) {
    u32 hit = 0;
    if (guest_call(ctx, PSO3_ShortCut_IsActive_Thunk) == 0) {
        if (guest_call(ctx, PSO3_Pad_IsPressedRepeatWithStick, pad + PAD_BUTTON_STATE, mask, 6, 1) != 0) hit = 1;   /* Pad_IsPressedRepeatWithStick */
    }
    return hit;
}

/* helper from draft 2 */
/* Batch110 group 2 helpers */

/* single-precision fused multiply-add a*b+c (fmadds), the recompiler's rounding */
static double h110_g2_fmadds(CPUState* ctx, double a, double b, double c) {
    double r = 0;
    if (!ppc_fma(ctx, a, b, c, true, false, false, &r)) r = (double)(float)(a * b + c);
    return r;
}

/* fnmsubs: -(a*b - c) with a single rounding */
static double h110_g2_fnmsubs(CPUState* ctx, double a, double b, double c) {
    double r = 0;
    if (!ppc_fma(ctx, a, b, c, true, true, true, &r)) r = (double)(float)-(a * b - c);
    return r;
}

/* fctiwz + stfd: truncate v to an int, store the resulting double at `at`, return its low word */
static u32 h110_g2_fctiwz_store(CPUState* ctx, double v, u32 at) {
    u64 bits = 0;
    if (!ppc_fctiw(ctx, v, true, &bits)) port_branch("h110 group2: float conversion refused");
    g_w32(ctx, at, (u32)(bits >> 32));
    g_w32(ctx, at + 4, (u32)bits);
    return (u32)bits;
}

/* the int-to-float magic: high word 0x43300000, low word value ^ 0x80000000, stored at `at` */
static void h110_g2_magic_signed(CPUState* ctx, u32 at, s32 value) {
    g_w32(ctx, at, I2F_MAGIC_HI);
    g_w32(ctx, at + 4, (u32)value ^ I2F_SIGN_FLIP);
}

/* float constant of the pool addressed by r2: lfs fX, -off(r2) */
static float h110_g2_r2f(CPUState* ctx, u32 off) { return g_f32(ctx, GUEST_R2 - off); }

/* a virtual call (mtctr/bctrl): r12 and CTR hold the method; r3 = this, r4 keeps whatever the previous call left */
static u32 h110_g2_vcall(CPUState* ctx, u32 method, u32 self) {
    ctx->gpr[12] = method;
    ctx->ctr = method;
    return guest_call(ctx, method, self);
}

/* helper from draft 3 */
static float h110_g3_i2f(CPUState* ctx, u32 at, u32 v, double bias) {
    g_w32(ctx, at, I2F_MAGIC_HI);
    g_w32(ctx, at + 4, v ^ I2F_SIGN_FLIP);
    return (float)(read_f64(ctx, at) - bias);
}

/* Kazari card (TObjKazariCard) fields and render constants */
enum {
    KZ_POS = 0x38,                 /* vec3 position */
    KZ_ROT = 0x5C,                 /* rotation (x, y, z) */
    KZ_TEXLIST = 0xAC,             /* texture list */
    KZ_MODEL = 0xB0,               /* model */
    KZ_R2_ZERO = 0x3D20,           /* r2-0x3D20: f32 0.0 (the scale value that means "always draw") */
    KZ_MESH = 0xB4,                /* mesh whose UVs are scrolled */
    KZ_MOTION = 0xB8,              /* motion data (frame count at +4) or 0 */
    KZ_SCALE = 0xBC,               /* f32 draw-distance scale */
    KZ_FRAME = 0xC0,               /* u16 animation counter */
    KZ_UV_SPEED_U = 0xC2,          /* s8: U scroll per frame */
    KZ_UV_SPEED_V = 0xC3,          /* s8: V scroll per frame */
    KZ_COLOR = 0xC4,               /* rgba of the constant-material pass */
    KZ_FLAGS = 0xD4,
    KZ_FLAG_EXTRA_PASS = 1,        /* draw the model twice more (temp model, then constant colour) */
    KZ_UV_MASK = 0x1FF,
    KZ_MAX_NODE_MODELS = 0x40,
    KZ_RENDER_CONSTANT_MATERIAL = 0x20, /* bit of the Nj render mode */
    KZ_STK_MODELS = 0x7C,          /* saved node models */
    KZ_STK_STATE_A = 0x5C,
    KZ_STK_STATE_B = 0x3C,
    KZ_STK_PROBE_A = 0x30,         /* probe point buffers of the three draws */
    KZ_STK_PROBE_B = 0x14,
    KZ_STK_PROBE_C = 8,
    KZ_STK_COLOR = 0x20
};
#define KZ_TEMP_MODEL (G_CARDRULER_HI - 0x1E90u)   /* model swapped into the found node */
#define KZ_PROBE_A (0x80420000u - 0x37D8u)      /* probe points (3 floats) */
#define KZ_PROBE_B (0x80420000u - 0x37CCu)
#define KZ_PROBE_C (0x80420000u - 0x37C0u)

/* helper from draft 4 */
static void h110_g4_draw_model(CPUState* ctx, u32 sp, u32 self) {
    const u32 motion = g_u32(ctx, self + KZ_MOTION);
    if (motion != 0) {
        const u32 frame = g_u16(ctx, self + KZ_FRAME);                          /* r6 */
        const u32 length = g_u32(ctx, motion + 4);                          /* r5 */
        u32 quotient = length != 0 ? frame / length : 0;                    /* divwu */
        const u32 rest = frame - quotient * length;
        g_w32(ctx, sp + 0x180, I2F_MAGIC_HI);
        const double bias = read_f64(ctx, 0x80420000u - 0x37B0u);              /* lis -0x7fbe; lfd -0x37b0 */
        g_w32(ctx, sp + 0x184, rest ^ I2F_SIGN_FLIP);
        set_fpr(ctx, 0, read_f64(ctx, sp + 0x180));
        set_fpr(ctx, 1, (float)(read_f64(ctx, sp + 0x180) - bias));
        ctx->gpr[4] = motion; ctx->gpr[5] = length; ctx->gpr[6] = frame;
        guest_call(ctx, PSO3_Nj_DrawMotion_8038AFF0, g_u32(ctx, self + KZ_MODEL), motion, length, frame);   /* PSO3_Nj_DrawMotion(model, motion, f1 = frame) */
    } else {
        ctx->gpr[4] = motion;
        guest_call(ctx, PSO3_Nj_DrawObject_80389B50, g_u32(ctx, self + KZ_MODEL));
    }
}

/** Kazari card drawing helper: when the scale at +0xbc equals the constant at r2-0x3d20 the model is drawn always;
 *  otherwise a probe point (3 floats at `src`) is transformed into `dst` and the model is drawn only when the
 *  length of the transformed point is greater than the scale. */
static void h110_g4_draw_if_visible(CPUState* ctx, u32 sp, u32 self, u32 src, u32 dst) {
    const float lhs = g_f32(ctx, GUEST_R2 - KZ_R2_ZERO);
    const float rhs = g_f32(ctx, self + KZ_SCALE);
    set_fpr(ctx, 1, lhs); set_fpr(ctx, 0, rhs);
    if (lhs == rhs) {
        h110_g4_draw_model(ctx, sp, self);
        return;
    }
    const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
    ctx->gpr[8] = src; ctx->gpr[7] = w0; ctx->gpr[6] = w1; ctx->gpr[0] = w2;
    g_w32(ctx, dst, w0);
    g_w32(ctx, dst + 4, w1);
    g_w32(ctx, dst + 8, w2);
    guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, 0, dst, dst);              /* PSO3_Nj_CalcPoint(matrix = current, in, out) */
    guest_call(ctx, 0x8038725CU, dst);                      /* PSO3_Nj_Vec3_Length -> f1 */
    const float length = (float)ctx->fpr[1];
    const float scale = g_f32(ctx, self + KZ_SCALE);
    set_fpr(ctx, 0, scale);
    if (length > scale) h110_g4_draw_model(ctx, sp, self);
}

enum {
    RANDF_STK_DOUBLE = 8,                    /* 8-byte magic double built from the random bits */
    RANDF_STK_DOUBLE_LO = RANDF_STK_DOUBLE + 4,
    RANDF_R2_SCALE = 0x7FBC                  /* r2-0x7FBC: f32 65536.0 (divisor: 16 random bits -> [0,1)) */
};
/** 80010150 PSO3_RandFloat01_LFG (18 instructions). Draws the next 32-bit value of the generator in r3 (V2Crypt_Next),
 *  keeps its top 16 bits and returns them as a float in [0,1) (divided by the constant at r2-0x7fbc). */
void port_RandFloat01_LFG(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 value = guest_call(ctx, PSO3_V2Crypt_Next_8002A73C, self);
    const u32 top = value >> 16;
    g_w32(ctx, sp + RANDF_STK_DOUBLE, I2F_MAGIC_HI);                         /* magic double 2^52 high word */
    ctx->gpr[4] = top;
    ctx->gpr[3] = 0x803E0000u;                               /* lis -0x7fc2 */
    const double bias = read_f64(ctx, 0x803E0000u + 0x6548u);   /* lis -0x7fc2; lfd 0x6548 */
    set_fpr(ctx, 2, bias);
    g_w32(ctx, sp + RANDF_STK_DOUBLE_LO, top);
    const float scale = g_f32(ctx, GUEST_R2 - RANDF_R2_SCALE);
    set_fpr(ctx, 0, scale);
    float result = (float)(read_f64(ctx, sp + RANDF_STK_DOUBLE) - bias);       /* fsubs */
    result = (float)(result / scale);                        /* fdivs */
    set_fpr(ctx, 1, result);
    port_frame_leave(ctx, 0x10);
}

enum {
    RECBUF_COUNT = 0x1C,           /* s32: number of records in use */
    RECBUF_COUNTER_A = 0x2C,       /* u32 counter, run through Counter_DecHighByte */
    RECBUF_COUNTER_B = 0x3C,       /* u32 counter, run through Counter_DecHighByte */
    RECBUF_RECORDS = 0x20,         /* first record; records are 32 bytes */
    RECBUF_RECORD_SIZE = 0x20,
    RECBUF_DEC_MASK = 0x20,        /* mask argument of Counter_DecHighByte */
    RECBUF_STK_COUNTER_A = 0xC,    /* stack copy of counter A (passed by pointer) */
    RECBUF_STK_COUNTER_B = 8       /* stack copy of counter B */
};
/* TRecordBuffer fields (named in readability round 3). */
enum {
    RECBUF_REC_A_Y = 0x4,   /* f32 y of the record's first vec3 */
    RECBUF_REC_A_Z = 0x8,   /* f32 z of the record's first vec3 */
    RECBUF_REC_B_X = 0x10,   /* f32 x of the record's second vec3 */
    RECBUF_REC_B_Y = 0x14,   /* f32 y of the record's second vec3 */
    RECBUF_REC_B_Z = 0x18,   /* f32 z of the record's second vec3 */
    RECBUF_REC_WORD_A = 0xC,   /* u32 word after the first vec3 (copy of buffer +0x120) */
};

/** 8003D388 PSO3_TRecordBuffer_Update (76 instructions). Per frame: if the record count (+0x1C) is positive, the two
 *  counters at +0x2C and +0x3C are passed through PSO3_Counter_DecHighByte (0x8002C1F0, mask 0x20) via stack words.
 *  If both results are non-zero the oldest record is dropped (count-1) and the 32-byte records (floats at +0, +4, +8,
 *  +0x10, +0x14, +0x18) are shifted down one slot; otherwise the words at +0xC / -4 of every record are shifted up one
 *  slot. The two counters are then written back to +0x2C / +0x3C. r3 at exit = the last pointer / count the original
 *  left in r3. */
void port_TRecordBuffer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if ((s32)g_u32(ctx, self + RECBUF_COUNT) > 0) {
        g_w32(ctx, sp + RECBUF_STK_COUNTER_A, g_u32(ctx, self + RECBUF_COUNTER_A));
        ctx->gpr[30] = guest_call(ctx, PSO3_Counter_DecHighByte, sp + RECBUF_STK_COUNTER_A, RECBUF_DEC_MASK);
        g_w32(ctx, sp + RECBUF_STK_COUNTER_B, g_u32(ctx, self + RECBUF_COUNTER_B));
        const u32 second = guest_call(ctx, PSO3_Counter_DecHighByte, sp + RECBUF_STK_COUNTER_B, RECBUF_DEC_MASK);
        if ((ctx->gpr[30] & second) != 0) {
            const u32 count = g_u32(ctx, self + RECBUF_COUNT);
            u32 dst = self + RECBUF_RECORDS, src = self + (RECBUF_RECORDS + RECBUF_RECORD_SIZE);
            u32 i = 0;
            g_w32(ctx, self + RECBUF_COUNT, count - 1);
            while ((s32)i < (s32)g_u32(ctx, self + RECBUF_COUNT)) {
                g_w32(ctx, dst + 0x00, g_u32(ctx, src + 0x00));
                g_w32(ctx, dst + RECBUF_REC_A_Y, g_u32(ctx, src + RECBUF_REC_A_Y));
                g_w32(ctx, dst + RECBUF_REC_A_Z, g_u32(ctx, src + RECBUF_REC_A_Z));
                g_w32(ctx, dst + RECBUF_REC_B_X, g_u32(ctx, src + RECBUF_REC_B_X));
                g_w32(ctx, dst + RECBUF_REC_B_Y, g_u32(ctx, src + RECBUF_REC_B_Y));
                g_w32(ctx, dst + RECBUF_REC_B_Z, g_u32(ctx, src + RECBUF_REC_B_Z));
                i++;
                src += RECBUF_RECORD_SIZE;
                dst += RECBUF_RECORD_SIZE;
            }
            ctx->gpr[3] = count;                /* r3 still holds the old count */
        } else {
            const s32 count = g_s32(ctx, self + RECBUF_COUNT);
            ctx->gpr[3] = (u32)count;
            if (count > 1) {
                u32 cur = self + (((u32)(count - 1)) << 5) + RECBUF_RECORDS;

                u32 prev = cur - RECBUF_RECORD_SIZE;
                u32 i = 1;
                while ((s32)i < (s32)g_u32(ctx, self + RECBUF_COUNT)) {
                    g_w32(ctx, cur + RECBUF_REC_WORD_A, g_u32(ctx, prev + RECBUF_REC_WORD_A));
                    i++;
                    g_w32(ctx, cur - 4, g_u32(ctx, prev - 4));
                    prev -= RECBUF_RECORD_SIZE;
                    cur -= RECBUF_RECORD_SIZE;
                }
                ctx->gpr[3] = cur;
            }
            g_w32(ctx, self + RECBUF_COUNTER_A, g_u32(ctx, sp + RECBUF_STK_COUNTER_A));
            g_w32(ctx, self + RECBUF_COUNTER_B, g_u32(ctx, sp + RECBUF_STK_COUNTER_B));
        }
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum {
    DFLY_POS = 0x38,               /* vec3: position */
    DFLY_RADIUS = 0x70,            /* f32: base radius of the flee test */
    DFLY_STATE = 0xAC,             /* s32: AI state (3 = flee, 2 = next state) */
    DFLY_TARGET = 0xD4,            /* vec3: flee target point */
    DFLY_STEP = 0xE0,              /* vec3: step vector added to the position */
    DFLY_R2_RADIUS_BIAS = 0x6C64   /* r2-0x6C64: f32 1.0e-5, added to the radius */
};
/** 800B3D98 PSO3_TODragonfly_State3_FleeToPoint (25 instructions). Dragonfly enemy state 3: when the squared XZ distance
 * between the target point (self+0xD4) and its position (self+0x38) is below (self[0x70] + const)^2, switch to state 2
 * (self+0xAC = 2); otherwise move the position by the step vector at self+0xE0 (Nj_Vec3_Add). */
void port_TODragonfly_State3_FleeToPoint(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, self + DFLY_TARGET, self + DFLY_POS);        /* PSO3_Vec3_DistXZSq -> f1 */
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - DFLY_R2_RADIUS_BIAS));
    set_fpr(ctx, 0, g_f32(ctx, self + DFLY_RADIUS));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[0]));
    if (ctx->fpr[1] < ctx->fpr[0]) {                                /* fcmpo f1,f0 ; bge skips (NaN skips too) */
        g_w32(ctx, self + DFLY_STATE, 2);
    } else {
        guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, self + DFLY_POS, self + DFLY_STEP);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* One keyframe-interpolation channel pair of PSO3_TKeyframeInterp_Update: out = (base + t * (target - base)).
 * Reads f2 = [self+a], f0 = [self+b], f1 = [self+t], writes [self+dst] (all single precision, fused multiply-add). */

enum {
    RAINCTRL_COUNTDOWN = 0x1C,        /* s32: frames until the next TObjRain is spawned */
    RAINCTRL_AREA_STATE_RAIN = 8,     /* PSO3_AreaState_Get0(1) value of the rain phase */
    RAINCTRL_OBJ_SIZE = 0x220,        /* size of a TObjRain */
    RAINCTRL_KIND_SCENE_1E = 0x24,    /* TObjRain kind used when the scene sub is 0x1E */
    RAINCTRL_KIND_DEFAULT = 9,
    RAINCTRL_SCENE_SUB_1E = 0x1E,
    RAINCTRL_RESPAWN_FRAMES = 2,      /* countdown after a spawn */
    RAINCTRL_STK_PHASE = 8,           /* f32: phase time out value of IsInPhaseWindow */
    RAINCTRL_STK_POS_X = 0xC,         /* thunder sound position (vec3) */
    RAINCTRL_STK_POS_Y = 0x10,
    RAINCTRL_STK_POS_Z = 0x14,
    RAINCTRL_STK_DBL_A = 0x18,        /* three 8-byte magic-double scratch slots (high word, low word = +4) */
    RAINCTRL_STK_DBL_A_LO = 0x1C,
    RAINCTRL_STK_DBL_B = 0x20,
    RAINCTRL_STK_DBL_B_LO = 0x24,
    RAINCTRL_STK_DBL_C = 0x28,
    RAINCTRL_STK_DBL_C_LO = 0x2C,
    RAINCTRL_R2_ONE = 0x6AB4,         /* r2-0x6AB4: f32 1.0 */
    RAINCTRL_R2_TWENTY = 0x6AB8,      /* r2-0x6AB8: f32 20.0 (countdown frames per unit of remaining phase) */
    RAINCTRL_R2_RAND_SCALE = 0x6AB0,  /* r2-0x6AB0: f32 3.0517578125e-05 = 2^-15 (rand() -> [0,1)) */
    RAINCTRL_R2_THUNDER_CHANCE = 0x6AAC, /* r2-0x6AAC: f32 0.1 */
    RAINCTRL_R2_PHASE_MIN = 0x6AA8,   /* r2-0x6AA8: f32 0.8 */
    RAINCTRL_R2_POS_RANGE = 0x6AA4,   /* r2-0x6AA4: f32 300.0 */
    RAINCTRL_R2_POS_HALF = 0x6AA0     /* r2-0x6AA0: f32 150.0 (position = 300 * rand - 150) */
};
#define RAINCTRL_I2F_BIAS_SIGNED G_RAINCTRL_I2F_BIAS_SIGNED   /* f64 2^52 + 2^31 */
#define RAINCTRL_SOUND_THUNDER   0x40049401u   /* SE id of the thunder clap */
/** 800C0434 PSO3_TObjRainCtrl_Update (137 instructions). During the rain phase of a battle stage (area state 8, scene
 *  sub 1) it sets the countdown at +0x1c from the phase time, randomly plays a thunder sound, and when the countdown
 *  runs out spawns a TObjRain (0x220 bytes, kind 0x24 in scene sub 0x1e, else 9) and resets the countdown to 2. */
void port_TObjRainCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const u32 kBias = RAINCTRL_I2F_BIAS_SIGNED;                          /* lis -0x7fc1; lfd -0x2fe0 : 2^52 + 2^31 magic double */
    int run_countdown = 1;                                  /* 0 = the 0x800c0644 exit (countdown set to 0) */

    if (guest_call(ctx, PSO3_Scene_IsInBattleStage_8022CDD4) != 0 &&
        guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 1 &&
        guest_call(ctx, PSO3_AreaState_Get0, 1) == RAINCTRL_AREA_STATE_RAIN) {
        /* ask whether the battle clock is inside the phase window (r3=4, r4=0, r5=0, r6=&phase time, r7=0) */
        const u32 inWindow = guest_call(ctx, PSO3_BattleTime_IsInPhaseWindow, 4, 0, 0, sp + RAINCTRL_STK_PHASE, 0);
        if (inWindow == 0) {
            g_w32(ctx, self + RAINCTRL_COUNTDOWN, 0);
            run_countdown = 0;
        } else {
            /* countdown = 20 * (1 - phase), clamped to >= 0 */
            const float phase = g_f32(ctx, sp + RAINCTRL_STK_PHASE);
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - RAINCTRL_R2_ONE));
            set_fpr(ctx, 0, phase);
            set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - RAINCTRL_R2_TWENTY));
            float f0 = (float)(g_f32(ctx, GUEST_R2 - RAINCTRL_R2_ONE) - phase);
            f0 = (float)(g_f32(ctx, GUEST_R2 - RAINCTRL_R2_TWENTY) * f0);
            set_fpr(ctx, 0, f0);
            u64 bits = 0;
            if (!ppc_fctiw(ctx, f0, true, &bits)) port_branch("h110 rain: float conversion refused");
            g_w32(ctx, sp + RAINCTRL_STK_DBL_A, (u32)(bits >> 32));
            g_w32(ctx, sp + RAINCTRL_STK_DBL_A_LO, (u32)bits);
            { union { u64 u; double d; } x; x.u = bits; ctx->fpr[0] = x.d; }
            s32 countdown = (s32)(u32)bits;
            if (countdown < 0) countdown = 0;
            g_w32(ctx, self + RAINCTRL_COUNTDOWN, (u32)countdown);

            /* thunder chance: rand() scaled by r2-0x6ab0, must be below the limit at r2-0x6aac */
            ctx->gpr[3] = guest_call(ctx, SDK_rand);
            g_w32(ctx, sp + RAINCTRL_STK_DBL_B_LO, ctx->gpr[3] ^ I2F_SIGN_FLIP);
            g_w32(ctx, sp + RAINCTRL_STK_DBL_B, I2F_MAGIC_HI);
            const double bias3 = read_f64(ctx, kBias);
            const float k1 = g_f32(ctx, GUEST_R2 - RAINCTRL_R2_RAND_SCALE);
            const float lim = g_f32(ctx, GUEST_R2 - RAINCTRL_R2_THUNDER_CHANCE);
            float diff = (float)(read_f64(ctx, sp + RAINCTRL_STK_DBL_B) - bias3);
            float prod = (float)(k1 * diff);
            set_fpr(ctx, 3, bias3); set_fpr(ctx, 1, k1); set_fpr(ctx, 2, diff); set_fpr(ctx, 0, lim);
            set_fpr(ctx, 2, diff); set_fpr(ctx, 1, prod);
            if (prod < lim) {                               /* bge not taken */
                const float phase2 = g_f32(ctx, sp + RAINCTRL_STK_PHASE);
                const float lim2 = g_f32(ctx, GUEST_R2 - RAINCTRL_R2_PHASE_MIN);
                set_fpr(ctx, 1, phase2); set_fpr(ctx, 0, lim2);
                if (phase2 > lim2) {                        /* ble not taken */
                    const float kMul = g_f32(ctx, GUEST_R2 - RAINCTRL_R2_POS_RANGE);
                    const float kSub = g_f32(ctx, GUEST_R2 - RAINCTRL_R2_POS_HALF);
                    double v;
                    /* x position: kMul * (k1 * rand) - kSub */
                    ctx->gpr[3] = guest_call(ctx, SDK_rand);
                    g_w32(ctx, sp + RAINCTRL_STK_DBL_B_LO, ctx->gpr[3] ^ I2F_SIGN_FLIP);
                    g_w32(ctx, sp + RAINCTRL_STK_DBL_B, I2F_MAGIC_HI);
                    float d = (float)(read_f64(ctx, sp + RAINCTRL_STK_DBL_B) - bias3);
                    float s = (float)(g_f32(ctx, GUEST_R2 - RAINCTRL_R2_RAND_SCALE) * d);
                    set_fpr(ctx, 3, d); set_fpr(ctx, 2, s); set_fpr(ctx, 1, kMul);
                    ctx->fpr[0] = ctx->ps1[0] = kSub;
                    if (ppc_fma(ctx, kMul, s, kSub, true, true, false, &v)) set_fpr(ctx, 0, v);
                    write_f32(ctx, sp + RAINCTRL_STK_POS_X, ctx->fpr[0]);
                    /* y position */
                    ctx->gpr[3] = guest_call(ctx, SDK_rand);
                    g_w32(ctx, sp + RAINCTRL_STK_DBL_A_LO, ctx->gpr[3] ^ I2F_SIGN_FLIP);
                    g_w32(ctx, sp + RAINCTRL_STK_DBL_A, I2F_MAGIC_HI);
                    d = (float)(read_f64(ctx, sp + RAINCTRL_STK_DBL_A) - bias3);
                    s = (float)(g_f32(ctx, GUEST_R2 - RAINCTRL_R2_RAND_SCALE) * d);
                    set_fpr(ctx, 3, d); set_fpr(ctx, 2, s); set_fpr(ctx, 1, kMul);
                    ctx->fpr[0] = ctx->ps1[0] = kSub;
                    if (ppc_fma(ctx, kMul, s, kSub, true, true, false, &v)) set_fpr(ctx, 0, v);
                    write_f32(ctx, sp + RAINCTRL_STK_POS_Y, ctx->fpr[0]);
                    /* z position, then play the sound at the position block (sp+0xC) */
                    ctx->gpr[3] = guest_call(ctx, SDK_rand);
                    g_w32(ctx, sp + RAINCTRL_STK_DBL_C_LO, ctx->gpr[3] ^ I2F_SIGN_FLIP);
                    g_w32(ctx, sp + RAINCTRL_STK_DBL_C, I2F_MAGIC_HI);
                    set_fpr(ctx, 1, bias3);
                    d = (float)(read_f64(ctx, sp + RAINCTRL_STK_DBL_C) - bias3);
                    s = (float)(g_f32(ctx, GUEST_R2 - RAINCTRL_R2_RAND_SCALE) * d);
                    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - RAINCTRL_R2_RAND_SCALE));
                    set_fpr(ctx, 3, d); set_fpr(ctx, 2, s); set_fpr(ctx, 1, kMul);
                    ctx->fpr[0] = ctx->ps1[0] = kSub;
                    if (ppc_fma(ctx, kMul, s, kSub, true, true, false, &v)) set_fpr(ctx, 0, v);
                    write_f32(ctx, sp + RAINCTRL_STK_POS_Z, ctx->fpr[0]);
                    ctx->gpr[3] = RAINCTRL_SOUND_THUNDER;              /* lis 0x4005; addi -0x6bff */
                    guest_call(ctx, PSO3_SE_Play_80130608, RAINCTRL_SOUND_THUNDER, sp + RAINCTRL_STK_POS_X, 0, 0);
                }
            }
        }
    }

    if (run_countdown) {                                    /* 0x800c05e4 */
        const u32 cnt = g_u32(ctx, self + RAINCTRL_COUNTDOWN);
        ctx->gpr[3] = cnt;
        const s32 left = (s32)cnt - 1;
        ctx->gpr[0] = (u32)left;
        g_w32(ctx, self + RAINCTRL_COUNTDOWN, (u32)left);
        if (left < 0) {
            const u32 sub = guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);
            const u32 kind = (sub == RAINCTRL_SCENE_SUB_1E) ? RAINCTRL_KIND_SCENE_1E : RAINCTRL_KIND_DEFAULT;
            const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, RAINCTRL_OBJ_SIZE);
            if (obj != 0) {
                const u32 arg4 = g_u32(ctx, G_GAME_OBJ_ROOT_D);
                guest_call(ctx, PSO3_TObjRain_Ctor, obj, arg4, kind);
            }
            g_w32(ctx, self + RAINCTRL_COUNTDOWN, RAINCTRL_RESPAWN_FRAMES);
        }
    }
    port_frame_leave(ctx, 0x40);
}

enum { PADOBJ_HELD_BITS = 0x48 };   /* u32: pad bits currently held */
/** 800CA71C PSO3_Pad_IsHeldWithStickB (16 instructions). Returns 1 when any bit of the pad word at self+0x48 is set in the
 *  stick-B-adjusted mask (Pad_MaskWithStickB of the same object), else 0. */
void port_Pad_IsHeldWithStickB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 mask = guest_call(ctx, PSO3_Pad_MaskWithStickB, self);
    const u32 held = g_u32(ctx, self + PADOBJ_HELD_BITS) & mask;
    ctx->gpr[0] = held != 0;
    ctx->gpr[3] = held != 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum {
    CSNV_POS = 0x38,               /* vec3 (x, y, z): result position; y lives at +0x3C */
    CSNV_POS_Y = 0x3C,
    CSNV_POS_Z = 0x40,
    CSNV_TABLE = 0x120,            /* table searched by csnVectorUnderUseBuffer */
    CSNV_RING_INDEX = 0x6AC,       /* s32: ring index, counts down and wraps to 15 */
    CSNV_RING_LAST = 0xF,
    CSNV_QUERY_FLAG = 0x41,        /* flag argument of csnVectorUnderUseBuffer */
    CSNV_REC_VECTOR_PTR = 4,       /* record +4: pointer to the vec3 */
    CSNV_STK_PAIR_X = 8,           /* stack query vec3: (pair.x, pair.y, self.y) */
    CSNV_STK_PAIR_Y = 0x10,
    CSNV_STK_QUERY_Y = 0xC
};
/** 800D324C PSO3_csnVectorUnderUseBuffer_Thunk (38 instructions). Steps the ring index at +0x6AC down (wraps to 15),
 *  fetches a float pair for that index (PSO3_Object_GetPairFloats 0x800D32E4), builds a 3-float query on the stack
 *  (pair + the float at +0x3C), asks PSO3_csnVectorUnderUseBuffer (0x8002871C, flag 0x41, table at +0x120) and, if it
 *  returns a record, copies that record's vector (via its pointer at +4) into +0x38/+0x3C/+0x40. */
void port_csnVectorUnderUseBuffer_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    s32 index = (s32)g_u32(ctx, self + CSNV_RING_INDEX) - 1;
    g_w32(ctx, self + CSNV_RING_INDEX, (u32)index);
    if (index < 0) g_w32(ctx, self + CSNV_RING_INDEX, CSNV_RING_LAST);
    guest_call(ctx, PSO3_Object_GetPairFloats, self, g_u32(ctx, self + CSNV_RING_INDEX), sp + CSNV_STK_PAIR_X, sp + CSNV_STK_PAIR_Y);
    g_w32(ctx, sp + CSNV_STK_QUERY_Y, g_u32(ctx, self + CSNV_POS_Y));
    const u32 rec = guest_call(ctx, PSO3_csnVectorUnderUseBuffer, sp + CSNV_STK_PAIR_X, self + CSNV_TABLE, CSNV_QUERY_FLAG);
    if (rec != 0) {
        u32 vec = g_u32(ctx, rec + CSNV_REC_VECTOR_PTR);
        g_w32(ctx, self + CSNV_POS, g_u32(ctx, vec + 0));
        vec = g_u32(ctx, rec + CSNV_REC_VECTOR_PTR);
        g_w32(ctx, self + CSNV_POS_Y, g_u32(ctx, vec + 4));
        vec = g_u32(ctx, rec + CSNV_REC_VECTOR_PTR);
        g_w32(ctx, self + CSNV_POS_Z, g_u32(ctx, vec + 8));
        ctx->gpr[3] = vec;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum {
    DISTXZ_SKIP_FLAG = 0x2000,     /* flags bit: skip the call */
    DISTXZ_OUT_OF_RANGE = -0x100   /* callee result meaning "out of range" */
};
/** 801303E0 PSO3_DistXZSqToSqrt_Thunk (17 instructions). Wraps PSO3_DistXZSqToSqrt(r3): returns 0 when bit 0x2000 of the
 * flags argument (r4) is set (the call is skipped), or when the callee reports -0x100 ("out of range"); otherwise 1. */
void port_DistXZSqToSqrt_Thunk(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], flags = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    if (flags & DISTXZ_SKIP_FLAG) ctx->gpr[3] = 0;
    else guest_call(ctx, PSO3_DistXZSqToSqrt, obj);          /* PSO3_DistXZSqToSqrt(obj) */
    ctx->gpr[3] = ((s32)ctx->gpr[3] == DISTXZ_OUT_OF_RANGE) ? 0 : 1;
    port_frame_leave(ctx, 0x10);
}

enum { VEC2_X = 0, VEC2_Y = 4 };
/** 80158D04 PSO3_Vec2_Add (20 instructions). self[0..1] += row(index)[0..1], where the row pointer comes from
 *  PSO3_Object_GetRowPtr (0x80158D54) for the index in r4. Returns the row pointer in r3 (f1 = old self[1]). */
void port_Vec2_Add(CPUState* ctx) {
    const u32 self = ctx->gpr[3], index = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    const u32 row = guest_call(ctx, PSO3_Object_GetRowPtr, index);
    double f1 = g_f32(ctx, self + VEC2_X);
    double f0 = g_f32(ctx, row + VEC2_X);
    f0 = (float)(f1 + f0);
    write_f32(ctx, self + VEC2_X, f0);
    f1 = g_f32(ctx, self + VEC2_Y);
    f0 = g_f32(ctx, row + VEC2_Y);
    f0 = (float)(f1 + f0);
    write_f32(ctx, self + VEC2_Y, f0);
    set_fpr(ctx, 1, f1);
    set_fpr(ctx, 0, f0);
    ctx->gpr[3] = row;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

#define ROW_TABLE_BASE G_ROW_TABLE_BASE   /* table of 8-byte rows */
/** 80158D54 PSO3_Object_GetRowPtr (12 instructions). Returns 0x803F2CF8 + 8 * PSO3_Table_GetPointer5(r3), i.e. the
 *  address of the 8-byte row selected by the table lookup (0x801575F4). */
void port_Object_GetRowPtr(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const u32 index = guest_call(ctx, PSO3_Table_GetPointer5, arg);
    ctx->gpr[3] = ROW_TABLE_BASE /* lis -0x7fc1; addi 0x2cf8 */ + (index << 3);
    port_frame_leave(ctx, 0x10);
}

enum {
    OBJ_POS = 0x38,                 /* vec3 position (TObjMotion based objects) */
    OBJ_ANGLE_Y = 0x60,             /* yaw angle used for the model rotation */
    PROJ_MODEL = 0x98,              /* path model entry */
    PROJ_ANIM_RECORD = 0x9C,        /* pointer to the animation record (+4 = frame count) */
    PROJ_PATH_POS = 0xA0,           /* path position / start time passed to NjMotion_SampleClamped */
    PROJ_ANIM_A = 0xA4,             /* f32: path time, advanced by the row's step A */
    PROJ_ANIM_B = 0xA8,             /* f32: second animation value (clamped to frame count - 1) */
    PROJ_OFFSET = 0xAC,             /* vec3: path sample at the current time */
    PROJ_PITCH = 0xB8,              /* s16 angle stepped toward the vertical target */
    PROJ_YAW = 0xBC,                /* s16 angle stepped toward the horizontal target */
    PROJ_ROLL = 0xC0,               /* s32 roll angle (limited to +-0x2000) */
    PROJ_ROLL_RATE = 0xC4,          /* s32 roll speed (limited to +-0x200) */
    PROJ_KIND = 0xC8,               /* s32: index into the steering row table */
    PROJ_COUNTDOWN = 0xCC,          /* s32: frames until the next sound */
    PROJROW_SIZE = 0x14,            /* steering row: 5 words */
    PROJROW_STEP_A = 4,             /* f32: per-frame step of animation value A */
    PROJROW_STEP_B = 8,             /* f32: per-frame step of animation value B */
    PROJROW_LOOKAHEAD = 0xC,        /* f32: time offset of the second path sample */
    PROJROW_TURN_LIMIT = 0x10,      /* max angle step per frame */
    PROJ_ROLL_DEADZONE = 0x30,      /* yaw error below which the roll levels out */
    PROJ_ROLL_RATE_STEP = 0x40,
    PROJ_ROLL_RATE_MAX = 0x200,
    PROJ_ROLL_MAX = 0x2000,
    PROJ_ROLL_LEVEL_STEP = 0x100,
    PPF_STK_P1 = 0x28,              /* path sample at the current time (vec3) */
    PPF_STK_P2 = 0x1C,              /* path sample at time + lookahead (vec3) */
    PPF_STK_DIR = 0x10,             /* P2 - P1 (vec3) */
    PPF_STK_TARGET = 0xC,           /* target angle written by Vec3_ToAngles, then by the pitch conversion */
    PPF_STK_ANGLE_AUX = 8,
    PPF_STK_DBL = 0x38,             /* fctiw result double (+4 = low word) */
    PPF_STK_DBL_LO = 0x3C,
    PROJ_R2_ZERO = 0x5238,          /* r2-0x5238: f32 0.0 */
    PROJ_R2_RAND_SCALE = 0x5230,    /* r2-0x5230: f32 2^-15: scale of rand() */
    PROJ_R2_COUNT_MUL = 0x5220,     /* r2-0x5220: f32 4.0 */
    PROJ_R2_COUNT_SPAN = 0x5224,    /* r2-0x5224: f32 30.0 */
    PROJ_R2_COUNT_BASE = 0x5228     /* r2-0x5228: f32 150.0: countdown = 150 + 30 * (4 * rand * 2^-15) frames */
};
#define PROJ_ROW_TABLE_PTR G_SD_BIRD_TABLE   /* pointer to the steering row table */
#define PROJ_ANGLE_SCALE   G_PROJ_ANGLE_SCALE           /* f64 10430.378 = 65536 / (2 pi): radians -> 16-bit angle */
/** 8019BDEC PSO3_TPathProjectileC_FollowPathAndSteer (143 instructions). Samples the projectile's motion path at the
 *  current time (+0xA4) and at time + the lookahead of the current steering row, turns the direction between the two
 *  samples into yaw/pitch targets, steps the two angles (+0xBC, +0xB8) toward them with the row's limit and then
 *  adjusts the roll (+0xC0) and its rate (+0xC4) depending on how far the yaw still has to turn
 *  (PSO3_Math_SubHalfwords). Returns the second sample call's result in r3. */
void port_TPathProjectileC_FollowPathAndSteer(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[30] = self;
    /* sample the path at the current time */
    set_fpr(ctx, 1, g_f32(ctx, self + PROJ_ANIM_A));
    guest_call(ctx, PSO3_NjMotion_SampleClamped, self, g_u32(ctx, self + PROJ_MODEL), g_u32(ctx, self + PROJ_PATH_POS), sp + PPF_STK_P1);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + PROJ_OFFSET, sp + PPF_STK_P1);
    u32 row = g_u32(ctx, PROJ_ROW_TABLE_PTR) + g_u32(ctx, self + PROJ_KIND) * PROJROW_SIZE;
    set_fpr(ctx, 1, (float)((double)g_f32(ctx, self + PROJ_ANIM_A) + (double)g_f32(ctx, row + PROJROW_LOOKAHEAD)));
    const u32 sample2 = guest_call(ctx, PSO3_NjMotion_SampleClamped, self, g_u32(ctx, self + PROJ_MODEL), g_u32(ctx, self + PROJ_PATH_POS), sp + PPF_STK_P2);
    ctx->gpr[31] = sample2;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + PPF_STK_DIR, sp + PPF_STK_P2);
    guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, sp + PPF_STK_DIR, sp + PPF_STK_P1);
    guest_call(ctx, PSO3_Vec3_ToAngles_8009F874, sp + PPF_STK_DIR, sp + PPF_STK_TARGET, sp + PPF_STK_ANGLE_AUX);
    row = g_u32(ctx, PROJ_ROW_TABLE_PTR) + g_u32(ctx, self + PROJ_KIND) * PROJROW_SIZE;
    const u32 yaw = guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, self + PROJ_YAW), g_u32(ctx, sp + PPF_STK_TARGET), g_u32(ctx, row + PROJROW_TURN_LIMIT));
    g_w32(ctx, self + PROJ_YAW, yaw);
    {
        const float dx = g_f32(ctx, sp + PPF_STK_P2) - g_f32(ctx, sp + PPF_STK_P1);
        const float dz = g_f32(ctx, sp + PPF_STK_P2 + 8) - g_f32(ctx, sp + PPF_STK_P1 + 8);
        ctx->gpr[29] = g_u32(ctx, self + PROJ_PITCH);
        set_fpr(ctx, 3, g_f32(ctx, sp + PPF_STK_P2));
        set_fpr(ctx, 1, dx);
        set_fpr(ctx, 2, dz);
    }
    const u32 pitch = ctx->gpr[29];
    guest_call(ctx, PSO3_atan2f_8001594C);               /* PSO3_atan2f(f1 = dx, f2 = dz) -> f1 */
    {
        const double scale = read_f64(ctx, PROJ_ANGLE_SCALE /* lis -0x7fbf; addi 0x1ec0 */);
        u64 bits = 0;
        ppc_fctiw(ctx, scale * ctx->fpr[1], true, &bits);
        g_w32(ctx, sp + PPF_STK_DBL, (u32)(bits >> 32));
        g_w32(ctx, sp + PPF_STK_DBL_LO, (u32)bits);
        g_w32(ctx, sp + PPF_STK_TARGET, (u32)bits);
    }
    row = g_u32(ctx, PROJ_ROW_TABLE_PTR) + g_u32(ctx, self + PROJ_KIND) * PROJROW_SIZE;
    const u32 pitchNew = guest_call(ctx, PSO3_S16_StepToward, pitch, g_u32(ctx, sp + PPF_STK_TARGET), g_u32(ctx, row + PROJROW_TURN_LIMIT));
    g_w32(ctx, self + PROJ_PITCH, pitchNew);
    const s32 diff = (s32)guest_call(ctx, PSO3_Math_SubHalfwords, pitch, g_u32(ctx, sp + PPF_STK_TARGET));
    if (diff > PROJ_ROLL_DEADZONE) {
        if ((s32)g_u32(ctx, self + PROJ_ROLL_RATE) > 0) g_w32(ctx, self + PROJ_ROLL_RATE, 0);
        g_w32(ctx, self + PROJ_ROLL_RATE, g_u32(ctx, self + PROJ_ROLL_RATE) - PROJ_ROLL_RATE_STEP);
        if ((s32)g_u32(ctx, self + PROJ_ROLL_RATE) < -PROJ_ROLL_RATE_MAX) g_w32(ctx, self + PROJ_ROLL_RATE, (u32)-PROJ_ROLL_RATE_MAX);
        g_w32(ctx, self + PROJ_ROLL, g_u32(ctx, self + PROJ_ROLL) + g_u32(ctx, self + PROJ_ROLL_RATE));
        if ((s32)g_u32(ctx, self + PROJ_ROLL) < -PROJ_ROLL_MAX) g_w32(ctx, self + PROJ_ROLL, (u32)-PROJ_ROLL_MAX);
    } else if (diff < -PROJ_ROLL_DEADZONE) {
        if ((s32)g_u32(ctx, self + PROJ_ROLL_RATE) < 0) g_w32(ctx, self + PROJ_ROLL_RATE, 0);
        g_w32(ctx, self + PROJ_ROLL_RATE, g_u32(ctx, self + PROJ_ROLL_RATE) + PROJ_ROLL_RATE_STEP);
        if ((s32)g_u32(ctx, self + PROJ_ROLL_RATE) > PROJ_ROLL_RATE_MAX) g_w32(ctx, self + PROJ_ROLL_RATE, PROJ_ROLL_RATE_MAX);
        g_w32(ctx, self + PROJ_ROLL, g_u32(ctx, self + PROJ_ROLL) + g_u32(ctx, self + PROJ_ROLL_RATE));
        if ((s32)g_u32(ctx, self + PROJ_ROLL) > PROJ_ROLL_MAX) g_w32(ctx, self + PROJ_ROLL, PROJ_ROLL_MAX);
    } else {
        g_w32(ctx, self + PROJ_ROLL_RATE, 0);
        const s32 roll = g_s32(ctx, self + PROJ_ROLL);
        if (roll > PROJ_ROLL_LEVEL_STEP) g_w32(ctx, self + PROJ_ROLL, (u32)(roll - PROJ_ROLL_LEVEL_STEP));
        else if (roll < -PROJ_ROLL_LEVEL_STEP) g_w32(ctx, self + PROJ_ROLL, (u32)(roll + PROJ_ROLL_LEVEL_STEP));
        else g_w32(ctx, self + PROJ_ROLL, 0);
    }
    ctx->gpr[3] = sample2;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x50);
}

/** 8019C1C0 PSO3_TPathProjectileC_Update (98 instructions). Per-frame update of a path-following projectile: advances
 * the two animation values (+0xA4 / +0xA8) by the per-kind step table, follows the path, clamps +0xA8 to the frame
 * count and, when the countdown +0xCC runs out, plays a sound at the projectile and rolls a new random countdown. */
void port_TPathProjectileC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[31] = self;

    /* anim A += stepTable[kind].f32 at +4 */
    u32 table = g_u32(ctx, PROJ_ROW_TABLE_PTR);
    u32 entry = table + g_u32(ctx, self + PROJ_KIND) * PROJROW_SIZE;
    ctx->gpr[4] = entry;
    set_fpr(ctx, 1, g_f32(ctx, self + PROJ_ANIM_A));
    set_fpr(ctx, 0, g_f32(ctx, entry + PROJROW_STEP_A));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, self + PROJ_ANIM_A, ctx->fpr[0]);

    if (guest_call(ctx, PSO3_TPathProjectileC_FollowPathAndSteer, self) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - PROJ_R2_ZERO));
        write_f32(ctx, self + PROJ_ANIM_A, ctx->fpr[0]);
    }

    /* anim B += stepTable[kind].f32 at +8; clamp to (frame count - 1) */
    const u32 kind = g_u32(ctx, self + PROJ_KIND);
    table = g_u32(ctx, PROJ_ROW_TABLE_PTR);
    entry = table + kind * PROJROW_SIZE;
    ctx->fpr[1] = read_f64(ctx, 0x80410000u + 0x1ED0u);   /* lis -0x7fbf; lfd 0x1ed0: 2^52 */
    set_fpr(ctx, 2, g_f32(ctx, self + PROJ_ANIM_B));
    g_w32(ctx, sp + 0x48, I2F_MAGIC_HI);
    ctx->gpr[3] = entry;
    set_fpr(ctx, 0, g_f32(ctx, entry + PROJROW_STEP_B));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
    write_f32(ctx, self + PROJ_ANIM_B, ctx->fpr[0]);
    u32 frames = g_u32(ctx, self + PROJ_ANIM_RECORD);               /* animation record */
    set_fpr(ctx, 2, g_f32(ctx, self + PROJ_ANIM_B));
    frames = g_u32(ctx, frames + 4);                     /* frame count */
    ctx->gpr[3] = frames;
    g_w32(ctx, sp + 0x4C, frames - 1);
    ctx->fpr[0] = read_f64(ctx, sp + 0x48);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    if (ctx->fpr[2] > ctx->fpr[0]) {                      /* fcmpo f2, f0 ; ble */
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - PROJ_R2_ZERO));
        write_f32(ctx, self + PROJ_ANIM_B, ctx->fpr[0]);
    }

    /* countdown */
    const u32 count = g_u32(ctx, self + PROJ_COUNTDOWN);
    ctx->gpr[3] = count;
    g_w32(ctx, self + PROJ_COUNTDOWN, count - 1);
    if ((s32)(count - 1) < 0) {
        const u32 src = 0x80410000u + 0x1E54u;           /* lis -0x7fbf; addi 0x1e54: a 12-byte vector */
        const u32 w0 = g_u32(ctx, src), w1 = g_u32(ctx, src + 4), w2 = g_u32(ctx, src + 8);
        g_w32(ctx, sp + 8, w0); g_w32(ctx, sp + 0xC, w1); g_w32(ctx, sp + 0x10, w2);
        guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, sp + 0x14);
        guest_call(ctx, PSO3_Nj_TranslateV_80387300, sp + 0x14, self + OBJ_POS);          /* PSO3_Nj_TranslateV(position) */
        guest_call(ctx, PSO3_Nj_RotateY_80387898, sp + 0x14, g_u32(ctx, self + OBJ_ANGLE_Y)); /* PSO3_Nj_RotateY(angle) */
        guest_call(ctx, PSO3_Nj_TranslateV_80387300, sp + 0x14, self + 0xAC);          /* PSO3_Nj_TranslateV(offset) */
        guest_call(ctx, PSO3_Nj_CalcPoint_80386F90, sp + 0x14, sp + 8, sp + 8);       /* PSO3_Nj_CalcPoint(m, v, v) */
        guest_call(ctx, PSO3_SE_Play_80130608, 0x38B, self + OBJ_POS, 0x7F, 0);     /* PSO3_SE_Play(sound 0x38B at position) */
        const u32 r = guest_call(ctx, SDK_rand);
        const u32 x = r ^ I2F_SIGN_FLIP;
        ctx->gpr[3] = x;
        g_w32(ctx, sp + 0x4C, x);
        ctx->fpr[1] = read_f64(ctx, 0x80410000u + 0x1EC8u);               /* 2^52 + 2^31 */
        g_w32(ctx, sp + 0x48, I2F_MAGIC_HI);
        set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - PROJ_R2_RAND_SCALE));
        ctx->fpr[0] = read_f64(ctx, sp + 0x48);
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - PROJ_R2_COUNT_MUL));
        set_fpr(ctx, 4, (float)(ctx->fpr[0] - ctx->fpr[1]));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - PROJ_R2_COUNT_SPAN));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - PROJ_R2_COUNT_BASE));
        set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[4]));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
        fmadds_to_fpr(ctx, 0, 1, 2, 0);                                        /* f0 = f1*f2 + f0 */
        u64 bits = 0;
        if (!ppc_fctiw(ctx, ctx->fpr[0], true, &bits)) port_branch("TPathProjectileC_Update: float conversion refused");
        { union { u64 u; double d; } cv = { bits }; ctx->fpr[0] = cv.d; }
        g_w32(ctx, sp + 0x50, (u32)(bits >> 32)); g_w32(ctx, sp + 0x54, (u32)bits);
        g_w32(ctx, self + PROJ_COUNTDOWN, (u32)bits);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x60);
}

#define PAD_PORT_TABLE G_PAD_PORT_TABLE   /* u32[4]: peripheral handle per pad port */
enum { PERIPH_INFO_PTR = 0x30 };     /* peripheral +0x30: pointer to the info record whose word 0 bit 0 = active */
/** 8019F858 PSO3_Pad_IsPortActive (21 instructions). For a port number 0..3 returns bit 0 of the first word of the
 *  peripheral record (PSO3_Nj_GetPeripheral 0x8038D318 of the port table entry at 0x80466BF0); otherwise 0. */
void port_Pad_IsPortActive(CPUState* ctx) {
    const s32 port = (s32)ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    if (port < 0 || port > 3) {
        ctx->gpr[3] = 0;
    } else {
        const u32 entry = g_u32(ctx, PAD_PORT_TABLE /* lis -0x7fba; addi 0x6bf0 */ + ((u32)port << 2));
        const u32 periph = guest_call(ctx, PSO3_Nj_GetPeripheral_8038D318, entry);
        const u32 info = g_u32(ctx, periph + PERIPH_INFO_PTR);
        ctx->gpr[0] = g_u32(ctx, info);
        ctx->gpr[3] = ctx->gpr[0] & 1;
    }
    port_frame_leave(ctx, 0x10);
}

enum {
    KFI_OUT = 0x1C,          /* f32[4]: interpolated output (also the sprite position) */
    KFI_OUT_1 = 0x20, KFI_OUT_2 = 0x24, KFI_OUT_3 = 0x28,
    KFI_TO_0 = 0x3C, KFI_TO_1 = 0x40, KFI_TO_2 = 0x44, KFI_TO_3 = 0x48,   /* f32[4]: target values */
    KFI_FROM_0 = 0x5C, KFI_FROM_1 = 0x60,                                  /* f32[2]: start values */
    KFI_WEIGHT_1 = 0x64,     /* f32 blend weight */
    KFI_WEIGHT_2 = 0x68,     /* f32 blend weight */
    KFI_ALPHA = 0x6C,        /* u8 alpha */
    KFI_SEGMENT = 0x70,      /* s32 segment index */
    KFI_ACTIVE = 0x74,       /* s32: non-zero while running */
    KFI_TICK = 0x78,         /* u32 tick counter */
    KFI_R2_ONE = 0x4AA4,     /* r2-0x4AA4: f32 1.0 */
    KFI_R2_ALPHA_MAX = 0x4AA0, /* r2-0x4AA0: f32 255.0 */
    KFI_R2_SCALE_MUL = 0x4AAC, /* r2-0x4AAC: f32 0.001 */
    KFI_R2_SCALE_ADD = 0x4AB0  /* r2-0x4AB0: f32 0.99 */
};
#define KFI_I2F_BIAS_UNSIGNED G_KFI_I2F_BIAS_UNSIGNED   /* f64 2^52 */
#define KFI_I2F_BIAS_SIGNED   G_KFI_I2F_BIAS_SIGNED   /* f64 2^52 + 2^31 */
#define KFI_LEN_TABLE         G_KFI_LEN_TABLE   /* u32[]: tick length of each segment */
#define KFI_PAIR_TABLE        G_KFI_PAIR_TABLE   /* f32 (start, end) pairs, 8 bytes per segment */
/** 801D2954 PSO3_TKeyframeInterp_Render (43 instructions). When the object has a sprite count at +0x74 and the ad-draw
 *  controller is not in state 1, draws the keyframe sprite quad in 2D (alpha byte +0x6c, scale from the int at +0x70). */
void port_TKeyframeInterp_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    ctx->gpr[0] = g_u32(ctx, self + KFI_ACTIVE);
    if (g_u32(ctx, self + KFI_ACTIVE) != 0) {
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance);
        if (ctx->gpr[3] != 1) {
            guest_call(ctx, PSO3_Nj_SetAlphaBlendDefault_8009F5B8);
            guest_call(ctx, PSO3_Nj_Begin2D_8038D610, 1);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, SDA_KFI_TEXLIST));
            const u32 color = (g_u8(ctx, self + KFI_ALPHA) << 24) | 0x00FFFFFFu;
            guest_call(ctx, PSO3_Nj_SetSpriteTexAndColor_8038D904, 0, color);
            const u32 count = g_u32(ctx, self + KFI_SEGMENT);
            g_w32(ctx, sp + 8, I2F_MAGIC_HI);
            g_w32(ctx, sp + 0xC, count ^ I2F_SIGN_FLIP);
            set_fpr(ctx, 2, read_f64(ctx, 0x80410000u + 0x4020u));  /* lis -0x7fbf; lfd 0x4020 */
            set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - KFI_R2_SCALE_MUL));
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - KFI_R2_SCALE_ADD));
            set_fpr(ctx, 1, (float)(read_f64(ctx, sp + 8) - ctx->fpr[2]));   /* fsubs */
            fmadds_to_fpr(ctx, 1, 3, 1, 0);                           /* fmadds f1 = f3*f1 + f0 */
            ctx->gpr[3] = self + KFI_OUT;
            ctx->gpr[4] = count;
            guest_call(ctx, PSO3_Nj_DrawSpriteQuad_8038D670, self + KFI_OUT, count);  /* PSO3_Nj_DrawSpriteQuad(pos, f1 = scale) */
            guest_call(ctx, PSO3_Nj_End2D_8038D650);
            guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 801D2A9C PSO3_TKeyframeInterp_Update (108 instructions). Advances a keyframe interpolator by one tick. While active
 * (self+0x74 != 0) the tick counter self+0x78 is incremented; segment self[0x70] has length table[seg] (0x80413FF4). Inside the
 * segment two blend weights (self+0x64 / self+0x68) and a byte (self+0x6C, scaled by a constant) are derived from the tick
 * counter and the segment's start/end values (pairs at 0x80413FCC); past the segment end the byte is 0. Finally the output
 * vector self+0x1C..0x28 is interpolated between the values at 0x5C/0x60 (start) and 0x3C..0x48 (target) with the weights. */
void port_TKeyframeInterp_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x40);
    if (g_s32(ctx, self + KFI_ACTIVE) == 0) {
        port_frame_leave(ctx, 0x40);
        return;
    }
    const u32 lenTable = KFI_LEN_TABLE;                               /* lis -0x7fbf; addi 0x3ff4 */
    const u32 pairs = KFI_PAIR_TABLE;                                  /* lis -0x7fbf; addi 0x3fcc: (start,end) float pairs, 8 bytes per segment */
    const u32 pairs2 = pairs + 4;
    g_w32(ctx, self + KFI_TICK, g_u32(ctx, self + KFI_TICK) + 1);
    const u32 seg = g_u32(ctx, self + KFI_SEGMENT);
    const u32 tick = g_u32(ctx, self + KFI_TICK);
    const u32 len = g_u32(ctx, lenTable + seg * 4);
    if (tick < len + 1) {                                           /* cmplw tick, len+1 ; bge -> past the end */
        const u32 seg8 = seg << 3;
        const double bias2 = read_f64(ctx, KFI_I2F_BIAS_UNSIGNED);               /* lis -0x7fbf; lfd 0x4028: 2^52 (unsigned magic) */
        const double bias1 = read_f64(ctx, KFI_I2F_BIAS_SIGNED);               /* lis -0x7fbf; lfd 0x4020: 2^52 + 2^31 (signed magic) */
        g_w32(ctx, sp + 0x14, len);
        g_w32(ctx, sp + 0x10, I2F_MAGIC_HI);
        double f0 = read_f64(ctx, sp + 0x10);
        const double f7 = g_f32(ctx, GUEST_R2 - KFI_R2_ONE);
        const double f8 = g_f32(ctx, pairs + seg8);
        f0 = (float)(f0 - bias2);
        double f2 = g_f32(ctx, pairs2 + seg8);
        double f1 = (float)(f8 - f7);
        g_w32(ctx, sp + 0x0C, len);
        const double f6 = (float)(f2 - f7);
        g_w32(ctx, sp + 8, I2F_MAGIC_HI);
        f1 = (float)(f1 / f0);
        f0 = read_f64(ctx, sp + 8);
        g_w32(ctx, sp + 0x1C, tick ^ I2F_SIGN_FLIP);
        f2 = g_f32(ctx, GUEST_R2 - KFI_R2_ALPHA_MAX);
        g_w32(ctx, sp + 0x18, I2F_MAGIC_HI);
        g_w32(ctx, sp + 0x20, I2F_MAGIC_HI);
        double f4 = (float)(f0 - bias2);
        f0 = read_f64(ctx, sp + 0x18);
        g_w32(ctx, sp + 0x28, I2F_MAGIC_HI);
        f0 = (float)(f0 - bias1);
        f4 = (float)(f6 / f4);
        g_w32(ctx, sp + 0x30, I2F_MAGIC_HI);
        f0 = h110_g1_fnmsubs(ctx, f1, f0, f8);
        write_f32(ctx, self + KFI_WEIGHT_1, f0);                                /* weight 1 */

        g_w32(ctx, sp + 0x24, g_u32(ctx, self + KFI_TICK) ^ I2F_SIGN_FLIP);
        f0 = g_f32(ctx, pairs2 + (g_u32(ctx, self + KFI_SEGMENT) << 3));
        f1 = read_f64(ctx, sp + 0x20);
        f1 = (float)(f1 - bias1);
        f0 = h110_g1_fnmsubs(ctx, f4, f1, f0);
        write_f32(ctx, self + KFI_WEIGHT_2, f0);                                /* weight 2 */

        const u32 len2 = g_u32(ctx, lenTable + g_u32(ctx, self + KFI_SEGMENT) * 4);
        g_w32(ctx, sp + 0x34, g_u32(ctx, self + KFI_TICK) ^ I2F_SIGN_FLIP);
        g_w32(ctx, sp + 0x2C, len2);
        f0 = read_f64(ctx, sp + 0x30);
        f1 = read_f64(ctx, sp + 0x28);
        f0 = (float)(f0 - bias1);
        f1 = (float)(f1 - bias2);
        f1 = (float)(f7 / f1);
        f0 = h110_g1_fnmsubs(ctx, f1, f0, f7);
        f0 = (float)(f2 * f0);
        u64 bits;                                                   /* fctiwz */
        if (!ppc_fctiw(ctx, f0, true, &bits)) { union { double d; u64 u; } x = { f0 }; bits = x.u; }
        g_w32(ctx, sp + 0x38, (u32)(bits >> 32));
        g_w32(ctx, sp + 0x3C, (u32)bits);
        g_w8(ctx, self + KFI_ALPHA, (u32)bits);
        ctx->fpr[0] = f0;
    } else {
        g_w8(ctx, self + KFI_ALPHA, 0);
    }
    h110_g1_lerp(ctx, self, KFI_FROM_0, KFI_TO_0, KFI_WEIGHT_1, KFI_OUT);
    h110_g1_lerp(ctx, self, KFI_FROM_1, KFI_TO_1, KFI_WEIGHT_2, KFI_OUT_1);
    h110_g1_lerp(ctx, self, KFI_FROM_0, KFI_TO_2, KFI_WEIGHT_1, KFI_OUT_2);
    h110_g1_lerp(ctx, self, KFI_FROM_1, KFI_TO_3, KFI_WEIGHT_2, KFI_OUT_3);
    port_frame_leave(ctx, 0x40);
}

enum { ZEROD_SIZE = 6, ZEROD_ID = 4 };   /* 6 bytes cleared, then the halfword at +4 set to 0xFFFF */
/** 801DEB54 PSO3_Mem_ZeroThunkD (15 instructions). Zeroes the first 6 bytes of the object (memset) and sets the
 *  halfword at +4 to 0xFFFF. Returns memset's result in r3. */
void port_Mem_ZeroThunkD(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, SDK_memset, self, 0, ZEROD_SIZE);
    ctx->gpr[0] = 0xFFFFFFFFu;
    g_w16(ctx, self + ZEROD_ID, 0xFFFF);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

#define ROTY_CONST_IN  G_ROTY_CONST_IN   /* vec3 transformed ... */
#define ROTY_CONST_OUT G_VELOCITY_CONSTANT_VEC   /* ... into this vec3 */
/** 801E1998 PSO3_Vec3_RotateYConst (23 instructions). Pushes a matrix, rotates it about Y by the angle argument and
 * transforms the constant vector at 0x8046D340 into the one at 0x8046D34C, then pops. */
void port_Vec3_RotateYConst(CPUState* ctx) {
    const u32 angle = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = angle;
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);                   /* PSO3_Nj_UnitMatrix(0) */
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, angle);            /* PSO3_Nj_RotateY(0, angle) */
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0,
               ROTY_CONST_IN /* lis -0x7fb9; addi -0x2cc0 */, ROTY_CONST_OUT /* lis -0x7fb9; addi -0x2cb4 */); /* PSO3_Nj_CalcVector */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum {
    SUMVEC_VF_GET_VECTOR = 0x10,   /* vtable slot of the object method that writes its vec3 to r5 */
    SUMVEC_STK_DELTA = 8,          /* stack vec3 filled by that method (x, y at +4, z at +8) */
    SUMVEC_STK_TOTAL = 0x14,       /* stack vec3: running total */
    SUMVEC_R2_ZERO = 0x4868        /* r2-0x4868: f32 0.0 */
};
/** 801E1A94 PSO3_Vec3_Copy_ThunkAD (46 instructions). Sums the vector each of `count` objects (array r3, pointer
 *  array of objects) returns from its vtable method +0x10 (called with r4 = arg, r5 = out vec3), and copies the
 *  running total into the vector at r6. */
void port_Vec3_Copy_ThunkAD(CPUState* ctx) {
    const u32 objs = ctx->gpr[3], count = ctx->gpr[4], arg = ctx->gpr[5], out = ctx->gpr[6];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    const float zero = g_f32(ctx, GUEST_R2 - SUMVEC_R2_ZERO);
    set_fpr(ctx, 0, zero);
    ctx->gpr[26] = objs; ctx->gpr[27] = count; ctx->gpr[28] = arg; ctx->gpr[29] = out;
    u32 index = 0;
    ctx->gpr[30] = 0; ctx->gpr[31] = 0;
    /* start the running total at (0, 0, 0) */
    write_f32(ctx, sp + SUMVEC_STK_TOTAL, zero);                            /* running total x */
    write_f32(ctx, sp + SUMVEC_STK_TOTAL + 4, zero);                            /* y */
    write_f32(ctx, sp + SUMVEC_STK_TOTAL + 8, zero);                            /* z */
    /* for each object: ask it for its vector and add it to the total */
    while ((s32)index < (s32)count) {
        const u32 obj = g_u32(ctx, objs + index * 4);
        const u32 method = g_u32(ctx, g_u32(ctx, obj) + SUMVEC_VF_GET_VECTOR);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, obj, arg, sp + SUMVEC_STK_DELTA);
        const float tx = g_f32(ctx, sp + SUMVEC_STK_TOTAL), ty = g_f32(ctx, sp + SUMVEC_STK_TOTAL + 4), tz = g_f32(ctx, sp + SUMVEC_STK_TOTAL + 8);
        const float dx = g_f32(ctx, sp + SUMVEC_STK_DELTA), dy = g_f32(ctx, sp + SUMVEC_STK_DELTA + 4), dz = g_f32(ctx, sp + SUMVEC_STK_DELTA + 8);
        index++;
        ctx->gpr[30] = index; ctx->gpr[31] = index * 4;
        set_fpr(ctx, 4, (float)(tx + dx));
        set_fpr(ctx, 3, ty);
        set_fpr(ctx, 2, (float)(ty + dy));
        set_fpr(ctx, 1, tz);
        set_fpr(ctx, 0, (float)(tz + dz));
        write_f32(ctx, sp + SUMVEC_STK_TOTAL, ctx->fpr[4]);
        write_f32(ctx, sp + SUMVEC_STK_TOTAL + 4, ctx->fpr[2]);
        write_f32(ctx, sp + SUMVEC_STK_TOTAL + 8, ctx->fpr[0]);
    }
    /* copy the total to the caller's output vector */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, out, sp + SUMVEC_STK_TOTAL);           /* PSO3_Vec3_Copy(dst, src) */
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x40);
}

/** Board square scan helper layout used by 801F3450: board (r28) +4 s16 width, +6 s16 height, rows of 0x10 bytes
 *  starting at +8; byte (x, y) lives at board + 8 + y * 0x10 + x. */

enum {
    BOARD_WIDTH = 4,               /* s16: board width in squares */
    BOARD_HEIGHT = 6,              /* s16: board height in squares */
    BOARD_CELLS = 8,               /* first cell byte; cells are laid out in rows */
    BOARD_ROW_SIZE = 0x10,         /* bytes per board row */
    CARDSLOT_CARD_ID = 8,          /* s16: card id of a card slot record */
    CARDSLOT_X = 0x19,             /* s8: board column of the card */
    CARDSLOT_Y = 0x1A,             /* s8: board row of the card */
    ACTION_MODE_STAMP_RANGE = 3,   /* the only mode that stamps an attack range */
    STAMP_TEAMREC_SIZE = 0x175C,   /* bytes per team record of the battle context */
    STAMP_PATTERN_SIZE = 4,        /* the range pattern is 4 squares around the card (x - 4, y - 4, size 4) */
    STAMP_STK_MASK_B = 0x1C,       /* range mask buffer of the controller branch */
    STAMP_STK_CARD_POS = 0x18,     /* explicit branch: card position (x at +0, y at +1) from FindCardEntryAndIsLive */
    STAMP_STK_ARG9 = 8,            /* outgoing stack arguments 9..12 of ApplyCardRangePattern */
    STAMP_STK_ARG10 = 0xC,
    STAMP_STK_ARG11 = 0x10,
    STAMP_STK_ARG12 = 0x14,
    STAMP_STK_ACT_B = 0x70,        /* action context of the controller branch */
    STAMP_STK_ACT_B_TEAM = 0x73,   /* its team index byte */
    STAMP_STK_MASK_A = 0xD4,       /* range mask buffer of the explicit branch */
    STAMP_STK_ACT_A = 0x128,       /* action context of the explicit branch */
    STAMP_STK_ACT_A_TEAM = 0x12B   /* its team index byte */
};
/** 801E3558 PSO3_CardReq_ExecAction_StampActionRange (195 instructions). For action mode 3 only: works out the card's
 * attack range pattern and stamps it into the board overlay (PSO3_Board_StampRangePattern / ApplyCardRangePattern).
 * Args: r3 mode (3 = range stamp), r4 team mask, r5/r6 card slot / team index, r7 target card ref, r8 battle context,
 * r9 stamp value, r10 explicit board context (0 = use the current battle controller, and the card is looked up by slot). */
void port_CardReq_ExecAction_StampActionRange(CPUState* ctx) {
    const u32 mode = ctx->gpr[3];
    u32 saved[13];
    for (int i = 0; i < 13; i++) saved[i] = ctx->gpr[19 + i];
    const u32 sp = port_frame_enter(ctx, 0x1D0);
    u32 teamMask = ctx->gpr[19] = ctx->gpr[4];
    u32 cardSlot = ctx->gpr[20] = ctx->gpr[5];
    u32 teamIndex = ctx->gpr[21] = ctx->gpr[6];
    u32 targetRef = ctx->gpr[22] = ctx->gpr[7];
    u32 battleCtx = ctx->gpr[23] = ctx->gpr[8];
    u32 stampValue = ctx->gpr[24] = ctx->gpr[9];
    u32 r25 = ctx->gpr[25] = ctx->gpr[10];
    do {
        /* only action mode 3 with a valid card slot and team index stamps a range */
        if (mode != ACTION_MODE_STAMP_RANGE) break;
        if ((s32)cardSlot < 0) break;
        if ((s32)teamIndex < 0) break;
        if (r25 != 0) {
            /* ---- explicit board context: the card is the slot record's card id ---- */
            /* the card id comes from the slot record */
            u32 rec = guest_call(ctx, PSO3_CardSlotRec_Get_801EF58C, cardSlot, teamIndex, battleCtx);
            cardSlot = ctx->gpr[20] = rec ? (u32)g_s16(ctx, rec + CARDSLOT_CARD_ID) : 0xFFFFFFFFu;
            guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, sp + STAMP_STK_ACT_A);
            if ((s16)cardSlot == -1) break;
            if (guest_call(ctx, PSO3_ActionCtx_SetupTargeting, sp + STAMP_STK_ACT_A, 0, targetRef, cardSlot, 0xFFFFFFFFu) == 0) break;   /* SetupTargeting */
            if (teamMask == 0) break;
            g_w8(ctx, sp + STAMP_STK_ACT_A_TEAM, guest_call(ctx, PSO3_TeamMask_ToIndex, teamMask));
            if (guest_call(ctx, PSO3_BattleCtx_FindCardEntryAndIsLive, r25, cardSlot, sp + STAMP_STK_CARD_POS) == 0) break;   /* FindCardEntryAndIsLive */
            if (guest_call(ctx, PSO3_Board_BuildRangeMaskForAttack, r25, sp + STAMP_STK_ACT_A, sp + STAMP_STK_MASK_A) == 0) break;   /* BuildRangeMaskForAttack */
            const u32 x = (u32)g_s8(ctx, sp + STAMP_STK_CARD_POS) - STAMP_PATTERN_SIZE, y = (u32)g_s8(ctx, sp + STAMP_STK_CARD_POS + 1) - STAMP_PATTERN_SIZE;
            guest_call(ctx, PSO3_Board_StampRangePattern, sp + STAMP_STK_MASK_A, x, y, STAMP_PATTERN_SIZE, stampValue);
            break;
        }
        /* ---- current battle controller; the card is found through the team's slot records ---- */
        /* controller branch: find the card through the team's slot records */
        u32 controller = ctx->gpr[26] = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
        const u32 teamRec = battleCtx + teamIndex * STAMP_TEAMREC_SIZE;
        const u32 r0w = g_u32(ctx, teamRec + 0x28);
        u32 r28 = ctx->gpr[28] = g_u32(ctx, teamRec + 0x2C);
        r25 = ctx->gpr[25] = 0;
        u32 r29 = ctx->gpr[29] = r0w == 0 ? 0 : cardSlot;                         /* addic/subfe mask: zero when the word is 0 */
        const u32 r27 = ctx->gpr[27] = r28 == 0 ? 1 : 0;                     /* cntlzw >> 5 */
        u32 cardX, cardY;
        u32 rec = guest_call(ctx, PSO3_CardSlotRec_Get_801EF58C, r29, teamIndex, battleCtx);
        if (rec) {
            cardX = ctx->gpr[31] = (u32)g_s8(ctx, rec + CARDSLOT_X);
            cardY = ctx->gpr[30] = (u32)g_s8(ctx, rec + CARDSLOT_Y);
            r25 = ctx->gpr[25] = guest_call(ctx, PSO3_BattleCtx_GetCardStatePtr, r29, teamIndex, battleCtx);
        } else {
            cardX = ctx->gpr[31] = 0xFFFFFFFFu;
            cardY = ctx->gpr[30] = 0xFFFFFFFFu;
        }
        rec = guest_call(ctx, PSO3_CardSlotRec_Get_801EF58C, cardSlot, teamIndex, battleCtx);
        if (rec) {
            r29 = ctx->gpr[29] = (u32)g_s16(ctx, rec + CARDSLOT_CARD_ID);
            r25 = ctx->gpr[25] = guest_call(ctx, PSO3_BattleCtx_GetCardStatePtr, cardSlot, teamIndex, battleCtx);
        } else {
            r29 = ctx->gpr[29] = 0xFFFFFFFFu;
        }
        guest_call(ctx, PSO3_ActionCtx_PrepareExec_801E50A4, sp + STAMP_STK_ACT_B);
        if (r25 != 0) {
            if (guest_call(ctx, PSO3_ActionCtx_SetupTargeting, sp + STAMP_STK_ACT_B, r25, targetRef, 0xFFFFFFFFu, 0xFFFFFFFFu) != 0) {
                if (teamMask == 0) break;
                g_w8(ctx, sp + STAMP_STK_ACT_B_TEAM, guest_call(ctx, PSO3_TeamMask_ToIndex, teamMask));
                if (guest_call(ctx, PSO3_Board_BuildRangeMaskForAttack, controller, sp + STAMP_STK_ACT_B, sp + STAMP_STK_MASK_B) == 0) break;
                guest_call(ctx, PSO3_Board_StampRangePattern, sp + STAMP_STK_MASK_B, cardX - STAMP_PATTERN_SIZE, cardY - STAMP_PATTERN_SIZE, STAMP_PATTERN_SIZE, stampValue);
                break;
            }
        }
        /* no targeting: stamp through the card-range pattern table instead */
        u32 r20n, r21n;
        if ((s16)targetRef != -1) {
            r20n = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, targetRef);
            ctx->gpr[20] = r20n;
            const u32 idSelf = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, r29);
            r20n = ctx->gpr[20] = (u32)(s32)(s16)guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_Thunk, idSelf, r20n);   /* GetCardRecordForPlayer_Thunk, extsh */
            r21n = ctx->gpr[21] = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_Thunk2, r29, battleCtx);     /* GetCardRecordForPlayer_Thunk2 */
            r21n |= guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_Thunk2, targetRef, battleCtx);
            ctx->gpr[21] = r21n;
        } else {
            r20n = ctx->gpr[20] = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, r29);
            r21n = ctx->gpr[21] = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_Thunk2, r29, battleCtx);
        }
        if (teamMask == 0) break;
        const u32 team = guest_call(ctx, PSO3_TeamMask_ToIndex, teamMask);
        g_w32(ctx, sp + STAMP_STK_ARG9, r27);
        g_w32(ctx, sp + STAMP_STK_ARG10, r21n);
        g_w32(ctx, sp + STAMP_STK_ARG11, targetRef);
        g_w32(ctx, sp + STAMP_STK_ARG12, r29);
        guest_call(ctx, PSO3_Board_ApplyCardRangePattern, cardX, cardY, team, r20n, STAMP_PATTERN_SIZE, 0, stampValue, r28);
    } while (0);
    for (int i = 0; i < 13; i++) ctx->gpr[19 + i] = saved[i];
    port_frame_leave(ctx, 0x1D0);
}

enum { BITSCAN_WIDTH = 32 };   /* bits in a word */
/** 801E9D6C PSO3_Bits_ScanForward (13 instructions). Index (0..31) of the lowest set bit of r3, or 0 when r3 is 0. */
void port_Bits_ScanForward(CPUState* ctx) {
    const u32 value = ctx->gpr[3];
    /* test the bits from the lowest one up; the first set bit is the result */
    for (u32 bit = 0; bit < BITSCAN_WIDTH; bit++) {
        if ((1u << bit) & value) { ctx->gpr[3] = bit; return; }
    }
    /* no bit set */
    ctx->gpr[3] = 0;
}

enum {
    MASKTBL_ROWS = 27,        /* rows of the table */
    MASKTBL_ROW_SIZE = 12,    /* bytes per row: id word, mask word, one more word */
    MASKTBL_MASK = 4          /* offset of the mask word in a row */
};
/** 801ECA2C PSO3_Table_OrMasksById (16 instructions). ORs together the mask word (+4) of every one of the 27 12-byte rows
 * of the table at 0x8046DA78 whose first word equals the id in r3; returns the OR (0 if none). */
void port_Table_OrMasksById(CPUState* ctx) {
    const s32 id = (s32)ctx->gpr[3];
    const u32 table = G_GAME_CARDSTATE_LIVE_BITS;                                  /* lis -0x7fb9; addi -0x2588 */
    u32 result = 0;
    /* OR the masks of all rows with a matching id */
    for (u32 row = 0; row < MASKTBL_ROWS; row++) {
        const u32 entry = table + row * MASKTBL_ROW_SIZE;
        if (id == g_s32(ctx, entry)) result |= g_u32(ctx, entry + MASKTBL_MASK);
    }
    ctx->gpr[3] = result;
}

enum {
    ZEROS_SIZE = 0x24,       /* bytes cleared */
    ZEROS_ID_A = 0,          /* halfwords set to 0xFFFF (invalid) afterwards */
    ZEROS_ID_B = 0x18,
    ZEROS_ID_C = 0x1A
};
/** 801EFD70 PSO3_Mem_ZeroThunkS (17 instructions). Clears a 0x24-byte record (memset) and sets the three halfwords at
 * +0, +0x18 and +0x1A to 0xFFFF (invalid). Returns memset's result (the record). */
void port_Mem_ZeroThunkS(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* clear the record */
    guest_call(ctx, SDK_memset, self, 0, ZEROS_SIZE);
    /* mark the three ids invalid */
    g_w16(ctx, self + ZEROS_ID_C, 0xFFFF);
    g_w16(ctx, self + ZEROS_ID_B, 0xFFFF);
    g_w16(ctx, self + ZEROS_ID_A, 0xFFFF);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801F00D8 PSO3_CardReq_Req8046dc68_Update (245 instructions). Per-frame update of a card-battle "request" prompt
 * (animation timer +0x1C, next-step threshold +0x20, step counter +0x24, two random dice +0x28/+0x2C). */
enum { REQ_VTABLE = 8, VT_PAD_TEST = 0x48 };   /* card request object: vtable at +8; slot 0x48 = (self, mask, 0, 0) pad-mask test */
enum {
    H110G5_REQ_TIMER = 0x1C,        /* s32: frame counter, 0 = not started */
    H110G5_REQ_THRESHOLD = 0x20,    /* s32: timer value at which the next step happens */
    H110G5_REQ_STEPS = 0x24,        /* s32: step counter */
    H110G5_REQ_DICE = 0x28          /* two s32: random values 1..6 */
};
enum { ACTREC_TARGET = 0x6C };         /* action-list record (ActionList_GetActiveRecord) */
enum { ACTIVEFIELD_6C = 0x6C };       /* active field record (ActionList_GetActiveField194) */
enum {
    H110G5_ACT_STARTED = 0x78,         /* record / field word: set once the action has been started */
    H110G5_ACT_STEP_LIMIT = 0x7C,      /* record: step limit (<= 0 = no limit) */
    H110G5_ACT_DICE_SHOWN = 8,         /* field: the die value shown on the prompt */
    H110G5_REQ_ROLL_END_FRAME = 0x3C,  /* the dice keep rolling until the timer reaches this */
    H110G5_REQ_SHOW_END_FRAME = 0x5A,  /* then the result is shown until this frame */
    H110G5_SE_PROMPT = 0x5143E,        /* sound id played when the prompt starts */
    H110G5_R2_DICE_SCALE_A = 0x4794,   /* r2-0x4794: f32 3.0517578125e-05 (2^-15) */
    H110G5_R2_DICE_SCALE_B = 0x4798    /* r2-0x4798: f32 1024.0 (rand * 2^-15 * 1024 = 0..1023 -> die) */
};
#define H110G5_I2F_BIAS_SIGNED (0x80410000u + 0x4F10u)   /* f64 2^52 + 2^31 */
/* two random dice 1..6 into self+0x28 / +0x2C; hi/out are the stack offsets of the magic double and the fctiwz result */
static void h110_g5_roll(CPUState* ctx, u32 self, u32 sp, u32 hi, u32 out) {
    const float k1 = g_f32(ctx, GUEST_R2 - H110G5_R2_DICE_SCALE_A), k2 = g_f32(ctx, GUEST_R2 - H110G5_R2_DICE_SCALE_B);
    const double bias = read_f64(ctx, H110G5_I2F_BIAS_SIGNED);     /* 2^52 + 2^31 */
    for (u32 i = 0; i < 2; i++) {
        const u32 r = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + hi + 4, r ^ I2F_SIGN_FLIP);
        g_w32(ctx, sp + hi, I2F_MAGIC_HI);
        float v = (float)(read_f64(ctx, sp + hi) - bias);
        v = (float)((double)k1 * v);
        v = (float)((double)k2 * v);
        u64 bits = 0;
        if (!ppc_fctiw(ctx, v, true, &bits)) port_branch("CardReq_Update: float conversion refused");
        g_w32(ctx, sp + out, (u32)(bits >> 32)); g_w32(ctx, sp + out + 4, (u32)bits);
        const s32 n = (s32)g_u32(ctx, sp + out + 4);
        const s32 q = port_div(n, 6);
        const u32 die = (u32)(n - q * 6 + 1);
        ctx->gpr[3] = die;
        g_w32(ctx, self + H110G5_REQ_DICE + 4 * i, die);
    }
}
/* the "start the action" tail: copy the active record's word 0 into the field block, set its +0x78 flag, run vf78 */
static void h110_g5_start_action(CPUState* ctx, u32 self) {
    /* copy the record's first word to the field and start the action */
    const u32 rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
    const u32 word0 = g_u32(ctx, rec);
    ctx->gpr[28] = word0;
    u32 field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self);
    g_w32(ctx, field, word0);
    ctx->gpr[28] = 1;
    field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self);
    g_w32(ctx, field + H110G5_ACT_STARTED, 1);
    guest_call(ctx, PSO3_ActionList_CallActiveVf78, self);
}
static void h110_g5_req_body(CPUState* ctx, u32 self, u32 sp) {
    /* timer running: roll the dice for a while, then show the result and start the action */
    const u32 timer = g_u32(ctx, self + H110G5_REQ_TIMER);
    ctx->gpr[4] = timer;
    if (timer != 0) {
        ctx->gpr[28] = 1;
        g_w32(ctx, self + H110G5_REQ_TIMER, timer + 1);
        u32 field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self);
        g_w32(ctx, field + ACTIVEFIELD_6C, 1);
        ctx->gpr[3] = g_u32(ctx, self + H110G5_REQ_TIMER);
        g_w32(ctx, self + H110G5_REQ_TIMER, ctx->gpr[3] + 1);
        const s32 threshold = g_s32(ctx, self + H110G5_REQ_THRESHOLD);
        const s32 now = g_s32(ctx, self + H110G5_REQ_TIMER);
        if (threshold >= now) return;
        const s32 third = port_div(now, 3);
        ctx->gpr[3] = (u32)third;
        g_w32(ctx, self + H110G5_REQ_THRESHOLD, (u32)(now + third + 5));
        if (g_s32(ctx, self + H110G5_REQ_TIMER) <= H110G5_REQ_ROLL_END_FRAME) {
            h110_g5_roll(ctx, self, sp, 8, 0x10);
            ctx->gpr[28] = g_u32(ctx, self + H110G5_REQ_DICE);
            field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self);
            g_w32(ctx, field + H110G5_ACT_DICE_SHOWN, ctx->gpr[28]);
            return;
        }
        u32 rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
        if (g_u32(ctx, rec + H110G5_ACT_STARTED) != 0) {
            rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
            ctx->gpr[28] = g_u32(ctx, rec + ACTREC_TARGET);
            field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self);
            g_w32(ctx, field + H110G5_ACT_DICE_SHOWN, ctx->gpr[28]);
            if (g_s32(ctx, self + H110G5_REQ_TIMER) <= H110G5_REQ_SHOW_END_FRAME) return;
        }
        h110_g5_start_action(ctx, self);
        return;
    }

    /* first call: roll the dice, wait until every player is ready */
    /* timer == 0: first call, roll the dice and wait for the battle to be ready */
    h110_g5_roll(ctx, self, sp, 0x10, 8);
    ctx->gpr[30] = g_u32(ctx, self + H110G5_REQ_DICE);
    u32 field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self);
    g_w32(ctx, field + H110G5_ACT_DICE_SHOWN, ctx->gpr[30]);
    ctx->gpr[30] = 0;
    field = guest_call(ctx, PSO3_ActionList_GetActiveField194_801E5E20, self);
    g_w32(ctx, field + ACTIVEFIELD_6C, 0);
    u32 advance = 0;                                            /* r27 */
    ctx->gpr[27] = 0;
    u32 active = guest_call(ctx, PSO3_ActionList_FindActive, self);
    bool step = false;
    if (guest_call(ctx, PSO3_Battle_AllPlayersReady_801EEE30, active) != 0) {
        active = guest_call(ctx, PSO3_ActionList_FindActive, self);
        if (guest_call(ctx, PSO3_Battle_AnyFigureAnimating, active) == 0) step = true;
    }
    if (!step) {
        const u32 rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
        if (g_u32(ctx, rec + H110G5_ACT_STARTED) != 0) step = true;
    }
    if (step) {
        const u32 steps = g_u32(ctx, self + H110G5_REQ_STEPS);
        advance = 1; ctx->gpr[27] = 1;
        ctx->gpr[3] = steps;
        g_w32(ctx, self + H110G5_REQ_STEPS, steps + 1);
    }
    bool play = false;
    u32 rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
    if ((s32)g_u32(ctx, rec + H110G5_ACT_STEP_LIMIT) > 0) {
        rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
        const u32 limit = g_u32(ctx, rec + H110G5_ACT_STEP_LIMIT);
        ctx->gpr[3] = limit;
        if ((s32)limit < (s32)g_u32(ctx, self + H110G5_REQ_STEPS)) play = true;
    }
    if (!play) {
        /* vtable slot 0x48 of *(self+8): (self, mode, 0, 0) */
        u32 method = g_u32(ctx, g_u32(ctx, self + REQ_VTABLE) + VT_PAD_TEST);
        ctx->gpr[12] = method; ctx->ctr = method;
        u32 res = guest_call(ctx, method, self, 4, 0, 0);
        if (res == 0) {
            method = g_u32(ctx, g_u32(ctx, self + REQ_VTABLE) + VT_PAD_TEST);
            ctx->gpr[12] = method; ctx->ctr = method;
            res = guest_call(ctx, method, self, 2, 0, 0);
            if (res == 0) return;
        }
        if (advance == 0) return;
        active = guest_call(ctx, PSO3_ActionList_FindActive, self);
        if (guest_call(ctx, PSO3_Battle_GetPlayerSub8CIfCardBattle_Thunk, active) != 0) return;
        active = guest_call(ctx, PSO3_ActionList_FindActive, self);
        if (guest_call(ctx, PSO3_Battle_IsPlayerParticipating_801EB3B0, active) != 0) return;
    }
    /* play the prompt sound, advance the timer, and start the action once */
    const u32 t = g_u32(ctx, self + H110G5_REQ_TIMER);
    ctx->gpr[5] = t;
    g_w32(ctx, self + H110G5_REQ_TIMER, t + 1);
    guest_call(ctx, PSO3_SE_Play_80130608, H110G5_SE_PROMPT /* lis 5; addi 0x143e */, 0, 0, 0);   /* PSO3_SE_Play (sound) */
    rec = guest_call(ctx, PSO3_ActionList_GetActiveRecord_801E5F24, self);
    if (g_u32(ctx, rec + H110G5_ACT_STARTED) != 0) return;
    h110_g5_start_action(ctx, self);
}
void port_CardReq_Req8046dc68_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[5];
    for (int i = 0; i < 5; i++) old[i] = ctx->gpr[27 + i];
    double oldf[3], oldp[3];
    for (int i = 0; i < 3; i++) { oldf[i] = ctx->fpr[29 + i]; oldp[i] = ctx->ps1[29 + i]; }
    const u32 sp = port_frame_enter(ctx, 0x60);
    ctx->gpr[31] = self;
    h110_g5_req_body(ctx, self, sp);
    for (int i = 0; i < 5; i++) ctx->gpr[27 + i] = old[i];
    for (int i = 0; i < 3; i++) { ctx->fpr[29 + i] = oldf[i]; ctx->ps1[29 + i] = oldp[i]; }
    port_frame_leave(ctx, 0x60);
}

enum {
    MARKSET_MODE_MARK = 3,         /* with a non-zero mark only this mode does anything */
    MARKSET_DIR_FORWARD = 1,       /* scan direction: rows after the card's own record row (else from the far end) */
    MARKSET_REC_REACH = 0x45,      /* s8: reach of the card record (rows skipped around the card) */
    MARKSET_EFFECT_NO_REACH = 0x33, /* assist effect code that sets the reach to 0 */
    MARKSET_STK_ALL = 0x18,        /* three 3-byte positions (x, y, 0) used for Card_ValidateSet ... */
    MARKSET_STK_FWD = 0x14,
    MARKSET_STK_LAST = 0x10,
    MARKSET_STK_BACK = 0xC,
    MARKSET_STK_ROW1 = 8
};
/** 801F3450 PSO3_Board_MarkValidSetSquares (235 instructions). Scans the board for squares where a card can be set
 *  (Card_ValidateSet == 0) and ORs the mark bits r7 into each such square's byte. Returns how many squares were
 *  marked. Does nothing (returns 0) when the mark is nonzero and the mode r3 is not 3. With a controller (r8 != 0) all
 *  squares are tested; without one the walkable squares are scanned in the direction given by r5 (1 = from the row
 *  after the card's own record row on, then the last-but-one row; else downward from the far end, then row 1). */
void port_Board_MarkValidSetSquares(CPUState* ctx) {
    const u32 mode = ctx->gpr[3], cardRef = ctx->gpr[4], dirFlag = ctx->gpr[5], board = ctx->gpr[6];
    const u32 mark = ctx->gpr[7], ctrl = ctx->gpr[8];
    u32 saved[11];
    for (u32 r = 21; r <= 31; r++) saved[r - 21] = ctx->gpr[r];
    const u32 sp = port_frame_enter(ctx, 0x50);
    u32 count = 0;                                          /* r31 */

    if (mark == 0 || mode == MARKSET_MODE_MARK) {
        if (ctrl != 0) {
            /* controller given: test every square of the board */
            const u32 owner = guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, cardRef);
            for (s32 y = 0; y < g_s16(ctx, board + BOARD_HEIGHT); y++) {
                for (s32 x = 0; x < g_s16(ctx, board + BOARD_WIDTH); x++) {
                    g_w8(ctx, sp + MARKSET_STK_ALL, x);
                    g_w8(ctx, sp + MARKSET_STK_ALL + 1, y);
                    g_w8(ctx, sp + MARKSET_STK_ALL + 2, 0);
                    if (guest_call(ctx, PSO3_Card_ValidateSet, ctrl, owner, cardRef, sp + MARKSET_STK_ALL, (u32)-1) == 0) {
                        count++;
                        const u32 at = board + (u32)y * BOARD_ROW_SIZE + BOARD_CELLS + (u32)x;
                        g_w8(ctx, at, g_u8(ctx, at) | mark);
                    }
                }
            }
        } else {
            /* no controller: scan the walkable squares around the card, skipping its reach */
            const u32 cardId = guest_call(ctx, PSO3_CardRef_ToCardId_801E9C00, cardRef);
            const u32 rec = guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, cardId, (u32)-1);
            const u32 owner = guest_call(ctx, PSO3_CardHandle_GetSlotOwner_801E9B7C, cardRef);
            s32 reach = rec != 0 ? g_s8(ctx, rec + MARKSET_REC_REACH) : 1;              /* r22 */
            const s32 effects = (s32)guest_call(ctx, PSO3_AssistList_GetCountGlobal_8022BAE8, owner);
            for (s32 i = 0; i < effects; i++)
                if (guest_call(ctx, PSO3_AssistList_GetEffectCodeAtGlobal_8022BAC0, (u32)i) == MARKSET_EFFECT_NO_REACH) reach = 0;

            /* direction 1: rows after the card's row, then the last-but-one row */
            if (dirFlag == MARKSET_DIR_FORWARD) {
                for (s32 y = reach + 1; y < g_s16(ctx, board + BOARD_HEIGHT) - 1; y++) {
                    for (s32 x = 0; x < g_s16(ctx, board + BOARD_WIDTH); x++) {
                        if (guest_call(ctx, PSO3_Board_IsSquareWalkable, (u32)x, (u32)y, board, 0) == 0) continue;   /* IsSquareWalkable */
                        g_w8(ctx, sp + MARKSET_STK_FWD, x);
                        g_w8(ctx, sp + MARKSET_STK_FWD + 1, y);
                        g_w8(ctx, sp + MARKSET_STK_FWD + 2, 0);
                        const u32 bc = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
                        if (guest_call(ctx, PSO3_Card_ValidateSet, bc, owner, cardRef, sp + MARKSET_STK_FWD, (u32)-1) == 0) {
                            count++;
                            const u32 at = board + (u32)y * BOARD_ROW_SIZE + BOARD_CELLS + (u32)x;
                            g_w8(ctx, at, g_u8(ctx, at) | mark);
                        }
                    }
                }
                for (s32 x = 0; x < g_s16(ctx, board + BOARD_WIDTH); x++) {
                    if (guest_call(ctx, PSO3_Board_IsSquareWalkable, (u32)x, (u32)(g_s16(ctx, board + BOARD_HEIGHT) - 2), board, 0) == 0) continue;
                    g_w8(ctx, sp + MARKSET_STK_LAST, x);
                    g_w8(ctx, sp + MARKSET_STK_LAST + 2, 0);
                    const s32 row = g_s16(ctx, board + BOARD_HEIGHT) - 2;
                    g_w8(ctx, sp + MARKSET_STK_LAST + 1, row);
                    const u32 bc = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
                    if (guest_call(ctx, PSO3_Card_ValidateSet, bc, owner, cardRef, sp + MARKSET_STK_LAST, (u32)-1) == 0) {
                        count++;
                        const u32 at = board + ((u32)g_s16(ctx, board + BOARD_HEIGHT) << 4) + (u32)x - 0x18u;
                        g_w8(ctx, at, g_u8(ctx, at) | mark);
                    }
                }
            } else {
                /* other direction: downward from the far end, then row 1 */
                s32 y = g_s16(ctx, board + BOARD_HEIGHT) - 2 - reach;
                for (; y > 0; y--) {
                    for (s32 x = 0; x < g_s16(ctx, board + BOARD_WIDTH); x++) {
                        if (guest_call(ctx, PSO3_Board_IsSquareWalkable, (u32)x, (u32)y, board, 0) == 0) continue;
                        g_w8(ctx, sp + MARKSET_STK_BACK, x);
                        g_w8(ctx, sp + MARKSET_STK_BACK + 1, y);
                        g_w8(ctx, sp + MARKSET_STK_BACK + 2, 0);
                        const u32 bc = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
                        if (guest_call(ctx, PSO3_Card_ValidateSet, bc, owner, cardRef, sp + MARKSET_STK_BACK, (u32)-1) == 0) {
                            count++;
                            const u32 at = board + (u32)y * BOARD_ROW_SIZE + BOARD_CELLS + (u32)x;
                            g_w8(ctx, at, g_u8(ctx, at) | mark);
                        }
                    }
                }
                for (s32 x = 0; x < g_s16(ctx, board + BOARD_WIDTH); x++) {
                    if (guest_call(ctx, PSO3_Board_IsSquareWalkable, (u32)x, 1, board, 0) == 0) continue;
                    g_w8(ctx, sp + MARKSET_STK_ROW1, x);
                    g_w8(ctx, sp + MARKSET_STK_ROW1 + 1, 1);
                    g_w8(ctx, sp + MARKSET_STK_ROW1 + 2, 0);
                    const u32 bc = guest_call(ctx, PSO3_GetBattleController4414_8022B82C);
                    if (guest_call(ctx, PSO3_Card_ValidateSet, bc, owner, cardRef, sp + MARKSET_STK_ROW1, (u32)-1) == 0) {
                        count++;
                        const u32 at = board + (u32)x + 0x18u;
                        g_w8(ctx, at, g_u8(ctx, at) | mark);
                    }
                }
            }
        }
    }
    ctx->gpr[3] = count;
    for (u32 r = 21; r <= 31; r++) ctx->gpr[r] = saved[r - 21];
    port_frame_leave(ctx, 0x50);
}

/** 80218F58 PSO3_Object_CallVf12_Thunk (15 instructions). Calls PSO3_TObject_CallVf12(obj, -1) and returns
 * whether its result equals the second argument (r4). */
void port_Object_CallVf12_Thunk(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], expect = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = expect;
    /* call the object's virtual method 12 with -1; the result is compared with the expected value in r4 */
    const u32 res = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, obj, 0xFFFFFFFFu);
    ctx->gpr[3] = (res == expect) ? 1 : 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum {
    CLRVAL_RECORDS = 5,           /* records in the table */
    CLRVAL_RECORD_SIZE = 0x50,    /* bytes between two records */
    CLRVAL_WORDS = 20,            /* words checked in each record */
    CLRVAL_WORDS_OFFSET = 0x6330  /* offset of the word array inside a record */
};
/** 80219694 PSO3_Table_ClearValueAll (19 instructions). In each of the 5 records (stride 0x50) of the table at
 *  r3, the 20 words at +0x6330 that equal r4 are set to 0. Leaf; no return value (r3 unchanged). */
void port_Table_ClearValueAll(CPUState* ctx) {
    const u32 table = ctx->gpr[3], value = ctx->gpr[4];
    u32 rec = table;
    for (int i = 0; i < CLRVAL_RECORDS; i++, rec += CLRVAL_RECORD_SIZE) {
        /* clear every word that holds the value */
        for (u32 j = 0; j < CLRVAL_WORDS; j++) {
            const u32 a = rec + CLRVAL_WORDS_OFFSET + j * 4;
            if (g_u32(ctx, a) == value) g_w32(ctx, a, 0);
        }
    }
}

enum {
    SPRFX_POOL_ENTRIES = 0x120,    /* sprite view: array of entries */
    SPRFX_POOL_LIST = 0x124,       /* sprite view: pointer list of the live entries */
    SPRFX_POOL_COUNT = 0x128,      /* sprite view: number of entries in use */
    SPRFX_MAX_ENTRIES = 0x80,
    SPRFX_ENTRY_SIZE = 0x2C,
    SPRFX_ENTRY_VEC = 8,           /* entry: vec3 */
    SPRFX_ENTRY_CLEARED = 0x18,    /* entry: word cleared when the entry is created */
    SPRFX_ENTRY_KIND = 0x20,       /* entry: kind word, set to SPRFX_KIND_VALUE */
    SPRFX_KIND_VALUE = 0x15,
    SPRFX_STK_VEC = 8,             /* stack vec3 (c, c, f1) built for the entry */
    SPRFX_R2_ZERO = 0x4210         /* r2-0x4210: f32 0.0 */
};
/** 80226A54 PSO3_Vec3_Copy_ThunkS (61 instructions). Registers a pending effect entry: if the feature flag
 * (SD -0x3214 bit 0) is on, the argument is non-null and the entry pool (SD -0x4488, count at +0x128 < 0x80, entries of
 * 0x2C bytes at [+0x120], pointer list at [+0x124]) has room, copies the vector (c, c, f1) (c = float constant) into the next entry's +8,
 * stores the owner (r3) in the entry, sets entry+0x20 = 0x15, entry+0x18 = 0, bumps the count and appends the entry
 * pointer to the list. Returns 1 if added, else 0. */
void port_Vec3_Copy_ThunkS(CPUState* ctx) {
    const u32 owner = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = owner;
    do {
        if ((g_u32(ctx, G_NJ_DRAW_MODE) & 1) == 0) { ctx->gpr[3] = 0; break; }
        if (owner == 0) { ctx->gpr[3] = 0; break; }
        const u32 pool = g_u32(ctx, G_GAME_SPRITE_VIEW);
        if (pool == 0) { ctx->gpr[3] = 0; break; }
        /* the pool must have room for one more entry */
        const u32 index = ctx->gpr[30] = g_u32(ctx, pool + SPRFX_POOL_COUNT);
        if ((s32)index >= SPRFX_MAX_ENTRIES) { ctx->gpr[3] = 0; break; }
        /* build the vector (c, c, f1) on the stack and copy it into the new entry */
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - SPRFX_R2_ZERO));
        const u32 off = ctx->gpr[31] = index * SPRFX_ENTRY_SIZE;
        write_f32(ctx, sp + SPRFX_STK_VEC + 8, ctx->fpr[1]);
        write_f32(ctx, sp + SPRFX_STK_VEC, ctx->fpr[0]);
        write_f32(ctx, sp + SPRFX_STK_VEC + 4, ctx->fpr[0]);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, g_u32(ctx, pool + SPRFX_POOL_ENTRIES) + (off + SPRFX_ENTRY_VEC), sp + SPRFX_STK_VEC);   /* PSO3_Vec3_Copy(dst, src) */
        /* fill the entry: owner, kind, then count it and append it to the list */
        g_w32(ctx, g_u32(ctx, g_u32(ctx, G_GAME_SPRITE_VIEW) + SPRFX_POOL_ENTRIES) + off, owner);
        g_w32(ctx, g_u32(ctx, g_u32(ctx, G_GAME_SPRITE_VIEW) + SPRFX_POOL_ENTRIES) + off + SPRFX_ENTRY_KIND, SPRFX_KIND_VALUE);
        g_w32(ctx, g_u32(ctx, g_u32(ctx, G_GAME_SPRITE_VIEW) + SPRFX_POOL_ENTRIES) + off + SPRFX_ENTRY_CLEARED, 0);
        {
            const u32 p = g_u32(ctx, G_GAME_SPRITE_VIEW);
            g_w32(ctx, p + SPRFX_POOL_COUNT, g_u32(ctx, p + SPRFX_POOL_COUNT) + 1);
        }
        {
            const u32 p = g_u32(ctx, G_GAME_SPRITE_VIEW);
            const u32 entries = g_u32(ctx, p + SPRFX_POOL_ENTRIES), list = g_u32(ctx, p + SPRFX_POOL_LIST);
            g_w32(ctx, list + index * 4, entries + off);
        }
        ctx->gpr[3] = 1;
    } while (0);
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

enum {
    SWAPREC_HALF_B = 2,     /* second 16-bit field */
    SWAPREC_WORD = 4,       /* 32-bit field */
    SWAPREC_STUB = 8,       /* field handled by an empty stub */
    SWAPREC_HALF_C = 0xC    /* last 16-bit field */
};
/** 8022F194 PSO3_ByteSwap16And32_Alt9 (19 instructions). Byte-swaps a record in place: 16-bit at +0, 16-bit at +2,
 * 32-bit at +4, (+8 is a no-op stub) and 16-bit at +0xC. */
void port_ByteSwap16And32_Alt9(CPUState* ctx) {
    const u32 rec = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = rec;
    /* swap every field in place, in order */
    guest_call(ctx, PSO3_ByteSwap16InPlace, rec);
    guest_call(ctx, PSO3_ByteSwap16InPlace, rec + SWAPREC_HALF_B);
    guest_call(ctx, PSO3_ByteSwap32InPlace, rec + SWAPREC_WORD);
    guest_call(ctx, PSO3_Stub_Nop_Z, rec + SWAPREC_STUB);
    guest_call(ctx, PSO3_ByteSwap16InPlace, rec + SWAPREC_HALF_C);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

#define TESTFIELDC_CALLEE 0x80390510u   /* returns a float in f1 */
enum { TESTFIELDC_LIMIT = 0xC };        /* f32 field the result is compared with */
/** 802343C0 PSO3_Object_TestFieldC (17 instructions). Calls 0x80390510(obj = r5, r4, 0) (returns a float in f1) and
 *  returns 1 when that float is less than the float at obj+0xC, else 0. */
void port_Object_TestFieldC(CPUState* ctx) {
    const u32 arg4 = ctx->gpr[4], obj = ctx->gpr[5];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = obj;
    guest_call(ctx, TESTFIELDC_CALLEE, obj, arg4, 0);
    /* result (f1) < limit field -> 1 */
    const double f0 = g_f32(ctx, obj + TESTFIELDC_LIMIT);
    set_fpr(ctx, 0, f0);
    ctx->gpr[3] = (ctx->fpr[1] < f0) ? 1u : 0u;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** Writes the magic double 0x43300000_(v ^ 0x80000000) at `at` and returns the single-precision value of
 *  (that double - bias), i.e. (float)v, like the original's lfd / fsubs pairs. */

#define GLOBBYTE_SD_OFFSET (-0x6CCC)   /* small-data word whose low byte is stored */
/** 8023D9C8 PSO3_GetGlobalByte6CCC (14 instructions). Constructor-style: runs Object_Set5FromGlobal on r3, then stores
 *  the low byte of the global word at r13-0x6ccc into byte 0 of the object and returns the object. */
void port_GetGlobalByte6CCC(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_Set5FromGlobal, self);
    /* store the low byte of the global in byte 0 */
    const u32 word = g_u32(ctx, SMALL_DATA(GLOBBYTE_SD_OFFSET));
    ctx->gpr[0] = word;
    g_w8(ctx, self, word);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum {
    BTLEVT_PKT_TYPE = 4,          /* u8: packet type */
    BTLEVT_TYPE_EVENT = 6,        /* counted event packets */
    BTLEVT_COUNTER = 0x1F5C,      /* s32: event packets sent so far */
    BTLEVT_COUNTER_COPY = 0x1F60, /* copy of the counter kept next to it */
    BTLEVT_MAX_EVENTS = 0x100     /* later event packets are dropped */
};
/** 8023E6B0 PSO3_Battle_SendEventPacket (25 instructions). Sends the battle packet r4 through the packet trace hook and
 *  Net_SendPacket. A type-6 event packet (byte +4) first bumps the event counter at self+0x1f5c (copied to +0x1f60) and is
 *  dropped without sending once the counter exceeds 0x100. */
void port_Battle_SendEventPacket(CPUState* ctx) {
    const u32 self = ctx->gpr[3], packet = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = packet;
    int send = 1;
    if (g_u8(ctx, packet + BTLEVT_PKT_TYPE) == BTLEVT_TYPE_EVENT) {
        const u32 old = g_u32(ctx, self + BTLEVT_COUNTER);
        ctx->gpr[4] = old;
        g_w32(ctx, self + BTLEVT_COUNTER, old + 1);
        g_w32(ctx, self + BTLEVT_COUNTER_COPY, g_u32(ctx, self + BTLEVT_COUNTER));
        ctx->gpr[0] = g_u32(ctx, self + BTLEVT_COUNTER);
        if ((s32)g_u32(ctx, self + BTLEVT_COUNTER) > BTLEVT_MAX_EVENTS) send = 0;
    }
    /* trace hook (a no-op) and the real network send */
    if (send) {
        guest_call(ctx, PSO3_Battle_PacketTraceHook, packet);               /* PSO3_Battle_PacketTraceHook (a bare blr) */
        guest_call(ctx, PSO3_Net_SendPacket, packet);               /* PSO3_Net_SendPacket: host-side network send */
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

#define RANDBELOW_I2F_BIAS G_RANDBELOW_I2F_BIAS   /* f64 2^52 + 2^31 */
enum {
    RANDBELOW_STK_MAGIC = 8,    /* magic double of n */
    RANDBELOW_STK_TRUNC = 0x10  /* fctiwz result (the integer is its low word) */
};
/** 80240B18 PSO3_RandBelow (23 instructions). Draws a float in [0,1) from the generator at r3 + 0xCE0 and
 *  returns trunc(n * that), n = r4 (a random number in 0..n-1). */
void port_RandBelow(CPUState* ctx) {
    const u32 self = ctx->gpr[3], n = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = n;
    /* f1 = random float in [0,1) */
    guest_call(ctx, PSO3_RandFloat01_LFG_Thunk, self);                                          /* RandFloat01_LFG_Thunk -> f1 */
    /* convert n to a float, multiply, truncate to an integer */
    h110_g2_magic_signed(ctx, sp + RANDBELOW_STK_MAGIC, (s32)n);
    const double bias = read_f64(ctx, RANDBELOW_I2F_BIAS /* lis -0x7fbe; addi -0x5728 */);
    set_fpr(ctx, 2, bias);
    const float f0 = (float)(read_f64(ctx, sp + RANDBELOW_STK_MAGIC) - bias);
    const float prod = (float)(f0 * ctx->fpr[1]);
    set_fpr(ctx, 0, prod);
    ctx->gpr[3] = h110_g2_fctiwz_store(ctx, prod, sp + RANDBELOW_STK_TRUNC);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum { RANDTHUNK_GENERATOR = 0xCE0 };   /* the generator object inside the owner */
/** 80240B74 PSO3_RandFloat01_LFG_Thunk (9 instructions). Calls PSO3_RandFloat01_LFG on the generator at r3 + 0xce0. */
void port_RandFloat01_LFG_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = self + RANDTHUNK_GENERATOR;
    guest_call(ctx, PSO3_RandFloat01_LFG, self + RANDTHUNK_GENERATOR);
    port_frame_leave(ctx, 0x10);
}

/** Kazari card drawing helper: draws the model at +0xb0 with the motion at +0xb8 when there is one (frame = the
 *  animation counter +0xc0 modulo the motion length), else as a plain object. */

enum {
    VECPAIR_A = 0xCC,    /* first vec3 of the object */
    VECPAIR_B = 0xD8     /* second vec3 of the object */
};
/** 80252A14 PSO3_Vec3_Copy_ThunkV (17 instructions). Copies the vectors at self + VECPAIR_A and self + VECPAIR_B into the
 *  buffers r4 and r5 (r3 = self). Returns r5. */
void port_Vec3_Copy_ThunkV(CPUState* ctx) {
    const u32 self = ctx->gpr[3], dst1 = ctx->gpr[4], dst2 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = dst2;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, dst1, self + VECPAIR_A);                             /* Vec3_Copy */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, dst2, self + VECPAIR_B);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum {
    RBS_FRAME_ANGLE = 0xEC,          /* battle frame object: rotation angle (explicit object) */
    RBS_FRAME_ANGLE_GLOBAL = 0xE8,   /* same field read through the global frame object */
    RBS_BOARD_RECORDS = 4,           /* board data: pointer to the record array */
    RBS_RECORD_SIZE = 0x3C,
    RBS_REC_BOX_W = 8,               /* record: f32 width of the box the board is fitted into */
    RBS_REC_BOX_H = 0xC,             /* record: f32 height */
    RBS_ALPHA = 0xC,                 /* board data: f32 alpha */
    RBS_COLOR_1 = 0x14,              /* board data: four colour floats (0..1), packed high byte first */
    RBS_COLOR_2 = 0x18,
    RBS_COLOR_3 = 0x1C,
    RBS_COLOR_4 = 0x20,
    RBS_PLAYER_BOARD_W = 0x5F94,     /* battle player: s16 board width in squares */
    RBS_PLAYER_BOARD_H = 0x5F96,     /* s16 board height */
    RBS_PLAYER_CELLS = 0x5F98,       /* cell bytes, 0x10 per row (bit 0 = a sprite is drawn) */
    CARDSLOT_FLAGS = 0x24,           /* slot record: bit 1 = hidden */
    RBS_GLYPH_GROUP = 0xC,           /* card glyph group of the board sprites */
    RBS_GLYPH_BOARD_BG = 0x4C,       /* board background glyph */
    RBS_GLYPH_CELL = 0x4D,           /* one interior cell */
    RBS_GLYPH_MARKER_BASE = 0x40,    /* slot markers: 0x40 + 2 * row */
    RBS_MARKER_ROWS = 4,
    RBS_MARKER_SLOTS = 0x10,
    RBS_BLINK_PERIOD = 0x1E,         /* frames; the marker is hidden for the first 16 of them */
    RBS_BLINK_HIDDEN_UNTIL = 0xF,
    RBS_STK_ARG9 = 8,                /* outgoing stack arguments of DrawCardSprite */
    RBS_STK_ARG10 = 0xC,
    RBS_STK_ARG11 = 0x10,
    RBS_STK_GLYPH_H = 0x18,          /* glyph size (h, w) from CardGlyph_GetSize */
    RBS_STK_GLYPH_W = 0x1C,
    RBS_STK_POS = 0x20,              /* sprite position: x, y (+4), alpha (+8) */
    RBS_STK_STATE = 0x2C,            /* card draw state (Vec4i_Zero / CardDraw_EndState) */
    RBS_STK_DBL_A = 0x40,            /* four 8-byte scratch doubles (magic doubles / fctiwz results) */
    RBS_STK_DBL_B = 0x48,
    RBS_STK_DBL_C = 0x50,
    RBS_STK_DBL_D = 0x58,
    RBS_R2_255 = 0x3E78,             /* r2 constants (f32): 255.0 colour scale */
    RBS_R2_ZERO = 0x3E74,            /* 0.0 */
    RBS_R2_14_0 = 0x3E68,            /* 14.0 */
    RBS_R2_6_0 = 0x3E6C,             /* 6.0 */
    RBS_R2_4_0 = 0x3E60,             /* 4.0 */
    RBS_R2_5_0 = 0x3E70,             /* 5.0 */
    RBS_R2_3_0 = 0x3E64,             /* 3.0 */
    RBS_R2_HALF = 0x3E5C,            /* 0.5 */
    RBS_R2_ONE = 0x3E54,             /* 1.0 */
    RBS_R2_NEG_ONE = 0x3E58          /* -1.0 */
};
#define RBS_I2F_BIAS_SIGNED G_INT_TO_DOUBLE_BIAS   /* f64 2^52 + 2^31 */
/** 8026242C PSO3_BattleBoard_RenderSprites (350 instructions). Draws the card-board sprites of one board record:
 *  r3 = board data (record array at +4, stride 0x3C; colour floats at +0x14..0x20, alpha at +0xC), r4 = record
 *  index, r5 = battle frame object (0 = use the global at r13-0x4310). Draws the board background glyph (0xC/0x4C),
 *  then one sprite (0xC/0x4D) per set bit-0 cell of the cell table of the battle player (w-2 x h-2 interior
 *  cells), then the card-slot markers (0xC/0x40+2*row) of the 4x16 slots; all inside Nj_PushMatrix/PopMatrix.
 *  Host-side effects: GX draw calls. Returns EndState's result (or the entry r3 when there is no frame object). */
void port_BattleBoard_RenderSprites(CPUState* ctx) {
    const u32 self = ctx->gpr[3], idx = ctx->gpr[4];
    u32 frameObj = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0xD0);
    u32 angle;
    if (frameObj != 0) {
        angle = g_u32(ctx, frameObj + RBS_FRAME_ANGLE);
    } else {
        frameObj = g_u32(ctx, SDA_RBS_FRAME_OBJ);
        angle = frameObj ? g_u32(ctx, frameObj + RBS_FRAME_ANGLE_GLOBAL) : 0;
    }
    if (frameObj == 0) { port_frame_leave(ctx, 0xD0); return; }

    /* find the battle player of the frame object */
    const u32 item = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, frameObj);                     /* TCFrameItem_Get_20 */
    const u32 battle = guest_call(ctx, PSO3_TObject_CallVf12_801DD254, item, 0xFFFFFFFFu);          /* TObject_CallVf12(item, -1) */

    /* colour word from the four floats at self + RBS_COLOR_1..0x20, scaled by the constant at r2 - RBS_R2_255 */
    const float k = h110_g2_r2f(ctx, RBS_R2_255);
    const float c1 = (float)(k * g_f32(ctx, self + RBS_COLOR_1));
    const float c2 = (float)(k * g_f32(ctx, self + RBS_COLOR_2));
    const float c3 = (float)(k * g_f32(ctx, self + RBS_COLOR_3));
    const float c4 = (float)(k * g_f32(ctx, self + RBS_COLOR_4));
    const u32 rec = g_u32(ctx, self + RBS_BOARD_RECORDS) + idx * RBS_RECORD_SIZE;
    const float f31 = g_f32(ctx, rec + RBS_REC_BOX_W), f30 = g_f32(ctx, rec + RBS_REC_BOX_H);
    const u32 v1 = h110_g2_fctiwz_store(ctx, c1, sp + RBS_STK_DBL_C);
    const u32 v2 = h110_g2_fctiwz_store(ctx, c2, sp + RBS_STK_DBL_D);
    const u32 v3 = h110_g2_fctiwz_store(ctx, c3, sp + RBS_STK_DBL_B);
    const u32 v4 = h110_g2_fctiwz_store(ctx, c4, sp + RBS_STK_DBL_A);
    const float zero = h110_g2_r2f(ctx, RBS_R2_ZERO);
    write_f32(ctx, sp + RBS_STK_POS, zero);
    write_f32(ctx, sp + RBS_STK_POS + 4, zero);
    write_f32(ctx, sp + RBS_STK_POS + 8, g_f32(ctx, self + RBS_ALPHA));
    const u32 color = (v1 << 24) | (v2 << 16) | (v3 << 8) | v4;
    guest_call(ctx, PSO3_Vec4i_Zero_802212EC, sp + RBS_STK_STATE);                                     /* Vec4i_Zero */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                                                /* Nj_PushMatrix */

    /* background glyph, then one sprite per set cell, then the card-slot markers */
    if (battle != 0) {
        const double bias = read_f64(ctx, RBS_I2F_BIAS_SIGNED /* lis -0x7fbe; addi -0x4ca8 */);
        const float cA = h110_g2_r2f(ctx, RBS_R2_14_0), cB = h110_g2_r2f(ctx, RBS_R2_6_0);
        const float cC = h110_g2_r2f(ctx, RBS_R2_4_0), cD = h110_g2_r2f(ctx, RBS_R2_5_0), cE = h110_g2_r2f(ctx, RBS_R2_3_0);

        /* background glyph: scale so the (w-2)x(h-2) cell area fits the record's size */
        s32 w2 = g_s16(ctx, battle + RBS_PLAYER_BOARD_W) - 2;
        s32 h2 = g_s16(ctx, battle + RBS_PLAYER_BOARD_H) - 2;
        g_w32(ctx, sp + RBS_STK_DBL_D, I2F_MAGIC_HI);
        g_w32(ctx, sp + RBS_STK_DBL_C, I2F_MAGIC_HI);
        g_w32(ctx, sp + RBS_STK_DBL_D + 4, (u32)w2 ^ I2F_SIGN_FLIP);
        g_w32(ctx, sp + RBS_STK_DBL_C + 4, (u32)h2 ^ I2F_SIGN_FLIP);
        const float fw = (float)(read_f64(ctx, sp + RBS_STK_DBL_D) - bias);
        const float fh = (float)(read_f64(ctx, sp + RBS_STK_DBL_C) - bias);
        const float f2 = (float)h110_g2_fmadds(ctx, cA, fw, cB);
        const float f0b = (float)h110_g2_fmadds(ctx, cA, fh, cC);
        const float f28 = (float)(cD + f2);
        const float f27 = (float)(cE + f0b);
        const float q0 = (float)(f31 / f28), q1 = (float)(f30 / f27);
        const float f29 = (q0 < q1) ? q0 : q1;
        guest_call(ctx, PSO3_CardGlyph_GetSize_802246C4, RBS_GLYPH_GROUP, RBS_GLYPH_BOARD_BG, sp + RBS_STK_GLYPH_W, sp + RBS_STK_GLYPH_H);           /* CardGlyph_GetSize */
        const float half = h110_g2_r2f(ctx, RBS_R2_HALF);
        set_fpr(ctx, 0, half);
        set_fpr(ctx, 3, zero);
        set_fpr(ctx, 1, (float)(half * f31));
        set_fpr(ctx, 2, (float)(half * f30));
        guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);                                         /* Nj_TranslateM */
        const float s1 = h110_g2_r2f(ctx, RBS_R2_ONE);
        set_fpr(ctx, 2, s1);
        set_fpr(ctx, 1, h110_g2_r2f(ctx, RBS_R2_NEG_ONE));
        set_fpr(ctx, 3, s1);
        guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);                                         /* Nj_Scale */
        guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, angle);                                  /* Nj_RotateZ */
        {
            const float a = -(float)(f28 * f29), b = -(float)(f27 * f29);
            set_fpr(ctx, 2, half);
            set_fpr(ctx, 3, zero);
            set_fpr(ctx, 1, (float)(half * a));
            set_fpr(ctx, 2, (float)(half * b));
            guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);
        }
        set_fpr(ctx, 1, f29);
        set_fpr(ctx, 3, s1);
        set_fpr(ctx, 2, f29);
        guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);

        /* the glyph sprite itself */
        w2 = g_s16(ctx, battle + RBS_PLAYER_BOARD_W) - 2;
        h2 = g_s16(ctx, battle + RBS_PLAYER_BOARD_H) - 2;
        g_w32(ctx, sp + RBS_STK_DBL_B, I2F_MAGIC_HI);
        g_w32(ctx, sp + RBS_STK_DBL_B + 4, (u32)w2 ^ I2F_SIGN_FLIP);
        g_w32(ctx, sp + RBS_STK_DBL_A + 4, (u32)h2 ^ I2F_SIGN_FLIP);
        g_w32(ctx, sp + RBS_STK_DBL_A, I2F_MAGIC_HI);
        const float gw = (float)(read_f64(ctx, sp + RBS_STK_DBL_B) - bias);
        const float gx = (float)h110_g2_fmadds(ctx, cA, gw, cB);
        const float gh = (float)(read_f64(ctx, sp + RBS_STK_DBL_A) - bias);
        write_f32(ctx, sp + RBS_STK_POS, zero);
        write_f32(ctx, sp + RBS_STK_POS + 4, zero);
        const float gy = (float)h110_g2_fmadds(ctx, cA, gh, cC);
        const float px = (float)(cD + gx);
        const float py = (float)(cE + gy);
        g_w32(ctx, sp + RBS_STK_ARG9, sp + RBS_STK_STATE);
        g_w32(ctx, sp + RBS_STK_ARG10, 1);
        g_w32(ctx, sp + RBS_STK_ARG11, 0);
        set_fpr(ctx, 1, (float)(px / g_f32(ctx, sp + RBS_STK_GLYPH_W)));
        set_fpr(ctx, 2, (float)(py / g_f32(ctx, sp + RBS_STK_GLYPH_H)));
        guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + RBS_STK_POS, color, RBS_GLYPH_GROUP, RBS_GLYPH_BOARD_BG, 1, 1, 0, 0);   /* TCardModTex_DrawCardSprite */

        /* one sprite per interior cell whose bit 0 is set */
        for (s32 col = 1; col < g_s16(ctx, battle + RBS_PLAYER_BOARD_W) - 1; col++) {
            g_w32(ctx, sp + RBS_STK_DBL_D, I2F_MAGIC_HI);
            g_w32(ctx, sp + RBS_STK_DBL_D + 4, (u32)(col - 1) ^ I2F_SIGN_FLIP);
            const float cx = (float)h110_g2_fmadds(ctx, cA, (float)(read_f64(ctx, sp + RBS_STK_DBL_D) - bias), cB);   /* f28 */
            u32 cellOff = 0x10;
            for (s32 row = 1; row < g_s16(ctx, battle + RBS_PLAYER_BOARD_H) - 1; row++, cellOff += 0x10) {
                if ((g_u8(ctx, battle + col + cellOff + RBS_PLAYER_CELLS) & 1) == 0) continue;
                g_w32(ctx, sp + RBS_STK_DBL_D, I2F_MAGIC_HI);
                g_w32(ctx, sp + RBS_STK_DBL_D + 4, (u32)(row - 1) ^ I2F_SIGN_FLIP);
                const float s = h110_g2_r2f(ctx, RBS_R2_ONE);
                const float cy = (float)h110_g2_fmadds(ctx, cA, (float)(read_f64(ctx, sp + RBS_STK_DBL_D) - bias), cC);
                write_f32(ctx, sp + RBS_STK_POS, cx);
                write_f32(ctx, sp + RBS_STK_POS + 4, cy);
                g_w32(ctx, sp + RBS_STK_ARG9, sp + RBS_STK_STATE);
                g_w32(ctx, sp + RBS_STK_ARG10, 1);
                g_w32(ctx, sp + RBS_STK_ARG11, 0);
                set_fpr(ctx, 1, s);
                set_fpr(ctx, 2, s);
                guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + RBS_STK_POS, color, RBS_GLYPH_GROUP, RBS_GLYPH_CELL, 1, 1, 0, 0);
            }
        }

        /* the card-slot markers: 4 rows x 16 slots */
        for (u32 row = 0; (s32)row < RBS_MARKER_ROWS; row++) {
            for (u32 slot = 0; (s32)slot < RBS_MARKER_SLOTS; slot++) {
                const u32 slotRec = guest_call(ctx, PSO3_BattlePlayer_GetCardSlotRec_801EF5EC, battle, slot, row);   /* BattlePlayer_GetCardSlotRec */
                if (slotRec == 0) continue;
                if ((g_u32(ctx, slotRec + CARDSLOT_FLAGS) & 2) != 0) continue;
                if (g_s8(ctx, slotRec + 1) == 0) {
                    const u32 t = guest_call(ctx, PSO3_Object_Get74, battle);               /* Object_Get74 */
                    if (t % RBS_BLINK_PERIOD <= RBS_BLINK_HIDDEN_UNTIL) continue;
                }
                const s32 sx = g_s8(ctx, slotRec + CARDSLOT_X), sy = g_s8(ctx, slotRec + CARDSLOT_Y);
                if (sx < 0 || sy < 0) continue;
                g_w32(ctx, sp + RBS_STK_DBL_D, I2F_MAGIC_HI);
                g_w32(ctx, sp + RBS_STK_DBL_D + 4, (u32)(sx - 1) ^ I2F_SIGN_FLIP);
                g_w32(ctx, sp + RBS_STK_DBL_C + 4, (u32)(sy - 1) ^ I2F_SIGN_FLIP);
                g_w32(ctx, sp + RBS_STK_DBL_C, I2F_MAGIC_HI);
                const float s = h110_g2_r2f(ctx, RBS_R2_ONE);
                const float px2 = (float)h110_g2_fmadds(ctx, cA, (float)(read_f64(ctx, sp + RBS_STK_DBL_D) - bias), cB);
                const float py2 = (float)h110_g2_fmadds(ctx, cA, (float)(read_f64(ctx, sp + RBS_STK_DBL_C) - bias), cC);
                write_f32(ctx, sp + RBS_STK_POS, px2);
                write_f32(ctx, sp + RBS_STK_POS + 4, py2);
                g_w32(ctx, sp + RBS_STK_ARG9, sp + RBS_STK_STATE);
                g_w32(ctx, sp + RBS_STK_ARG10, 1);
                g_w32(ctx, sp + RBS_STK_ARG11, 0);
                set_fpr(ctx, 1, s);
                set_fpr(ctx, 2, s);
                guest_call(ctx, PSO3_TCardModTex_DrawCardSprite_80226418, sp + RBS_STK_POS, color, RBS_GLYPH_GROUP, RBS_GLYPH_MARKER_BASE + 2 * row, 1, 1, 0, 0);
            }
        }
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                                /* Nj_PopMatrix */
    guest_call(ctx, PSO3_CardDraw_EndState_802219F8, sp + RBS_STK_STATE);                                     /* CardDraw_EndState */
    port_frame_leave(ctx, 0xD0);
}

enum {
    GATH_REC_A_ID = 0xC,           /* record: s16 first id of side A */
    GATH_REC_B_ID = 0x58,          /* record: s16 first id of side B */
    GATH_REC_A_EXTRA = 0x13A,      /* record: s16 array of further ids of side A */
    GATH_REC_A_EXTRA_COUNT = 0x14C, /* record: s32 number of those ids */
    GATH_REC_B_EXTRA_ID = 0xF0,    /* record: s16 extra id of side B (-1 = none) */
    SD_CARD_ID = 6,                /* card slot sub record (CardSlot_GetSubD8): s16 card id */
    SD_SLOT_REF = 8,               /* sub record: s16 slot reference (-1 = empty) */
    SD_HP = 0x1C,                  /* sub record: s8 HP */
    SD_FLAGS = 0x24,               /* sub record: u32 state flags */
    GATH_STK_A_P0 = 0x24,          /* cost pairs from GetCardRecordForSlotA/B for list A ... */
    GATH_STK_A_P1 = 0x20,
    GATH_STK_A_Q0 = 0x14,
    GATH_STK_A_Q1 = 0x10,
    GATH_STK_B_P0 = 0x1C,          /* ... and for list B */
    GATH_STK_B_P1 = 0x18,
    GATH_STK_B_Q0 = 0xC,
    GATH_STK_B_Q1 = 8,
    GATH_STK_DBL_A = 0x28,         /* magic double scratch slots (low word at +4) */
    GATH_STK_DBL_B = 0x30,
    GATH_R2_NEG_ONE = 0x3E08,      /* r2-0x3E08: f32 -1.0 */
    GATH_R2_ZERO = 0x3E44          /* r2-0x3E44: f32 0.0 (floor of the ratio) */
};
/* BattleAnnounce fields (named in readability round 3). */
enum {
    SD_COST = 0x16,   /* s8 card cost in the card slot sub-record */
};

/** 80265A2C PSO3_BattleAnnounce_GatherParticipants (329 instructions). Builds the lists of participating slot ids for
 *  two sides (list A: out list r6 / count r7; list B: out list r8 / count r9; r10 optional counter), asks
 *  PSO3_Battle_GetCardRecordForSlotA/B (0x80265934 / 0x8026583C) for the two cost pairs of each list, and
 *  optionally returns cost totals and ratios through the stack-passed output pointers (r24..r30 = ratio of the
 *  move-cost use, minimum card cost, ratios, ...). Arguments: r3 battle object, r4 mode, r5 record, r6/r7 list A,
 *  r8/r9 list B, r10 counter, stack (caller +8..+0x20): out24 out25 out26 out27 out28 out29 out30. */
void port_BattleAnnounce_GatherParticipants(CPUState* ctx) {
    const u32 caller_sp = ctx->gpr[1];
    const u32 self = ctx->gpr[3], mode = ctx->gpr[4], rec = ctx->gpr[5];
    const u32 listA = ctx->gpr[6], countA = ctx->gpr[7], listB = ctx->gpr[8], countB = ctx->gpr[9], counter = ctx->gpr[10];
    const u32 out24 = g_u32(ctx, caller_sp + 8), out25 = g_u32(ctx, caller_sp + 0xC);
    const u32 out26 = g_u32(ctx, caller_sp + 0x10), out27 = g_u32(ctx, caller_sp + 0x14);
    const u32 out28 = g_u32(ctx, caller_sp + 0x18), out29 = g_u32(ctx, caller_sp + 0x1C);
    const u32 out30 = g_u32(ctx, caller_sp + 0x20);
    u32 old[32];
    for (int i = 15; i <= 31; i++) old[i] = ctx->gpr[i];
    const double oldF31 = ctx->fpr[31], oldP31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x90);
    ctx->gpr[17] = mode; ctx->gpr[18] = rec; ctx->gpr[19] = listA; ctx->gpr[20] = countA;
    ctx->gpr[21] = listB; ctx->gpr[22] = countB; ctx->gpr[23] = counter; ctx->gpr[24] = out24;
    ctx->gpr[25] = out25; ctx->gpr[26] = out26; ctx->gpr[27] = out27; ctx->gpr[28] = out28;
    ctx->gpr[29] = out29; ctx->gpr[30] = out30; ctx->gpr[31] = self;
    g_w32(ctx, sp + GATH_STK_A_P0, 0);
    g_w32(ctx, sp + GATH_STK_A_P1, 0);
    g_w32(ctx, sp + GATH_STK_A_Q0, 0);
    g_w32(ctx, sp + GATH_STK_A_Q1, 0);

    /* ---- list A: the participants of the first side ---- */
    if (listA != 0 && countA != 0) {
        u32 n = 0;                               /* r15 */
        u32 slotCtx = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
        const u32 owner = guest_call(ctx, PSO3_BattleCtx_ResolveSlotOwner, slotCtx, (u32)g_s16(ctx, rec + GATH_REC_A_ID));
        u32 second = (u32)g_s16(ctx, rec + GATH_REC_A_ID);          /* r5 */
        const u32 first = second;                          /* r16 */
        ctx->gpr[16] = first;
        if (owner != 0) {
            const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, owner);
            second = (u32)g_s16(ctx, sub + SD_SLOT_REF);
        }
        ctx->gpr[15] = 0;
        if (mode == 0) {
            g_w16(ctx, listA + n * 2, second);
            n = 1;
            if ((s16)first != (s16)second) {
                g_w16(ctx, listA + n * 2, first);
                n = 2;
            }
            u32 off = n * 2;
            u32 idx = 0, i = 0;
            while ((s32)idx < (s32)g_u32(ctx, rec + GATH_REC_A_EXTRA_COUNT)) {
                const u32 v = (u32)g_s16(ctx, rec + GATH_REC_A_EXTRA + i);
                idx++;
                i += 2;
                n++;
                g_w16(ctx, listA + off, v);
                off += 2;
            }
        }
        ctx->gpr[15] = n;
        guest_call(ctx, PSO3_Battle_GetCardRecordForSlotA, self, listA, n, sp + GATH_STK_A_P0, sp + GATH_STK_A_P1);
        guest_call(ctx, PSO3_Battle_GetCardRecordForSlotB, self, listA, n, sp + GATH_STK_A_Q0, sp + GATH_STK_A_Q1);
        g_w32(ctx, countA, n);
    }

    /* ---- list B: the participants of the second side ---- */
    g_w32(ctx, sp + GATH_STK_B_P0, 0);
    g_w32(ctx, sp + GATH_STK_B_P1, 0);
    g_w32(ctx, sp + GATH_STK_B_Q0, 0);
    g_w32(ctx, sp + GATH_STK_B_Q1, 0);
    if (listB != 0 && countB != 0) {
        u32 slotCtx = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
        const u32 owner = guest_call(ctx, PSO3_BattleCtx_ResolveSlotOwner, slotCtx, (u32)g_s16(ctx, rec + GATH_REC_B_ID));
        u32 second = (u32)g_s16(ctx, rec + GATH_REC_B_ID);          /* r5 */
        const u32 first = second;                          /* r15 */
        ctx->gpr[15] = first;
        if (owner != 0) {
            const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, owner);
            second = (u32)g_s16(ctx, sub + SD_SLOT_REF);
        }
        u32 n = 0;                               /* r16 */
        ctx->gpr[16] = 0;
        if (mode == 0) {
            g_w16(ctx, listB + n * 2, second);
            n = 1;
            if ((s16)first != (s16)second) {
                g_w16(ctx, listB + n * 2, first);
                n = 2;
            }
        } else {
            const s32 id = g_s16(ctx, rec + GATH_REC_B_EXTRA_ID);
            if (id != -1) {
                g_w16(ctx, listB + n * 2, (u32)id);
                n = 1;
                if (counter != 0) g_w32(ctx, counter, g_u32(ctx, counter) + 1);
            }
        }
        ctx->gpr[16] = n;
        guest_call(ctx, PSO3_Battle_GetCardRecordForSlotA, self, listB, n, sp + GATH_STK_B_P0, sp + GATH_STK_B_P1);
        guest_call(ctx, PSO3_Battle_GetCardRecordForSlotB, self, listB, n, sp + GATH_STK_B_Q0, sp + GATH_STK_B_Q1);
        g_w32(ctx, countB, n);
    }

    /* ---- cost totals / ratios ---- */
    if (out24 == 0 && out28 == 0) goto done;
    {
        const double magic = read_f64(ctx, G_GAME_MAGIC_S32_O /* lis -0x7fbe; addi -0x4b88 (lfd -0x4b88(r6)) */);
        if (out26 != 0) g_w32(ctx, out26, 0xFFFFFFFFu);
        if (listA != 0 && countA != 0) {
            u32 cost = 0;                        /* r15 */
            u32 slotCtx = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
            const u32 entry = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, slotCtx, (u32)g_s16(ctx, rec + GATH_REC_A_ID));
            if (entry != 0) {
                const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry);
                cost = (u32)g_s8(ctx, sub + SD_COST);
            }
            const s32 minCost = (s32)guest_call(ctx, PSO3_BattleHud_GetMinCardCost, self);
            if (minCost >= 0) cost = (u32)minCost;
            ctx->gpr[15] = cost;
            if (out27 != 0) {
                g_w32(ctx, out27, cost);
                const u32 sumA = g_u32(ctx, sp + GATH_STK_B_P0) + g_u32(ctx, sp + GATH_STK_A_P0);
                const float num = h110_g3_i2f(ctx, sp + GATH_STK_DBL_A, cost, magic);
                const float den = h110_g3_i2f(ctx, sp + GATH_STK_DBL_B, sumA, magic);
                set_fpr(ctx, 2, magic);
                set_fpr(ctx, 1, num);
                set_fpr(ctx, 0, (float)(num / den));
                write_f32(ctx, out28, (float)(num / den));
            }
            if (out29 != 0) {
                g_w32(ctx, out29, cost);
                const u32 sumB = g_u32(ctx, sp + GATH_STK_B_Q0) + g_u32(ctx, sp + GATH_STK_A_Q0);
                const float num = h110_g3_i2f(ctx, sp + GATH_STK_DBL_B, cost, magic);
                const float den = h110_g3_i2f(ctx, sp + GATH_STK_DBL_A, sumB, magic);
                set_fpr(ctx, 2, magic);
                set_fpr(ctx, 1, num);
                set_fpr(ctx, 0, (float)(num / den));
                write_f32(ctx, out30, (float)(num / den));
            }
        } else {
            if (out27 != 0) {
                const u32 sum1 = g_u32(ctx, sp + GATH_STK_B_P1) + g_u32(ctx, sp + GATH_STK_A_P1);
                g_w32(ctx, sp + GATH_STK_DBL_B, I2F_MAGIC_HI);
                g_w32(ctx, out27, sum1);
                const u32 sum2 = g_u32(ctx, sp + GATH_STK_B_P0) + g_u32(ctx, sp + GATH_STK_A_P0);
                const float num = h110_g3_i2f(ctx, sp + GATH_STK_DBL_B, sum1, magic);
                const float den = h110_g3_i2f(ctx, sp + GATH_STK_DBL_A, sum2, magic);
                set_fpr(ctx, 2, magic);
                set_fpr(ctx, 1, num);
                set_fpr(ctx, 0, (float)(num / den));
                write_f32(ctx, out28, (float)(num / den));
            }
            if (out29 != 0) {
                const u32 sum1 = g_u32(ctx, sp + GATH_STK_B_Q1) + g_u32(ctx, sp + GATH_STK_A_Q1);
                g_w32(ctx, sp + GATH_STK_DBL_B, I2F_MAGIC_HI);
                g_w32(ctx, out29, sum1);
                const u32 sum2 = g_u32(ctx, sp + GATH_STK_B_Q0) + g_u32(ctx, sp + GATH_STK_A_Q0);
                const float num = h110_g3_i2f(ctx, sp + GATH_STK_DBL_B, sum1, magic);
                const float den = h110_g3_i2f(ctx, sp + GATH_STK_DBL_A, sum2, magic);
                set_fpr(ctx, 2, magic);
                set_fpr(ctx, 1, num);
                set_fpr(ctx, 0, (float)(num / den));
                write_f32(ctx, out30, (float)(num / den));
            }
        }
    }

    /* ---- the second side's own slot entry: move cost use ---- */
    {
        const u32 slotCtx = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, self);
        const u32 entry = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, slotCtx, (u32)g_s16(ctx, rec + GATH_REC_B_ID));
        ctx->gpr[15] = entry;
        if (entry == 0) {
            if (out25 != 0) g_w32(ctx, out25, 0);
            if (out24 != 0) write_f32(ctx, out24, g_f32(ctx, GUEST_R2 - GATH_R2_NEG_ONE));
            goto done;
        }
        u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry);
        guest_call(ctx, PSO3_Battle_GetCardRecordForPlayer_801E97F0, (u32)g_s16(ctx, sub + SD_CARD_ID), 0xFFFFFFFFu);
        if (out26 != 0) {
            sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry);
            g_w32(ctx, out26, (u32)g_s8(ctx, sub + SD_HP));
        }
        sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry);
        const u32 moveCost = guest_call(ctx, PSO3_CardSlot_GetMoveCost, sub);
        const double magic = read_f64(ctx, G_GAME_MAGIC_S32_O /* lis -0x7fbe; addi -0x4b88 */);
        g_w32(ctx, sp + GATH_STK_DBL_B + 4, moveCost ^ I2F_SIGN_FLIP);
        g_w32(ctx, sp + GATH_STK_DBL_B, I2F_MAGIC_HI);
        const float f31 = (float)(read_f64(ctx, sp + GATH_STK_DBL_B) - magic);
        set_fpr(ctx, 31, f31);
        sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry);
        const u32 used = (u32)g_s8(ctx, sub + SD_HP);
        g_w32(ctx, sp + GATH_STK_DBL_A, I2F_MAGIC_HI);
        const double floor = g_f32(ctx, GUEST_R2 - GATH_R2_ZERO);
        g_w32(ctx, sp + GATH_STK_DBL_A + 4, used ^ I2F_SIGN_FLIP);
        float ratio = (float)(read_f64(ctx, sp + GATH_STK_DBL_A) - magic);
        ratio = ratio / f31;
        if (ratio < floor) ratio = (float)floor;                 /* fcmpo + bge: clamp up to the floor (NaN keeps ratio) */
        set_fpr(ctx, 2, magic);
        set_fpr(ctx, 0, floor);
        set_fpr(ctx, 1, ratio);
        ctx->gpr[3] = 0x80420000u;              /* lis -0x7fbe: left in r3 by the original */
        if (out24 != 0) write_f32(ctx, out24, ratio);
        if (out25 != 0) {
            sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry);
            g_w32(ctx, out25, g_u32(ctx, sub + SD_FLAGS));
        }
    }
done:
    for (int i = 15; i <= 31; i++) ctx->gpr[i] = old[i];
    ctx->fpr[31] = oldF31;
    ctx->ps1[31] = oldP31;
    port_frame_leave(ctx, 0x90);
}

/** 8026C8FC PSO3_TObjKazariCard_Render (309 instructions). Draws a decorative (Kazari) card object: selects the
 *  texture list (+0xac), pushes a matrix with the object's position (+0x38) and rotation (+0x5c), shifts the mesh UVs
 *  by the animation counter, and draws the model (+0xb0) with its motion (+0xb8). When bit 0 of +0xd4 is set the
 *  model is drawn twice more: once with the node model of FindNodeByIndex swapped to a temp model, and again with
 *  constant material colour +0xc4. Finally the UVs are shifted back and the matrix popped. */
void port_TObjKazariCard_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x1A0);
    ctx->gpr[31] = self;
    const u32 texList = g_u32(ctx, self + KZ_TEXLIST);
    ctx->gpr[3] = texList;
    if (texList != 0 && g_u32(ctx, self + KZ_MODEL) != 0) {
        ctx->gpr[0] = g_u32(ctx, self + KZ_MODEL);
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20, texList);
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_Translate_80388288, self + KZ_POS);
        guest_call(ctx, PSO3_Nj_RotateXYZ_80388080, self + KZ_ROT, 0);
        /* scroll the mesh UVs by the animation counter */
        const u32 mesh = g_u32(ctx, self + KZ_MESH);
        if (mesh != 0) {
            const s32 u = g_s8(ctx, self + KZ_UV_SPEED_U), v = g_s8(ctx, self + KZ_UV_SPEED_V);
            const u32 frame = g_u16(ctx, self + KZ_FRAME);
            guest_call(ctx, PSO3_Mesh_OffsetUVArrays_801B37F8, mesh, (frame * (u32)u) & KZ_UV_MASK, (frame * (u32)v) & KZ_UV_MASK);
        }
        /* extra passes: draw with a temp model in the found node, then with a constant colour */
        if ((g_u32(ctx, self + KZ_FLAGS) & KZ_FLAG_EXTRA_PASS) != 0) {
            u32 node = g_u32(ctx, self + KZ_MODEL);                             /* r29 */
            ctx->gpr[29] = node;
            if (g_s8(ctx, SDA_KZ_NODE_INIT) == 0) {
                g_w32(ctx, SDA_KZ_NODE_INDEX, 4);
                g_w8(ctx, SDA_KZ_NODE_INIT, 1);
            }
            const u32 found = guest_call(ctx, PSO3_TObjKazariCard_FindNodeByIndex, g_u32(ctx, self + KZ_MODEL), g_u32(ctx, SDA_KZ_NODE_INDEX), 0);   /* FindNodeByIndex */
            if (found != 0) { node = found; ctx->gpr[29] = node; }
            const u32 savedModel = g_u32(ctx, node + 4);                    /* r28 */
            ctx->gpr[28] = savedModel;
            const u32 count = guest_call(ctx, PSO3_TObjKazariCard_GetNodeModelsToArray, g_u32(ctx, self + KZ_MODEL), sp + KZ_STK_MODELS, KZ_MAX_NODE_MODELS);  /* GetNodeModelsToArray */
            ctx->gpr[30] = count;
            if (node != 0 && savedModel != 0) g_w32(ctx, node + 4, KZ_TEMP_MODEL);   /* lis -0x7fb8; addi -0x1e90 */
            guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, sp + KZ_STK_STATE_A);
            h110_g4_draw_if_visible(ctx, sp, self, KZ_PROBE_A, sp + KZ_STK_PROBE_A);   /* lis -0x7fbe; addi -0x37d8 */
            guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, sp + KZ_STK_STATE_A, (u32)-1);
            guest_call(ctx, PSO3_TObjKazariCard_SetNodeModelRecursive, g_u32(ctx, self + KZ_MODEL), KZ_TEMP_MODEL);   /* SetNodeModelRecursive */
            if (savedModel != 0 && node != 0) g_w32(ctx, node + 4, savedModel);
            guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, sp + KZ_STK_STATE_B);
            const u32 flags = g_u32(ctx, G_NJ_RENDER_MODE) | KZ_RENDER_CONSTANT_MATERIAL;
            g_w32(ctx, G_NJ_RENDER_MODE, flags);
            guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, sp + KZ_STK_COLOR, self + KZ_COLOR);
            guest_call(ctx, PSO3_Nj_SetConstantMaterial_8038D528, sp + KZ_STK_COLOR);
            h110_g4_draw_if_visible(ctx, sp, self, KZ_PROBE_B, sp + KZ_STK_PROBE_B);   /* lis -0x7fbe; addi -0x37cc */
            guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, sp + KZ_STK_STATE_B, (u32)-1);
            guest_call(ctx, PSO3_TObjKazariCard_SetNodeModelsFromArray, g_u32(ctx, self + KZ_MODEL), sp + KZ_STK_MODELS, count);   /* SetNodeModelsFromArray */
        } else {
            h110_g4_draw_if_visible(ctx, sp, self, KZ_PROBE_C, sp + KZ_STK_PROBE_C);      /* lis -0x7fbe; addi -0x37c0 */
        }
        /* scroll the UVs back */
        const u32 mesh2 = g_u32(ctx, self + KZ_MESH);
        if (mesh2 != 0) {
            const s32 u = g_s8(ctx, self + KZ_UV_SPEED_U), v = g_s8(ctx, self + KZ_UV_SPEED_V);
            const u32 frame = g_u16(ctx, self + KZ_FRAME);
            const u32 du = (u32)(-(s32)((frame * (u32)u) & KZ_UV_MASK));
            const u32 dv = (u32)(-(s32)((frame * (u32)v) & KZ_UV_MASK));
            guest_call(ctx, PSO3_Mesh_OffsetUVArrays_801B37F8, mesh2, (u32)(s32)(s16)du, (u32)(s32)(s16)dv);
        }
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    }
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x1A0);
}

enum {
    CCENTRY_VTABLE = 0x18,            /* vtable pointer */
    CCENTRY_STATE = 0x20,             /* s32 state */
    CCENTRY_CHILD = 0x38,             /* child UI object */
    CCENTRY_ST_VF30 = 0,              /* state 0: vtable slot 0x30 */
    CCENTRY_ST_START_OR_CANCEL = 1,
    CCENTRY_ST_WAIT_FOR_PARTY = 2,
    CCENTRY_ST_GOTO_WAIT = 3,
    CCENTRY_ST_VF34 = 4,              /* state 4: vtable slot 0x34 */
    CCENTRY_VF_STATE0 = 0x30,
    CCENTRY_VF_STATE4 = 0x34
};
/** 8028FF68 PSO3_TCCEntryCounterSequence_State1_WaitForParty (39 instructions). State 1 of the card-battle entry counter
 * sequence: when the counter object is gone, or when in a card battle (flag 4404 clear) and the party can no longer start
 * the quest, the sequence ends - the child UI object at self+0x38 is deleted and the sequence itself is marked for delete
 * (the second case also sends the local-player 0xFF start packet first). */
void port_TCCEntryCounterSequence_State1_WaitForParty(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* the counter object is gone: delete the child and the sequence */
    if (guest_call(ctx, PSO3_TCCEntryCounterSequence_GetCounterObject) == 0) {                        /* GetCounterObject */
        const u32 child = g_u32(ctx, self + CCENTRY_CHILD);
        if (child) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
            g_w32(ctx, self + CCENTRY_CHILD, 0);
        }
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }
    /* in a card battle the party can no longer start: tell the others, then end the sequence */
    if (guest_call(ctx, PSO3_Scene_IsCardBattle_8022D79C) != 0                           /* Scene_IsCardBattle */
        && guest_call(ctx, PSO3_Battle_IsFlag4404Set) == 0                        /* Battle_IsFlag4404Set */
        && guest_call(ctx, PSO3_Party_CanStartQuest) != 1) {                     /* Party_CanStartQuest */
        guest_call(ctx, PSO3_TCCEntryCounter_SendLocalPlayerFF);                               /* SendLocalPlayerFF (network packet) */
        const u32 child = g_u32(ctx, self + CCENTRY_CHILD);
        if (child) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
            g_w32(ctx, self + CCENTRY_CHILD, 0);
        }
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* One "button pressed with stick repeat" test of the file browser (0 when the shortcut overlay is active). */

/** 80290368 PSO3_TCCEntryCounterSequence_UpdateState (36 instructions). Dispatches on the state at +0x20:
 * 0 -> vtable slot 0x30, 1 -> State2_StartOrCancel, 2 -> State1_WaitForParty, 3 -> GotoWaitState,
 * 4 -> vtable slot 0x34, anything else -> nothing. */
void port_TCCEntryCounterSequence_UpdateState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    port_frame_enter(ctx, 0x10);
    const s32 state = g_s32(ctx, self + CCENTRY_STATE);
    u32 slot = 0;
    switch (state) {
    case CCENTRY_ST_VF30: slot = CCENTRY_VF_STATE0; break;
    case CCENTRY_ST_START_OR_CANCEL: guest_call(ctx, PSO3_TCCEntryCounterSequence_State2_StartOrCancel, self); break;      /* State2_StartOrCancel */
    case CCENTRY_ST_WAIT_FOR_PARTY: guest_call(ctx, PSO3_TCCEntryCounterSequence_State1_WaitForParty, self); break;      /* State1_WaitForParty */
    case CCENTRY_ST_GOTO_WAIT: guest_call(ctx, PSO3_TCCEntryCounterSequence_GotoWaitState, self); break;      /* GotoWaitState */
    case CCENTRY_ST_VF34: slot = CCENTRY_VF_STATE4; break;
    default: break;
    }
    /* states 0 and 4 call a virtual method of the sequence */
    if (slot) {
        const u32 method = g_u32(ctx, g_u32(ctx, self + CCENTRY_VTABLE) + slot);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self);
    }
    port_frame_leave(ctx, 0x10);
}

enum {
    TRADETAB_ELEM_Y = 4,            /* element: f32 y (x is at +0) */
    TRADETAB_ELEM_STATE = 0x30,     /* element: s32 state, the tab is drawn when >= 0 */
    TRADETAB_ELEM_WIDTH = 0x38,     /* element: f32 */
    TRADETAB_SELF_ITEM = 0x84,
    TRADETAB_SELF_TAB = 0x8C,       /* s16: tab index */
    TRADETAB_SELF_FLAGS = 0x8E,     /* s16: bit 4 -> icon 1, else icon 2 */
    TRADETAB_STK_POS = 8,           /* stack vec2 (x, y at +4) */
    TRADETAB_STK_DBL = 0x10,        /* magic double of the caption width (low word at +4) */
    TRADETAB_R2_ICON_TABLE = 0x3A40, /* byte table: icon kind per tab */
    TRADETAB_R2_13_0 = 0x3A3C,      /* r2 constants (f32): y offset */
    TRADETAB_R2_NEG_36_0 = 0x3A38,
    TRADETAB_R2_62_0 = 0x3A34,      /* x offset of the caption */
    TRADETAB_R2_4_0 = 0x3A30,
    TRADETAB_R2_0_1794 = 0x3A28,
    TRADETAB_R2_NEG_1_0 = 0x3A2C,
    TRADETAB_R2_100000_0 = 0x3A24,
    TRADETAB_R2_HALF = 0x3A20,      /* caption is centred: x - 0.5 * width */
    TRADETAB_R2_ZERO = 0x3A1C
};
#define TRADETAB_CAPTION_TABLE G_TRADETAB_CAPTION_TABLE   /* text id per tab */
#define TRADETAB_I2F_BIAS G_TRADETAB_I2F_BIAS        /* f64 2^52 */
#define TRADETAB_TEXT_COLOR 0xFF000000u      /* opaque black */
/** 802A01F0 PSO3_TWindowTradeList_DrawTab (82 instructions). Draws one tab of the trade-list window: when the
 *  element r4 has a non-negative state at +0x30, a three-slice icon at (x + const, y - const) whose icon kind comes
 *  from the table at r2-0x3A40 (1/2 when the flag word at self+0x8E says so), then the tab's caption text (group
 *  from the table at 0x8041EC7C, indexed by self+0x8C) centred by its measured width. r3 = self, r4 = element.
 *  Host-side effects: GX draws, UI pending-state globals. */
void port_TWindowTradeList_DrawTab(CPUState* ctx) {
    const u32 self = ctx->gpr[3], elem = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = elem;
    ctx->gpr[30] = self;
    if (g_s32(ctx, elem + TRADETAB_ELEM_STATE) >= 0) {
        /* the icon position */
        guest_call(ctx, PSO3_Object_AddConstToC, g_u32(ctx, self + TRADETAB_SELF_ITEM));                   /* Object_AddConstToC -> f1 */
        write_f32(ctx, sp + TRADETAB_STK_POS, (float)(g_f32(ctx, elem) + ctx->fpr[1]));
        write_f32(ctx, sp + TRADETAB_STK_POS + 4, (float)(g_f32(ctx, elem + TRADETAB_ELEM_Y) - h110_g2_r2f(ctx, TRADETAB_R2_13_0)));
        const s32 iconIdx = g_s16(ctx, self + TRADETAB_SELF_TAB);
        const s32 flags = g_s16(ctx, self + TRADETAB_SELF_FLAGS);
        u32 icon = g_u8(ctx, GUEST_R2 - TRADETAB_R2_ICON_TABLE + (u32)iconIdx);
        if (flags != 0) icon = (flags & 4) ? 1 : 2;
        set_fpr(ctx, 1, h110_g2_r2f(ctx, TRADETAB_R2_NEG_36_0));
        guest_call(ctx, PSO3_WinIcon_DrawThreeSlice, elem, sp + TRADETAB_STK_POS, icon);                        /* WinIcon_DrawThreeSlice */

        /* move to the caption position */
        const float x = g_f32(ctx, sp + TRADETAB_STK_POS), y = g_f32(ctx, sp + TRADETAB_STK_POS + 4);
        const float nx = (float)(x + h110_g2_r2f(ctx, TRADETAB_R2_62_0));
        const float ny = (float)(y + h110_g2_r2f(ctx, TRADETAB_R2_4_0));
        const float c28 = h110_g2_r2f(ctx, TRADETAB_R2_0_1794), c2c = h110_g2_r2f(ctx, TRADETAB_R2_NEG_1_0), c24 = h110_g2_r2f(ctx, TRADETAB_R2_100000_0);
        write_f32(ctx, sp + TRADETAB_STK_POS, nx);
        write_f32(ctx, sp + TRADETAB_STK_POS + 4, ny);
        const float denom = (float)(c28 + g_f32(ctx, elem + TRADETAB_ELEM_WIDTH));
        set_fpr(ctx, 4, nx);
        set_fpr(ctx, 3, c2c);
        set_fpr(ctx, 2, c24);
        set_fpr(ctx, 1, (float)(c2c / denom));
        guest_call(ctx, PSO3_UI_SetPending4F98_801599CC, elem, 0, 0);                                /* UI_SetPending4F98 */

        /* caption: look up the text, measure it, draw it centred */
        const u32 textId = g_u32(ctx, TRADETAB_CAPTION_TABLE /* lis -0x7fbe; addi -0x1384 */ + (u32)(g_s16(ctx, self + TRADETAB_SELF_TAB) * 4));
        const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, textId);                   /* Text_GetGroup2 */
        ctx->gpr[31] = text;
        const u32 width = guest_call(ctx, PSO3_Font_MeasureWidth_800A239C, text);                    /* Font_MeasureWidth */
        g_w32(ctx, sp + TRADETAB_STK_DBL + 4, width);
        const float k = h110_g2_r2f(ctx, TRADETAB_R2_HALF);
        g_w32(ctx, sp + TRADETAB_STK_DBL, I2F_MAGIC_HI);
        const double bias = read_f64(ctx, TRADETAB_I2F_BIAS /* lis -0x7fbe; addi -0x1370 */);
        const float fwid = (float)(read_f64(ctx, sp + TRADETAB_STK_DBL) - bias);
        const float px = (float)h110_g2_fnmsubs(ctx, k, fwid, g_f32(ctx, sp + TRADETAB_STK_POS));
        write_f32(ctx, sp + TRADETAB_STK_POS, px);
        set_fpr(ctx, 3, k);
        set_fpr(ctx, 4, fwid);
        set_fpr(ctx, 1, h110_g2_r2f(ctx, TRADETAB_R2_100000_0));
        set_fpr(ctx, 2, h110_g2_r2f(ctx, TRADETAB_R2_ZERO));
        guest_call(ctx, PSO3_Font_DrawText_8015961C, sp + TRADETAB_STK_POS, text, TRADETAB_TEXT_COLOR, 0);             /* Font_DrawText */
    }
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum {
    TRADEPLY_FLAGS = 0x1C,         /* u16 handshake flags */
    TRADEPLY_TIMER = 0x24,         /* frames since the last change (remote player) */
    TRADEPLY_PEER = 0x28,          /* peer the packets are sent to */
    TRADEPLY_IS_REMOTE = 0x2C,     /* non-zero: remote player (changes are timed and sent) */
    TRADEPLY_LIST = 0x30,          /* list notified of changes */
    TRADEPLY_READY = 1,
    TRADEPLY_READY_ACK = 2,
    TRADEPLY_CONFIRMED = 4,
    TRADEPLY_CONFIRM_ACK = 8,
    TRADEPLY_TIMEOUT_FRAMES = 0x1E
};
/** 802B68D4 PSO3_TTradeCardPlayer_Update (160 instructions). Walks the trade-player handshake flags (u16 at +0x1C:
 * 1 = ready, 2 = ready acknowledged, 4 = confirmed, 8 = confirm acknowledged). With a local player (+0x2C == 0) the
 * flag changes are made directly; with a remote one (+0x2C != 0) the changes are timed out (+0x24 counts frames up to
 * 0x1E) and each change is sent to the peer (+0x28) as a packet (PSO3_Net_SendToPlayerOrLoopbackThunk2). Every flag
 * change notifies the lists (NotifyListB(self, mode), then NotifyListA(list at +0x30, mode) if that list exists). */
static void h110_g5_notify(CPUState* ctx, u32 self, u32 mode) {
    guest_call(ctx, PSO3_TTradeCardPlayer_NotifyListB, self, mode);
    const u32 list = g_u32(ctx, self + TRADEPLY_LIST);
    ctx->gpr[3] = list;
    if (list) guest_call(ctx, PSO3_TTradeCardPlayer_NotifyListA, list, mode);
}
void port_TTradeCardPlayer_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* local player: change the flags directly */
    if (g_u32(ctx, self + TRADEPLY_IS_REMOTE) == 0) {
        const u32 flags = g_u16(ctx, self + TRADEPLY_FLAGS);
        ctx->gpr[4] = flags;
        if (!(flags & TRADEPLY_READY)) {
            if (flags & TRADEPLY_READY_ACK) {
                g_w16(ctx, self + TRADEPLY_FLAGS, flags & ~TRADEPLY_READY_ACK);
                h110_g5_notify(ctx, self, 0);
            }
        } else if (!(flags & TRADEPLY_READY_ACK)) {
            g_w16(ctx, self + TRADEPLY_FLAGS, flags | TRADEPLY_READY_ACK);
            h110_g5_notify(ctx, self, 1);
        } else if (!(flags & TRADEPLY_CONFIRMED)) {
            if (flags & TRADEPLY_CONFIRM_ACK) {
                h110_g5_notify(ctx, self, 1);
                g_w16(ctx, self + TRADEPLY_FLAGS, g_u16(ctx, self + TRADEPLY_FLAGS) & ~TRADEPLY_CONFIRM_ACK);
            }
        } else if (!(flags & TRADEPLY_CONFIRM_ACK)) {
            g_w16(ctx, self + TRADEPLY_FLAGS, flags | TRADEPLY_CONFIRM_ACK);
            h110_g5_notify(ctx, self, 2);
        }
    /* remote player: time out the changes and send each one to the peer */
    } else {
        const u32 flags = g_u16(ctx, self + TRADEPLY_FLAGS);
        ctx->gpr[3] = flags;
        if (!(flags & TRADEPLY_READY)) {
            g_w32(ctx, self + TRADEPLY_TIMER, 0);
            if (g_u16(ctx, self + TRADEPLY_FLAGS) & TRADEPLY_READY_ACK) {
                guest_call(ctx, PSO3_Net_SendToPlayerOrLoopbackThunk2, g_u32(ctx, self + TRADEPLY_PEER), 1);
                g_w16(ctx, self + TRADEPLY_FLAGS, g_u16(ctx, self + TRADEPLY_FLAGS) & ~TRADEPLY_READY_ACK);
                h110_g5_notify(ctx, self, 0);
            }
        } else if (!(flags & TRADEPLY_READY_ACK)) {
            const u32 count = g_u32(ctx, self + TRADEPLY_TIMER);
            ctx->gpr[3] = count;
            g_w32(ctx, self + TRADEPLY_TIMER, count + 1);
            if ((s32)count >= TRADEPLY_TIMEOUT_FRAMES) {
                guest_call(ctx, PSO3_Net_SendToPlayerOrLoopbackThunk2, g_u32(ctx, self + TRADEPLY_PEER), 0);
                g_w16(ctx, self + TRADEPLY_FLAGS, g_u16(ctx, self + TRADEPLY_FLAGS) | TRADEPLY_READY_ACK);
                h110_g5_notify(ctx, self, 1);
                g_w32(ctx, self + TRADEPLY_TIMER, 0);
            }
        } else if (!(flags & TRADEPLY_CONFIRMED)) {
            g_w32(ctx, self + TRADEPLY_TIMER, 0);
            if (g_u16(ctx, self + TRADEPLY_FLAGS) & TRADEPLY_CONFIRM_ACK) {
                guest_call(ctx, PSO3_Net_SendToPlayerOrLoopbackThunk2, g_u32(ctx, self + TRADEPLY_PEER), 3);
                h110_g5_notify(ctx, self, 1);
                g_w16(ctx, self + TRADEPLY_FLAGS, g_u16(ctx, self + TRADEPLY_FLAGS) & ~TRADEPLY_CONFIRM_ACK);
            }
        } else if (!(flags & TRADEPLY_CONFIRM_ACK)) {
            const u32 count = g_u32(ctx, self + TRADEPLY_TIMER);
            ctx->gpr[3] = count;
            g_w32(ctx, self + TRADEPLY_TIMER, count + 1);
            if ((s32)count >= TRADEPLY_TIMEOUT_FRAMES) {
                guest_call(ctx, PSO3_Net_SendToPlayerOrLoopbackThunk2, g_u32(ctx, self + TRADEPLY_PEER), 2);
                g_w16(ctx, self + TRADEPLY_FLAGS, g_u16(ctx, self + TRADEPLY_FLAGS) | TRADEPLY_CONFIRM_ACK);
                h110_g5_notify(ctx, self, 2);
                g_w32(ctx, self + TRADEPLY_TIMER, 0);
            }
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

#define ETBL_SD_FADE_STATIC (-0x414C)         /* small-data word: fade time, initialised to 0x10 on first use */
#define ETBL_SD_FADE_STATIC_GUARD (-0x4148)   /* its "initialised" byte */
/** 802B6D4C PSO3_TEntryTable_Update (122 instructions). State machine of the entry-table screen (state at +0x1C):
 *  0 waits for the first info page to be ready, creates the AE package and shows the intro page (-> 1);
 *  1 waits until the browser list is closed and the detail page can open, then shows it (-> 2);
 *  2 when the second list is closed (and the first is not), picks the entry (loads the card/deck entry or starts
 *  the map-data load) and starts the fade (-> 3); 3 waits for the fade, then -> 4. Other states do nothing.
 *  r3 = self. Fields: +0x20 fade, +0x24 table, +0x28 / +0x2C browser lists. */
void port_TEntryTable_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    enum {
        E_STATE = 0x1C, E_FADE = 0x20, E_TABLE = 0x24, E_LIST1 = 0x28, E_LIST2 = 0x2C,
        E_ST_WAIT_INTRO = 0, E_ST_WAIT_DETAIL = 1, E_ST_PICK_ENTRY = 2, E_ST_WAIT_FADE = 3, E_ST_DONE = 4,
        E_FADE_DEFAULT = 8,         /* fade argument when the table has no entry to load */
        E_FADE_STATIC_INIT = 0x10   /* initial value of the static fade time */
    };
    ctx->gpr[28] = self;
    const s32 state = g_s32(ctx, self + E_STATE);
    if (state == E_ST_WAIT_INTRO) {
        /* state 0: when the first page is ready, create the AE package and show the intro */
        if (guest_call(ctx, PSO3_Field28_Bit1_Thunk6, g_u32(ctx, self + E_LIST1)) != 0) {     /* Field28_Bit1_Thunk6 */
            guest_call(ctx, PSO3_Object_Set4cOne, g_u32(ctx, self + E_TABLE));            /* Object_Set4cOne */
            guest_call(ctx, PSO3_AePackage_CreateForModel, g_u32(ctx, self + E_LIST1));            /* AePackage_CreateForModel */
            guest_call(ctx, PSO3_TPagedInfoScreen_Page_Intro_Thunk, g_u32(ctx, self + E_LIST1));            /* Page_Intro_Thunk */
            g_w32(ctx, self + E_STATE, E_ST_WAIT_DETAIL);
        }
    } else if (state == E_ST_WAIT_DETAIL) {
        /* state 1: when the browser list is closed, show the detail page */
        if (guest_call(ctx, PSO3_TFileBrowserList_IsClosedWithFlags, g_u32(ctx, self + E_LIST1)) == 0 &&    /* IsClosedWithFlags */
            guest_call(ctx, PSO3_Field28AndWord0Check, g_u32(ctx, self + E_LIST1)) != 0 &&    /* Field28AndWord0Check */
            guest_call(ctx, PSO3_Object_Check4cIs4, g_u32(ctx, self + E_TABLE)) != 0) {    /* Object_Check4cIs4 */
            guest_call(ctx, PSO3_TPagedInfoScreen_Page_Detail_Thunk, g_u32(ctx, self + E_LIST1));            /* Page_Detail_Thunk */
            guest_call(ctx, PSO3_Object_Clear60, g_u32(ctx, self + E_LIST2));            /* Object_Clear60 */
            g_w32(ctx, self + E_STATE, E_ST_PICK_ENTRY);
        }
    } else if (state == E_ST_PICK_ENTRY) {
        /* state 2: pick the entry (load the card/deck or the map data) and start the fade */
        if (guest_call(ctx, PSO3_TFileBrowserList_IsClosedViaThunk, g_u32(ctx, self + E_LIST2)) != 0 &&    /* IsClosedViaThunk */
            guest_call(ctx, PSO3_TFileBrowserList_IsClosedWithFlags, g_u32(ctx, self + E_LIST1)) == 0) {
            if ((s32)(s8)g_u8(ctx, SMALL_DATA(ETBL_SD_FADE_STATIC_GUARD)) == 0) {
                g_w32(ctx, SMALL_DATA(ETBL_SD_FADE_STATIC), E_FADE_STATIC_INIT);
                g_w8(ctx, SMALL_DATA(ETBL_SD_FADE_STATIC_GUARD), 1);
            }
            u32 fadeArg = E_FADE_DEFAULT;                                                     /* r31 */
            ctx->gpr[31] = E_FADE_DEFAULT;
            if (guest_call(ctx, PSO3_Object_Get34B, g_u32(ctx, self + E_TABLE)) != 0) { /* Object_Get34B */
                fadeArg = g_u32(ctx, SMALL_DATA(ETBL_SD_FADE_STATIC));
                ctx->gpr[31] = fadeArg;
                const u32 global = guest_call(ctx, PSO3_GetGlobal4150);                 /* GetGlobal4150 */
                ctx->gpr[30] = global;
                u32 entryId = guest_call(ctx, PSO3_CardList_GetEntry88ViaThunk10, self);                /* CardList_GetEntry88ViaThunk10 */
                ctx->gpr[29] = entryId;
                if (guest_call(ctx, PSO3_TEntryTable_HasEntryById, g_u32(ctx, self + E_TABLE), entryId) != 0) {   /* HasEntryById */
                    const u32 entry = guest_call(ctx, PSO3_TEntryTable_FindEntryById, g_u32(ctx, self + E_TABLE), entryId);  /* FindEntryById */
                    ctx->gpr[29] = entry;
                    if (entry != 0) {
                        guest_call(ctx, PSO3_TCardMapData_ReleaseAndMove, global, entry);             /* TCardMapData_ReleaseAndMove */
                        guest_call(ctx, PSO3_DeckEdit_LoadState, entry);                     /* DeckEdit_LoadState */
                    }
                } else if (guest_call(ctx, PSO3_Global_Check440cIs3) != 0) {                  /* Global_Check440cIs3 */
                    guest_call(ctx, PSO3_Packet_Init_Thunk7, global, entryId, 1);            /* Packet_Init_Thunk7 */
                } else {
                    guest_call(ctx, PSO3_TCardMapData_LoadForScene, global, entryId, 1);            /* TCardMapData_LoadForScene */
                }
            }
            guest_call(ctx, PSO3_UiFade_Start, g_u32(ctx, self + E_FADE), 0, fadeArg); /* UiFade_Start */
            g_w32(ctx, self + E_STATE, E_ST_WAIT_FADE);
        }
    } else if (state == E_ST_WAIT_FADE) {
        /* state 3: wait for the fade to end */
        if (guest_call(ctx, PSO3_Field20_IsZero, g_u32(ctx, self + E_FADE)) == 0)       /* Field20_IsZero */
            g_w32(ctx, self + E_STATE, E_ST_DONE);
    } else {
        ctx->gpr[3] = self;
    }
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum {
    PIS_PAGE_STATE = 0x60,          /* TPagedInfoScreen: page state (1 intro, 2 detail); nonzero = ignore the pad */
    FBL_LOCKOUT = 0x64,             /* s32: frames of input lockout */
    FBL_LIST = 0x68,                /* the list object */
    FBL_LOCKOUT_FRAMES = 3,         /* lockout after a cursor move or a confirm */
    FBL_PAD_SIZE = 0x50,            /* bytes per pad slot of the seat table */
    FBL_PAD_STATE = 0x20,           /* pad slot: held / pressed bits */
    FBL_PAD_STICK_X = 0x38,         /* pad slot: s16 stick x */
    FBL_PAD_STICK_Y = 0x3A,         /* pad slot: s16 stick y */
    FBL_BTN_UP = 0x10,
    FBL_BTN_DOWN = 0x20,
    FBL_BTN_CONFIRM = 4,
    FBL_BTN_BACK = 2,
    FBL_BTN_DETAIL = 0x10000,
    FBL_SE_CONFIRM = 0x51424,
    FBL_SE_CANCEL = 0x51426,
    FBL_SE_CURSOR = 0x5145C,
    FBL_SE_INVALID = 0x51437,
    FBL_SE_DETAIL = 0x5144E,
    FBL_REMOTE_FLAGS = 4,           /* remote card-grid entry: u8 flags */
    FBL_REMOTE_JUMP = 1,            /*   bit 0: jump to the folder / cursor in s16 at +0 */
    FBL_REMOTE_CONFIRM = 2,         /*   bit 1: confirm the entry in s16 at +2 */
    FBL_REMOTE_CANCEL = 4,          /*   bit 2: cancel */
    FBL_REMOTE_JUMP_POS = 0,
    FBL_REMOTE_CONFIRM_POS = 2,
    FBL_STK_DBL_X = 8,              /* magic doubles of the stick x / y (low word at +4) */
    FBL_STK_DBL_Y = 0x10,
    FBL_R2_STICK_SCALE = 0x3758     /* r2-0x3758: f32 0.0078125 (1/128) */
};
#define FBL_I2F_BIAS_SIGNED G_FBL_I2F_BIAS_SIGNED   /* f64 2^52 + 2^31 */
/** 802BA59C PSO3_TFileBrowserList_UpdateFileSelect (374 instructions). Per-frame input handling of the file browser list
 * widget (list object at self+0x68, wait counter at self+0x64): in a card battle's remote side the actions come from the
 * remote card-grid entry (bit 1 = confirm entry, bit 2 = cancel, bit 0 = jump to folder); otherwise the local pad (repeat
 * buttons 0x10 / 0x20 = cursor up / down, 4 = confirm, 2 = back) drives the list, plays the menu sounds, and in an online
 * card battle echoes the cursor/confirm to the other side. Finally the stick scroll (pad stick values) is passed on and the
 * detail-view button (FBL_BTN_DETAIL) is tracked. Host-side: sound plays, network echoes, pad reads. */
void port_TFileBrowserList_UpdateFileSelect(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved[6];
    for (int i = 0; i < 6; i++) saved[i] = ctx->gpr[26 + i];
    const u32 sp = port_frame_enter(ctx, 0x30);
    ctx->gpr[29] = self;
#define H110_LIST g_u32(ctx, self + FBL_LIST)
    guest_call(ctx, PSO3_TFileBrowserList_ClearStickScroll, H110_LIST);                        /* ClearStickScroll */
    do {
        /* only act while the list is open */
        if (guest_call(ctx, PSO3_Object_Check4cIs4, H110_LIST) == 0) break;    /* Object_Check4cIs4 */
        if (guest_call(ctx, PSO3_TFileBrowserList_IsClosed, H110_LIST) != 0) break;    /* IsClosed */
        if (g_u32(ctx, self + PIS_PAGE_STATE) != 0) break;
        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetLocalPlayer);             /* GetLocalPlayer */
        if (player == 0) break;
        const u32 slot = ctx->gpr[31] = guest_call(ctx, PSO3_Get3CC, player);   /* PSO3_Get3CC(player) */
        const u32 pad = G_BATTLE_SEAT_TABLE + slot * FBL_PAD_SIZE;                 /* lis -0x7fb6; addi 0x2ac8 */
        if (guest_call(ctx, PSO3_Battle_IsCardBattleRemoteSide) != 0) {                    /* Battle_IsCardBattleRemoteSide */
            /* remote side of a card battle: replay the actions of the remote card-grid entry */
            const u32 entry = guest_call(ctx, PSO3_TCCMenuSeqBase_GetCardGridEntry_Thunk, self);   /* CardGridEntry_Thunk */
            if (entry == 0) break;
            const u32 flags = g_u8(ctx, entry + FBL_REMOTE_FLAGS);
            u32 handled = 0;
            if (flags & FBL_REMOTE_CONFIRM) {
                const u32 v = (u32)g_s16(ctx, entry + FBL_REMOTE_CONFIRM_POS);
                guest_call(ctx, PSO3_TFileBrowserList_SetFolderAndCursor, H110_LIST, (u32)(s32)(s16)((v >> 8) & 0xFF), v & 0xFF);   /* SetFolderAndCursor */
                guest_call(ctx, PSO3_TFileBrowserList_Confirm, H110_LIST);            /* Confirm */
                guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_CONFIRM, 0, 0, 0);     /* SE_Play */
                handled = 1;
            } else if (flags & FBL_REMOTE_CANCEL) {
                guest_call(ctx, PSO3_TFileBrowserList_Cancel, H110_LIST);            /* Cancel */
                guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_CANCEL, 0, 0, 0);
                handled = 1;
            } else if (flags & FBL_REMOTE_JUMP) {
                const u32 v = (u32)g_s16(ctx, entry + FBL_REMOTE_JUMP_POS);
                guest_call(ctx, PSO3_TFileBrowserList_SetFolderAndCursor, H110_LIST, (u32)(s32)(s16)((v >> 8) & 0xFF), v & 0xFF);
                guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_CURSOR, 0, 0, 0);
                handled = 1;
            }
            if (handled) guest_call(ctx, PSO3_TCCMenuSeqBase_GetCardGridEntryAndZero_Thunk, self, 0);     /* GetCardGridEntryAndZero_Thunk */
        } else if ((s32)g_u32(ctx, self + FBL_LOCKOUT) > 0) {
            g_w32(ctx, self + FBL_LOCKOUT, g_u32(ctx, self + FBL_LOCKOUT) - 1);   /* input lockout countdown */
        } else {
            /* local pad: read up / down / confirm / back, then act on them */
            const u32 up = ctx->gpr[30] = h110_g1_padRepeat(ctx, pad, FBL_BTN_UP);
            const u32 down = ctx->gpr[27] = h110_g1_padRepeat(ctx, pad, FBL_BTN_DOWN);
            u32 confirm = ctx->gpr[26] = h110_g1_padRepeat(ctx, pad, FBL_BTN_CONFIRM);
            u32 back = ctx->gpr[28] = h110_g1_padRepeat(ctx, pad, FBL_BTN_BACK);
            if (guest_call(ctx, PSO3_TFileBrowserList_IsBusy, H110_LIST) != 0) {     /* IsBusy */
                guest_call(ctx, PSO3_ScrollList_ResetCursorAndLayoutThunk, H110_LIST);            /* ResetCursorAndLayoutThunk */
            } else if (confirm != 0) {
                const u32 isFolder = ctx->gpr[28] = guest_call(ctx, PSO3_TFileBrowserList_IsEntryFolder, H110_LIST);
                const u32 isRandom = ctx->gpr[30] = guest_call(ctx, PSO3_TFileBrowserList_IsEntryRandom, H110_LIST);
                const u32 disabled = guest_call(ctx, PSO3_TFileBrowserList_IsEntryDisabled, H110_LIST, 0xFFFFFFFFu);
                confirm = ctx->gpr[26] = isFolder == 0 ? 1 : 0;
                if (disabled != 0) {
                    guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_INVALID, 0, 0, 0);
                    g_w32(ctx, self + FBL_LOCKOUT, FBL_LOCKOUT_FRAMES);
                } else if (isFolder != 0) {
                    guest_call(ctx, PSO3_TFileBrowserList_EnterFolder, H110_LIST);        /* EnterFolder */
                    g_w32(ctx, self + FBL_LOCKOUT, FBL_LOCKOUT_FRAMES);
                    guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_CONFIRM, 0, 0, 0);
                } else if (confirm != 0) {
                    if (isRandom != 0) guest_call(ctx, PSO3_TFileBrowserList_PickRandomEntry, H110_LIST);   /* PickRandomEntry */
                    guest_call(ctx, PSO3_TFileBrowserList_Confirm, H110_LIST);        /* Confirm */
                    guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_CONFIRM, 0, 0, 0);
                } else {
                    g_w32(ctx, self + FBL_LOCKOUT, FBL_LOCKOUT_FRAMES);
                    guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_INVALID, 0, 0, 0);
                }
                if (guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC) != 0) {            /* Battle_IsCardBattleAndLocal5BAC */
                    if (isFolder != 0) guest_call(ctx, PSO3_TFileBrowserList_SendCursorEcho, self);          /* SendCursorEcho (network) */
                    else if (confirm != 0) guest_call(ctx, PSO3_TFileBrowserList_SendConfirmEcho, self);      /* SendConfirmEcho (network) */
                }
            } else if (back != 0) {
                const u32 parent = ctx->gpr[30] = guest_call(ctx, PSO3_TFileBrowserList_GoToParentFolder, H110_LIST);   /* GoToParentFolder */
                if (parent != 0) {
                    g_w32(ctx, self + FBL_LOCKOUT, FBL_LOCKOUT_FRAMES);
                    guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_CANCEL, 0, 0, 0);
                } else {
                    guest_call(ctx, PSO3_TFileBrowserList_Cancel, H110_LIST);        /* Cancel */
                    guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_CANCEL, 0, 0, 0);
                }
                if (guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC) != 0) {
                    if (parent != 0) guest_call(ctx, PSO3_TFileBrowserList_SendCursorEcho, self);
                    else guest_call(ctx, PSO3_TCCMenuSeqBase_SendCursorEcho, self, 2, 0xFFFFFFFFu);        /* TCCMenuSeqBase_SendCursorEcho */
                }
            } else {
                u32 moved = 0;
                if (up != 0 && guest_call(ctx, PSO3_TFileBrowserList_CursorUp, H110_LIST) != 0) moved = 1;   /* CursorUp */
                if (!moved && down != 0 && guest_call(ctx, PSO3_TFileBrowserList_CursorDown, H110_LIST) != 0) moved = 1;   /* CursorDown */
                if (moved) {
                    g_w32(ctx, self + FBL_LOCKOUT, FBL_LOCKOUT_FRAMES);
                    guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_CURSOR, 0, 0, 0);
                }
                if (guest_call(ctx, PSO3_Battle_IsCardBattleAndLocal5BAC) != 0) guest_call(ctx, PSO3_TFileBrowserList_SendCursorEcho, self);
            }
        }
        /* ---- common tail: stick scroll and detail button ---- */
        u32 sx = 0, sy = 0;
        if (guest_call(ctx, PSO3_ShortCut_IsActive_Thunk) == 0) sx = (u32)g_s16(ctx, pad + FBL_PAD_STICK_X);
        ctx->gpr[26] = sx;
        if (guest_call(ctx, PSO3_ShortCut_IsActive_Thunk) == 0) sy = (u32)g_s16(ctx, pad + FBL_PAD_STICK_Y);
        {
            const u32 x1 = sx ^ I2F_SIGN_FLIP;
            g_w32(ctx, sp + FBL_STK_DBL_X + 4, x1);
            const double f2 = g_f32(ctx, GUEST_R2 - FBL_R2_STICK_SCALE);
            g_w32(ctx, sp + FBL_STK_DBL_X, I2F_MAGIC_HI);
            const double bias = read_f64(ctx, FBL_I2F_BIAS_SIGNED);            /* lis -0x7fbe; lfd 0xd70 */
            double f0 = read_f64(ctx, sp + FBL_STK_DBL_X);
            g_w32(ctx, sp + FBL_STK_DBL_Y + 4, sy ^ I2F_SIGN_FLIP);
            const double f1 = (float)((float)(f0 - bias) * f2);
            g_w32(ctx, sp + FBL_STK_DBL_Y, I2F_MAGIC_HI);
            f0 = read_f64(ctx, sp + FBL_STK_DBL_Y);
            f0 = (float)(f0 - bias);
            const double f2b = (float)(f0 * f2);
            set_fpr(ctx, 1, f1);
            set_fpr(ctx, 2, f2b);
            guest_call(ctx, PSO3_TFileBrowserList_SetStickScroll, H110_LIST);                /* SetStickScroll(list, f1 = x, f2 = y) */
        }
        u32 detail = 0;
        ctx->gpr[30] = 0;
        if (guest_call(ctx, PSO3_ShortCut_IsActive_Thunk) == 0) {
            if (guest_call(ctx, PSO3_Pad_IsPressed, pad + FBL_PAD_STATE, FBL_BTN_DETAIL) != 0) detail = 1;   /* Pad_IsPressed */
        }
        ctx->gpr[26] = detail;
        guest_call(ctx, PSO3_TFileBrowserList_SetDetailHeld, H110_LIST, detail);            /* SetDetailHeld */
        if (detail == 0) break;
        if (guest_call(ctx, PSO3_TFileBrowserList_IsEntryFile, H110_LIST, 0xFFFFFFFFu) == 0) break;   /* IsEntryFile */
        guest_call(ctx, PSO3_SE_Play_80130608, FBL_SE_DETAIL, 0, 0, 0);
    } while (0);
#undef H110_LIST
    for (int i = 0; i < 6; i++) ctx->gpr[26 + i] = saved[i];
    port_frame_leave(ctx, 0x30);
}

enum {
    CARDENTRY_GRID_A = 0x11C,   /* entry: byte grid read by Thunk12 (16 bytes per row) */
    CARDENTRY_GRID_B = 0x1C     /* entry: byte grid read by Thunk11 */
};
/** 802BB3D4 PSO3_CardList_GetEntry88_Thunk12 (20 instructions). Looks up the 88-byte entry (list r3, index r4) and
 *  returns the byte at entry + r5 + r6 * 16 + 0x11c, or 0 when there is no entry. */
void port_CardList_GetEntry88_Thunk12(CPUState* ctx) {
    const u32 list = ctx->gpr[3], index = ctx->gpr[4], r5 = ctx->gpr[5], r6 = ctx->gpr[6];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = r5; ctx->gpr[31] = r6;
    /* look up the entry; read the grid byte at (column r5, row r6) */
    const u32 entry = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk, list, index);
    if (entry == 0) {
        ctx->gpr[3] = 0;
    } else {
        ctx->gpr[0] = entry + (r6 << 4) + r5;
        ctx->gpr[3] = g_u8(ctx, entry + (r6 << 4) + r5 + CARDENTRY_GRID_A);
    }
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802BB424 PSO3_CardList_GetEntry88_Thunk11 (20 instructions). Looks up entry (r3 list, r4 index) with
 * PSO3_CardList_GetEntry88_Thunk and returns the byte at [entry + r6 * 16 + r5 + CARDENTRY_GRID_B], or 0 if there is no entry. */
void port_CardList_GetEntry88_Thunk11(CPUState* ctx) {
    const u32 list = ctx->gpr[3], index = ctx->gpr[4], a = ctx->gpr[5], b = ctx->gpr[6];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = a;
    ctx->gpr[31] = b;
    /* look up the entry; read the grid byte at (column r5, row r6) */
    const u32 entry = guest_call(ctx, PSO3_CardList_GetEntry88_Thunk, list, index);
    if (entry == 0) ctx->gpr[3] = 0;
    else ctx->gpr[3] = g_u8(ctx, entry + (b << 4) + a + CARDENTRY_GRID_B);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802CABB0 PSO3_TAmemCacheRead_Update (249 instructions). State machine (state +0x1C, 0..6) that preloads files into
 * the ARAM cache: 0 build the preload list, 1 open the next list file and start its read, 2 wait for the read, add
 * the listed sub-files and go to the next list, 3 size one cache file and open it, 4 wait for the read, post the
 * ARAM transfer (ARQPostRequest), 5 wait for the transfer and register the file in the cache table, 6 countdown then
 * delete the object. Host-side effects: ADXF file open/read/close, ARAM DMA request, memory alloc/free. */
enum {
    H110G5_AMEM_STATE = 0x1C,        /* s32 state 0..6 */
    H110G5_AMEM_FILECOUNT = 0x20,    /* s32: number of cached files (max 0x80) */
    H110G5_AMEM_ARQ = 0x28,          /* ARQ request block */
    H110G5_AMEM_NAMES = 0x4C,        /* 0x40-byte file names, indexed by r13-0x405C */
    H110G5_AMEM_CUR_HANDLE = 0x204C, /* ADXF handle of the cache file being read */
    H110G5_AMEM_CUR_BUF = 0x2050,    /* its buffer */
    H110G5_AMEM_CUR_SIZE = 0x2054,   /* its size rounded up to 32 bytes */
    H110G5_AMEM_CUR_ARAM = 0x2058,   /* its ARAM address */
    H110G5_AMEM_COUNTDOWN = 0x205C,  /* state 6 countdown */
    H110G5_AMEM_PRELOADCOUNT = 0x2060,
    H110G5_AMEM_LISTS = 0x2064,      /* pointers to preload lists, indexed by +0x2260 */
    H110G5_AMEM_LISTIDX = 0x2260,
    H110G5_AMEM_LISTBUF = 0x2264,    /* buffer holding the list file */
    H110G5_AMEM_LISTHANDLE = 0x2268  /* ADXF handle of the list file */
};
enum {
    H110G5_AMEM_ST_BUILD = 0,        /* states */
    H110G5_AMEM_ST_OPEN_LIST = 1,
    H110G5_AMEM_ST_WAIT_LIST = 2,
    H110G5_AMEM_ST_OPEN_FILE = 3,
    H110G5_AMEM_ST_WAIT_FILE = 4,
    H110G5_AMEM_ST_WAIT_ARAM = 5,
    H110G5_AMEM_ST_COUNTDOWN = 6,
    H110G5_AMEM_MAX_FILES = 0x80,
    H110G5_AMEM_NAME_SHIFT = 6,      /* file names are 0x40 bytes */
    H110G5_AMEM_NAME_SIZE = 0x40,
    H110G5_AMEM_SECTOR_SIZE = 2048,
    H110G5_AMEM_SECTOR_SHIFT = 11,
    H110G5_AMEM_CACHE_LIMIT = 0x360000, /* bytes of ARAM the cache may use */
    H110G5_AMEM_REC_SIZE = 0x48,     /* cache table record: name (0x40), ARAM address, size */
    H110G5_AMEM_REC_ARAM = 0x40,
    H110G5_AMEM_REC_SIZE_FIELD = 0x44
};
#define H110G5_AMEM_SD_FILE_INDEX (-0x405C)   /* small-data: number of files registered in the cache table */
#define H110G5_AMEM_SD_ARAM_USED (-0x4058)    /* bytes of ARAM used so far */
#define H110G5_AMEM_SD_ARAM_BASE (-0x4060)    /* ARAM address where the cache starts */
#define H110G5_AMEM_SD_ARQ_BUSY (-0x404C)     /* 1 while the ARAM transfer runs (cleared by its callback) */
#define H110G5_AMEM_TABLE G_ADXTBL         /* cache table */
/* TAmemCacheRead fields (named in readability round 3). */
enum {
    H110G5_AMEM_BUILD_ENABLE = 0x48,   /* s32 nonzero = build the preload list now (cleared in ctor) */
};

/* TAmemCacheRead preload list record fields (named in readability round 3). */
enum {
    H110G5_AMEM_LIST_NAME_COUNT = 0xC,   /* s16 number of file names in the list file */
};

void port_TAmemCacheRead_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 old[4];
    for (int i = 0; i < 4; i++) old[i] = ctx->gpr[28 + i];
    port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    const u32 state = g_u32(ctx, self + H110G5_AMEM_STATE);
    if (state <= H110G5_AMEM_ST_COUNTDOWN) {
        switch (state) {
        case H110G5_AMEM_ST_BUILD: {
            int build = 1;
            if (g_u32(ctx, self + H110G5_AMEM_BUILD_ENABLE) == 0) {
                ctx->gpr[3] = G_GAME_TURN_SE_MODE;                       /* lis -0x7fb3; addi 0x6f40 */
                if (g_u8(ctx, G_GAME_TURN_SE_MODE + 6) != 3) build = 0;
            }
            if (build) {
                guest_call(ctx, PSO3_TAmemCacheRead_BuildPreloadList, self);
                g_w32(ctx, self + H110G5_AMEM_STATE,
                      (s32)g_u32(ctx, self + H110G5_AMEM_PRELOADCOUNT) > 0 ? H110G5_AMEM_ST_OPEN_LIST : H110G5_AMEM_ST_COUNTDOWN);
            }
            break;
        }
        case H110G5_AMEM_ST_OPEN_LIST: {
            const u32 idx = g_u32(ctx, self + H110G5_AMEM_LISTIDX);
            const u32 list = g_u32(ctx, self + idx * 4 + H110G5_AMEM_LISTS);
            ctx->gpr[30] = list;
            if (list == 0) { g_w32(ctx, self + H110G5_AMEM_STATE, H110G5_AMEM_ST_OPEN_FILE); break; }
            if ((s32)g_u32(ctx, self + H110G5_AMEM_FILECOUNT) >= H110G5_AMEM_MAX_FILES) { g_w32(ctx, self + H110G5_AMEM_STATE, H110G5_AMEM_ST_OPEN_FILE); break; }
            guest_call(ctx, PSO3_TAmemCacheRead_AddFile, self, g_u32(ctx, list));
            if ((s32)g_u32(ctx, self + H110G5_AMEM_FILECOUNT) >= H110G5_AMEM_MAX_FILES) { g_w32(ctx, self + H110G5_AMEM_STATE, H110G5_AMEM_ST_OPEN_FILE); break; }
            const s32 span = g_s16(ctx, list + H110G5_AMEM_LIST_NAME_COUNT) + (g_s16(ctx, list + 0xE) + 1);
            const s32 bytes = (s32)((u32)span << H110G5_AMEM_NAME_SHIFT) + 0x7FF;
            const u32 sectors = (u32)(bytes / H110G5_AMEM_SECTOR_SIZE);                 /* srawi 11 + addze: truncating */
            ctx->gpr[29] = sectors;
            ctx->gpr[3] = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, sectors << H110G5_AMEM_SECTOR_SHIFT);
            g_w32(ctx, self + H110G5_AMEM_LISTBUF, ctx->gpr[3]);
            ctx->gpr[3] = guest_call(ctx, SDK_ADXF_Open, g_u32(ctx, list), 0);
            g_w32(ctx, self + H110G5_AMEM_LISTHANDLE, ctx->gpr[3]);
            const u32 handle = g_u32(ctx, self + H110G5_AMEM_LISTHANDLE);
            ctx->gpr[3] = handle;
            if (handle == 0) break;
            guest_call(ctx, SDK_ADXF_ReadNw, handle, sectors, g_u32(ctx, self + H110G5_AMEM_LISTBUF));
            g_w32(ctx, self + H110G5_AMEM_STATE, H110G5_AMEM_ST_WAIT_LIST);
            break;
        }
        case H110G5_AMEM_ST_WAIT_LIST: {
            if (guest_call(ctx, SDK_ADXF_GetStat, g_u32(ctx, self + H110G5_AMEM_LISTHANDLE)) != 3) break;
            const u32 idx = g_u32(ctx, self + H110G5_AMEM_LISTIDX);
            const u32 list = g_u32(ctx, self + idx * 4 + H110G5_AMEM_LISTS);
            ctx->gpr[29] = list;
            guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, self + H110G5_AMEM_LISTHANDLE));
            g_w32(ctx, self + H110G5_AMEM_LISTHANDLE, 0);
            s32 i = 0;
            ctx->gpr[28] = 0;
            u32 name = g_u32(ctx, self + H110G5_AMEM_LISTBUF) + H110G5_AMEM_NAME_SIZE;
            ctx->gpr[30] = name;
            while (i < g_s16(ctx, list + H110G5_AMEM_LIST_NAME_COUNT)) {
                guest_call(ctx, PSO3_Filename_ReplaceExt, 0, name, GUEST_R2 - 0x3598u);   /* PSO3_Filename_ReplaceExt(0, name, ext) */
                guest_call(ctx, PSO3_TAmemCacheRead_AddFile, self, name);
                i++; name += H110G5_AMEM_NAME_SIZE;
            }
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, self + H110G5_AMEM_LISTBUF));
            g_w32(ctx, self + H110G5_AMEM_LISTBUF, 0);
            const u32 oldidx = g_u32(ctx, self + H110G5_AMEM_LISTIDX);
            g_w32(ctx, self + H110G5_AMEM_LISTIDX, oldidx + 1);
            const u32 newidx = g_u32(ctx, self + H110G5_AMEM_LISTIDX);
            ctx->gpr[3] = self + newidx * 4;
            g_w32(ctx, self + H110G5_AMEM_STATE, g_u32(ctx, self + newidx * 4 + H110G5_AMEM_LISTS) != 0 ? H110G5_AMEM_ST_OPEN_LIST : H110G5_AMEM_ST_OPEN_FILE);
            break;
        }
        case H110G5_AMEM_ST_OPEN_FILE: {
            const u32 idx = g_u32(ctx, SMALL_DATA(H110G5_AMEM_SD_FILE_INDEX));
            const u32 size = guest_call(ctx, PSO3_File_GetSizeByName2, self + (idx << H110G5_AMEM_NAME_SHIFT) + H110G5_AMEM_NAMES);
            const u32 rounded = (size + 0x1F) & 0xFFFFFFE0u;
            g_w32(ctx, self + H110G5_AMEM_CUR_SIZE, rounded);
            const u32 sectors = (u32)((s32)(size + 0x7FF) / H110G5_AMEM_SECTOR_SIZE);
            ctx->gpr[28] = sectors;
            const u32 total = g_u32(ctx, SMALL_DATA(H110G5_AMEM_SD_ARAM_USED)) + g_u32(ctx, self + H110G5_AMEM_CUR_SIZE);
            ctx->gpr[3] = total;
            if ((s32)total > H110G5_AMEM_CACHE_LIMIT) { g_w32(ctx, self + H110G5_AMEM_STATE, H110G5_AMEM_ST_COUNTDOWN); break; }
            const u32 idx2 = g_u32(ctx, SMALL_DATA(H110G5_AMEM_SD_FILE_INDEX));
            ctx->gpr[3] = guest_call(ctx, SDK_ADXF_Open, self + (idx2 << H110G5_AMEM_NAME_SHIFT) + H110G5_AMEM_NAMES, 0);
            g_w32(ctx, self + H110G5_AMEM_CUR_HANDLE, ctx->gpr[3]);
            ctx->gpr[3] = guest_call(ctx, PSO3_SysAlloc2_8002C6BC, sectors << H110G5_AMEM_SECTOR_SHIFT);
            g_w32(ctx, self + H110G5_AMEM_CUR_BUF, ctx->gpr[3]);
            const u32 buf = g_u32(ctx, self + H110G5_AMEM_CUR_BUF);
            ctx->gpr[5] = buf;
            if (buf != 0) {
                guest_call(ctx, SDK_ADXF_ReadNw, g_u32(ctx, self + H110G5_AMEM_CUR_HANDLE), sectors, buf);
                g_w32(ctx, self + H110G5_AMEM_STATE, H110G5_AMEM_ST_WAIT_FILE);
            } else {
                guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, self + H110G5_AMEM_CUR_HANDLE));
                g_w32(ctx, self + H110G5_AMEM_CUR_HANDLE, 0);
            }
            break;
        }
        case H110G5_AMEM_ST_WAIT_FILE: {
            if (guest_call(ctx, SDK_ADXF_GetStat, g_u32(ctx, self + H110G5_AMEM_CUR_HANDLE)) != 3) break;
            guest_call(ctx, SDK_ADXF_Close, g_u32(ctx, self + H110G5_AMEM_CUR_HANDLE));
            g_w32(ctx, self + H110G5_AMEM_CUR_HANDLE, 0);
            const u32 base = g_u32(ctx, SMALL_DATA(H110G5_AMEM_SD_ARAM_BASE));
            const u32 used = g_u32(ctx, SMALL_DATA(H110G5_AMEM_SD_ARAM_USED));
            g_w32(ctx, self + H110G5_AMEM_CUR_ARAM, base + used);
            guest_call(ctx, SDK_DCFlushRange, g_u32(ctx, self + H110G5_AMEM_CUR_BUF), g_u32(ctx, self + H110G5_AMEM_CUR_SIZE));
            g_w32(ctx, SMALL_DATA(H110G5_AMEM_SD_ARQ_BUSY), 1);
            const u32 callback = PSO3_Global_Clear404c;                    /* lis -0x7fd3; addi -0x4f0c */
            const u32 a7 = g_u32(ctx, self + H110G5_AMEM_CUR_BUF);
            const u32 a8 = g_u32(ctx, self + H110G5_AMEM_CUR_ARAM);
            const u32 a9 = g_u32(ctx, self + H110G5_AMEM_CUR_SIZE);
            guest_call(ctx, SDK_ARQPostRequest, self + H110G5_AMEM_ARQ, 5, 0, 1, a7, a8, a9, callback);
            g_w32(ctx, self + H110G5_AMEM_STATE, H110G5_AMEM_ST_WAIT_ARAM);
            break;
        }
        case H110G5_AMEM_ST_WAIT_ARAM: {
            if (g_u32(ctx, SMALL_DATA(H110G5_AMEM_SD_ARQ_BUSY)) != 0) break;
            guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, self + H110G5_AMEM_CUR_BUF));
            g_w32(ctx, self + H110G5_AMEM_CUR_BUF, 0);
            const u32 table = H110G5_AMEM_TABLE;                        /* lis -0x7fb1; addi 0x3978 */
            u32 idx = g_u32(ctx, SMALL_DATA(H110G5_AMEM_SD_FILE_INDEX));
            const u32 rec = table + idx * H110G5_AMEM_REC_SIZE;
            ctx->gpr[28] = rec;
            guest_call(ctx, SDK_strncpy, rec, self + (idx << H110G5_AMEM_NAME_SHIFT) + H110G5_AMEM_NAMES, H110G5_AMEM_NAME_SIZE);   /* strncpy(rec, name, 0x40) */
            const u32 aram = g_u32(ctx, self + H110G5_AMEM_CUR_ARAM);
            idx = g_u32(ctx, SMALL_DATA(H110G5_AMEM_SD_FILE_INDEX));
            g_w32(ctx, rec + H110G5_AMEM_REC_ARAM, aram);
            const u32 next = idx + 1;
            const u32 used = g_u32(ctx, SMALL_DATA(H110G5_AMEM_SD_ARAM_USED));
            ctx->gpr[3] = used;
            g_w32(ctx, rec + H110G5_AMEM_REC_SIZE_FIELD, g_u32(ctx, self + H110G5_AMEM_CUR_SIZE));
            g_w32(ctx, SMALL_DATA(H110G5_AMEM_SD_FILE_INDEX), next);
            g_w32(ctx, SMALL_DATA(H110G5_AMEM_SD_ARAM_USED), used + g_u32(ctx, self + H110G5_AMEM_CUR_SIZE));
            g_w32(ctx, self + H110G5_AMEM_STATE, (s32)next < g_s32(ctx, self + H110G5_AMEM_FILECOUNT) ? H110G5_AMEM_ST_OPEN_FILE : H110G5_AMEM_ST_COUNTDOWN);
            break;
        }
        case H110G5_AMEM_ST_COUNTDOWN: {
            const u32 left = g_u32(ctx, self + H110G5_AMEM_COUNTDOWN) - 1;
            g_w32(ctx, self + H110G5_AMEM_COUNTDOWN, left);
            if ((s32)left <= 0) guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
            break;
        }
        }
    }
    for (int i = 0; i < 4; i++) ctx->gpr[28 + i] = old[i];
    port_frame_leave(ctx, 0x20);
}

enum {
    GFLAG_COUNT = 0xB4,    /* valid flag numbers are 0 .. 0xB3 */
    GFLAG_BASE = 0x17D4    /* number of the first of these flags in the global flag space */
};
/** 802CB3EC PSO3_GlobalFlag_TestBool_Thunk (15 instructions). Tests global flag number r3 + GFLAG_BASE for flag
 *  numbers 0..0xB3; anything else gives 0. Returns the 0/1 result. */
void port_GlobalFlag_TestBool_Thunk(CPUState* ctx) {
    const s32 n = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* out-of-range numbers give 0, others test the global flag */
    if (n < 0 || n >= GFLAG_COUNT) ctx->gpr[3] = 0;
    else guest_call(ctx, PSO3_GlobalFlag_TestBool, (u32)n + GFLAG_BASE);                          /* GlobalFlag_TestBool */
    port_frame_leave(ctx, 0x10);
}

enum {
    WENTRY_FLAGS = 2,           /* u16 flags rebuilt from the request bits */
    WENTRY_REQ_FLAG1 = 1,       /* request bits (r5) */
    WENTRY_REQ_BIT1 = 2,
    WENTRY_REQ_BIT2 = 4,
    WENTRY_REQ_BIT3 = 8,
    WENTRY_FLAG_4 = 4,          /* flag bits set for request bits 1..3 */
    WENTRY_FLAG_8 = 8,
    WENTRY_FLAG_10 = 0x10
};
/** 802F7400 PSO3_WEntry_SetFlag1_Thunk (34 instructions). Rebuilds the half-word flags at obj + WENTRY_FLAGS (r4) from the
 *  bit set r5: clears them, then bit 0 -> WEntry_SetFlag1, bit 1 -> 0x4, bit 2 -> 0x8, bit 3 -> 0x10. r3 is the
 *  callee's result if bit 0 was set, else 0. */
void port_WEntry_SetFlag1_Thunk(CPUState* ctx) {
    const u32 obj = ctx->gpr[4], bits = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = obj;
    ctx->gpr[31] = bits;
    guest_call(ctx, PSO3_Object_Clear2BitsA, obj);                                           /* Object_Clear2BitsA */
    ctx->gpr[3] = 0;
    /* rebuild the flag halfword from the request bits */
    g_w16(ctx, obj + WENTRY_FLAGS, 0);
    if (bits & WENTRY_REQ_FLAG1) guest_call(ctx, PSO3_WEntry_SetFlag1, obj);                             /* WEntry_SetFlag1 */
    if (bits & WENTRY_REQ_BIT1) g_w16(ctx, obj + WENTRY_FLAGS, g_u16(ctx, obj + WENTRY_FLAGS) | WENTRY_FLAG_4);
    if (bits & WENTRY_REQ_BIT2) g_w16(ctx, obj + WENTRY_FLAGS, g_u16(ctx, obj + WENTRY_FLAGS) | WENTRY_FLAG_8);
    if (bits & WENTRY_REQ_BIT3) g_w16(ctx, obj + WENTRY_FLAGS, g_u16(ctx, obj + WENTRY_FLAGS) | WENTRY_FLAG_10);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802F96EC PSO3_Table8046d298_Get8AndObjA8 (14 instructions). Fetches table entry 0 (PSO3_Table8046d298_Get8(0)) and
 * returns that object's field +0xA8 (PSO3_Obj_GetA8), or 0 if the entry is empty. */
void port_Table8046d298_Get8AndObjA8(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* entry 0 of the table; its object answers with field +0xA8 (r3), or 0 when empty */
    const u32 obj = guest_call(ctx, PSO3_Table8046d298_Get8, 0);
    if (obj != 0) guest_call(ctx, PSO3_Obj_GetA8, obj);
    else ctx->gpr[3] = 0;
    port_frame_leave(ctx, 0x10);
}
