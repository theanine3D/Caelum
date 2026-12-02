/* Hot-function batch132 (2026-11-28 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch132.md). */
#include "port.h"
static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* The lobby fish (TObjFish): the 2^52 + 2^31 int-to-float bias, the angle scale and the per-type animation tables. */
#define FISH_BIAS_HI        0x43300000u   /* high word of the int-to-float bias double (low word 0x80000000) */
#define FISH_INT_BIAS       G_FISH_INT_BIAS   /* f64 0x4330000080000000 = 2^52 + 2^31: subtracted after the int-to-float idiom */
#define FISH_RAD_TO_ANGLE   G_FISH_RAD_TO_ANGLE   /* f64 10430.378 = 65536 / 2pi: radians -> 16-bit angle units */
#define FISH_ANIM_STEP_TBL  G_FISH_ANIM_STEP_TBL   /* f32 [lobby set][3 fish types]: animation phase step per frame (1.0 .. 0.4) */
#define FISH_ANIM_LIMIT_TBL G_FISH_ANIM_LIMIT_TBL   /* f32 [lobby set][3 fish types]: animation phase wraps at this value (30.0, 5.0, 20.0 ..) */

/* float constants of the fish code, as offsets below the constant pool (GUEST_R2 - x) */
enum {
    FISH_R2_400 = 0x54A0,           /* f32 400.0: visibility distance argument 1 */
    FISH_R2_200 = 0x549C,           /* f32 200.0: visibility distance argument 2 / random timer scale */
    FISH_R2_0_2 = 0x5498,           /* f32 0.2: turn smoothing factor of the draw code */
    FISH_R2_DAMP_Y = 0x5494,        /* f32 0.85: vertical velocity damping */
    FISH_R2_BUOYANCY = 0x5490,      /* f32 1e-5: tiny value added to the vertical velocity before damping */
    FISH_R2_DAMP_XZ = 0x548C,       /* f32 0.98: horizontal velocity damping */
    FISH_R2_GOAL_NEAR_SQ = 0x5488,  /* f32 10000.0: squared distance (100) at which a goal counts as reached / far */
    FISH_R2_AVOID_SQ = 0x5484,      /* f32 900.0: squared distance (30) within which a fish avoids the other object */
    FISH_R2_0_5 = 0x5480,           /* f32 0.5 */
    FISH_R2_RAND_SCALE = 0x547C,    /* f32 3.0517578125e-05 = 2^-15: scales rand() to 0..1 */
    FISH_R2_0_9 = 0x5478,           /* f32 0.9: swim speed */
    FISH_R2_STILL_SQ = 0x5474,      /* f32 0.0009: squared speed below which a fish counts as still */
    FISH_R2_2_0 = 0x5470,           /* f32 2.0 */
    FISH_R2_6_67 = 0x546C,          /* f32 6.667: random chance limit of an extra velocity kick */
    FISH_R2_KICK = 0x5468,          /* f32 0.02: size of a random velocity kick */
    FISH_R2_ZERO = 0x5464,          /* f32 0.0 */
    FISH_R2_YAW_EASE = 0x5460,      /* f32 0.12: how fast the yaw follows the wanted yaw */
    FISH_R2_HEADING_EASE = 0x545C   /* f32 0.8: how fast the heading follows the goal direction */
};

/* one fish record (0x44 bytes): */
enum {
    H132_G1_POS = 0x00,        /* float x,y,z position (relative to the school origin at owner+0x38) */
    H132_G1_GOAL = 0x0C,       /* float x,y,z swim target */
    H132_G1_VEL = 0x18,        /* float x,y,z velocity */
    H132_G1_HEADING = 0x24,    /* s32 heading offset */
    H132_G1_PHASE = 0x28,      /* float animation phase */
    H132_G1_YAW = 0x2C,        /* s16 current yaw */
    H132_G1_YAW_GOAL = 0x2E,   /* s16 yaw wanted */
    H132_G1_TYPE = 0x30,       /* s16 animation type (0..2 use per-type tables) */
    H132_G1_TIMER = 0x32,      /* s16 countdown until the next course change */
    H132_G1_CLEARED = 0x34,    /* u32 flag, cleared every update */
    H132_G1_MODE = 0x38        /* s32 1 = chasing the goal */
};
/* ---- 8019A020 PSO3_TPlayerFootStamp_Ctor: per player-class foot-stamp tables ---- */
enum {
    H132_G2_FOOT_TBL_K   = G_H132_G2_FOOT_TBL_K,   /* lis -0x7fbf; addi 0x1b60: (height offset, height scale) pairs per class */
    H132_G2_FOOT_TBL_RGB = G_H132_G2_FOOT_TBL_RGB,   /* lis -0x7fbf; addi 0x1ad0: three floats per class (f31,f30,f29 scale) */
    H132_G2_FOOT_BIAS    = 0x80411BD8u    /* lis -0x7fbf; 0x1bd8: the int-to-float bias double 0x4330000080000000 */
};

#define H132_G1_R2F(off) g_f32(ctx, GUEST_R2 + (u32)(s32)(off))     /* lfs fN, off(r2) */

/* one row per player class id 0..11 (anything else uses row 0): foot kind (SetFootKind arg), offset into the K table
 * (pair start) and offset into the RGB table (triple start) - read from the jump table at 0x80466910 */
static const struct { u8 kind; u8 koff; u8 toff; } h132_g2_foot_rows[12] = {
    {0, 0x00, 0x00}, /* 0: 8019A4D0 (also the default) */
    {0, 0x08, 0x0C}, /* 1: 8019A160 */
    {1, 0x10, 0x18}, /* 2: 8019A1B0 */
    {0, 0x20, 0x30}, /* 3: 8019A250 */
    {1, 0x30, 0x48}, /* 4: 8019A2F0 */
    {1, 0x38, 0x54}, /* 5: 8019A340 */
    {0, 0x48, 0x6C}, /* 6: 8019A3E0 */
    {0, 0x50, 0x78}, /* 7: 8019A430 */
    {0, 0x58, 0x84}, /* 8: 8019A480 */
    {1, 0x18, 0x24}, /* 9: 8019A200 */
    {0, 0x40, 0x60}, /* 10: 8019A390 */
    {0, 0x28, 0x3C}, /* 11: 8019A2A0 */
};

/* helper from draft 1 */
/** fmadds (sub = 0: a*b + add) / fmsubs (sub = 1: a*b - add), rounded once to single. */
static float h132_g1_fma(CPUState* ctx, float a, float b, float add, int sub) {
    double value;
    if (ppc_fma(ctx, a, b, add, true, sub != 0, false, &value)) return (float)value;
    return (float)((double)a * (double)b + (sub ? -(double)add : (double)add));
}

/** rand() through the int-to-float idiom: stores (rand ^ 0x80000000) at hi_off + 4 and 0x43300000 at hi_off of the frame,
 * returns (float)(that double - bias at 0x80408660), i.e. the random number as a float. */
static float h132_g1_rand_f(CPUState* ctx, u32 sp, u32 hi_off) {
    const u32 r = guest_call(ctx, SDK_rand);                                /* rand() */
    g_w32(ctx, sp + hi_off + 4, r ^ 0x80000000u);
    g_w32(ctx, sp + hi_off, FISH_BIAS_HI);
    return (float)(read_f64(ctx, sp + hi_off) - read_f64(ctx, FISH_INT_BIAS));         /* lis -0x7fbf; lfd -0x79a0 */
}

/** fctiwz + stfd at `at`: writes the converted word pair and returns the low word (what the original reloads with lwz). */
static u32 h132_g1_fctiwz_store(CPUState* ctx, double v, u32 at) {
    union { double d; u64 u; } x = { v };
    u64 bits;
    if (ppc_fctiw(ctx, v, true, &bits)) x.u = bits;
    g_w32(ctx, at, (u32)(x.u >> 32));
    g_w32(ctx, at + 4, (u32)x.u);
    return (u32)x.u;
}

/** random velocity kick of one axis: v = a1 * ([a2 *] (c547C * rnd - c5480)) + v. */
static void h132_g1_kick(CPUState* ctx, u32 addr, float rnd, int scale_a2, float a1) {
    float m = h132_g1_fma(ctx, H132_G1_R2F(-FISH_R2_RAND_SCALE), rnd, H132_G1_R2F(-FISH_R2_0_5), 1);
    if (scale_a2) m = (float)(H132_G1_R2F(-FISH_R2_2_0) * m);
    write_f32(ctx, addr, h132_g1_fma(ctx, a1, m, g_f32(ctx, addr), 0));
}

/** the reload after psq_l qr0 / lfd: f64 slot = the saved double, paired slot = the saved single (denormals flushed). */
static void h132_g1_restore_fpr(CPUState* ctx, unsigned r, double fpr, double ps1) {
    union { float f; u32 u; } s = { (float)ps1 };
    if ((s.u & 0x7F800000u) == 0 && (s.u & 0x007FFFFFu) != 0) s.u = 0;
    ctx->fpr[r] = fpr;
    ctx->ps1[r] = s.f;
}


/* helper from draft 2 */
/* fmadds/fnmsubs through the recompiler's fused multiply-add; fall back to the host formula if it declines */
static f64 h132_g2_fma(CPUState* ctx, f64 a, f64 c, f64 b, bool sub, bool neg) {
    f64 r = 0;
    if (!ppc_fma(ctx, a, c, b, true, sub, neg, &r)) {
        f64 t = sub ? a * c - b : a * c + b;
        r = (f64)(f32)(neg ? -t : t);
    }
    return r;
}

/* TPlayerFootStamp object (0xC4 bytes): the decal is a quad of 4 vertices (0x18 bytes each: position floats, u, v, colour) */
enum {
    FOOTSTAMP_SIZE = 0xC4,
    FOOTSTAMP_VTABLE = 0x18,
    FOOTSTAMP_VERTS = 0x1C,           /* 4 vertices, 0x18 bytes apart */
    FOOTSTAMP_VERT_SIZE = 0x18,
    FOOTSTAMP_VERT_COLOUR = 0x14,     /* u32 colour inside one vertex (position floats at +0, u at +0xC, v at +0x10) */
    FOOTSTAMP_VERT0_U = 0x28, FOOTSTAMP_VERT0_V = 0x2C, FOOTSTAMP_VERT0_COLOUR = 0x30,
    FOOTSTAMP_VERT1_U = 0x40, FOOTSTAMP_VERT1_V = 0x44, FOOTSTAMP_VERT1_COLOUR = 0x48,
    FOOTSTAMP_VERT2_U = 0x58, FOOTSTAMP_VERT2_V = 0x5C, FOOTSTAMP_VERT2_COLOUR = 0x60,
    FOOTSTAMP_VERT3_U = 0x70, FOOTSTAMP_VERT3_V = 0x74, FOOTSTAMP_VERT3_COLOUR = 0x78,
    FOOTSTAMP_POS = 0x7C,             /* float x,y,z: where the decal lies */
    FOOTSTAMP_OFFSETS = 0x88,         /* float[4][3]: the corner offsets from the position (0xC bytes each) */
    FOOTSTAMP_OFFSET_SIZE = 0xC,
    FOOTSTAMP_COLOUR = 0xB8,          /* u32 base colour (alpha fades it out) */
    FOOTSTAMP_VARIANT = 0xBC,         /* s16: 0 = normal, 1 = turned half a circle */
    FOOTSTAMP_LIFE = 0xC0,            /* s32 frames left */
    FOOTSTAMP_LIFE_FRAMES = 0x96,     /* 150 frames of life */
    FOOTSTAMP_FADE_FRAMES = 0x40,     /* the colour fades during the last 64 frames */
    FOOTSTAMP_OWNER_HEIGHT = 0xD48,   /* float at owner + 0xD48: the owner's height, picks the stamp scale */
    FOOTSTAMP_PITCH_MIN = 0x2000,     /* floor slope range (16-bit angle units: 45 .. 135 degrees) the decal accepts */
    FOOTSTAMP_PITCH_MAX = 0x6000,
    STK_FOOTSTAMP_PITCH = 0x08,       /* AngleAndDistB out: pitch */
    STK_FOOTSTAMP_YAW = 0x0C,         /* AngleAndDistB out: yaw */
    STK_FOOTSTAMP_VEC_A = 0x10,       /* float[3] scratch vector (rotated by MTXMultVecArraySR) */
    STK_FOOTSTAMP_VEC_B = 0x1C,       /* float[3] second scratch vector */
    STK_FOOTSTAMP_RAND_HI = 0x28,     /* int-to-float scratch double: high word */
    STK_FOOTSTAMP_RAND_LO = 0x2C,     /*   and low word */
    FOOT_R2_TWO = 0x5258,             /* f32 2.0: decal size factor */
    FOOT_R2_RAND_SCALE = 0x525C,      /* f32 2^-15: scales rand() to 0..1 */
    FOOT_R2_HALF = 0x5260,            /* f32 0.5 */
    FOOT_R2_RAY_LIFT = 0x5264,        /* f32 5.0: the floor ray starts this far above the position */
    FOOT_R2_ZERO = 0x5268,            /* f32 0.0 */
    FOOT_R2_ONE = 0x526C              /* f32 1.0 */
};

/* body of the footstamp constructor; the caller owns the stack frame (sp) and the callee-saved registers */
static void h132_g2_footstamp_body(CPUState* ctx, u32 sp) {
    const u32 self = ctx->gpr[3], owner = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    /* the frame owner (Ctor) saves r28-r31 / f29-f31; the callee-saved registers hold the arguments */
    ctx->gpr[31] = owner; ctx->gpr[30] = self; ctx->gpr[29] = arg5; ctx->gpr[28] = arg6;

    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, g_u32(ctx, G_GAME_OBJ_ROOT_C));       /* TObject_Ctor(self, parent) */
    g_w32(ctx, self + FOOTSTAMP_VTABLE, VTABLE_TPlayerFootStamp);                                  /* lis -0x7fba; addi 0x68f8: vtable */
    g_w32(ctx, self + 0x00, g_u32(ctx, G_CLASSNAME_TPLAYERFOOTSTAMP));

    /* the decal colour depends on the scene (floor tint: darker in dark scenes) */
    const s32 scene = (s32)guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0);                   /* Scene_GetCurrentSub */
    u32 colour;
    if (scene == 0x1C) colour = 0xFF001923u;                               /* lis -0x100; addi 0x1923 */
    else if (scene > 0x1C) colour = scene >= 0x1E ? 0xFF282828u : 0xFF050300u; /* lis -0xd8;addi 0x2828 / lis -0xfb;addi 0x300 */
    else colour = scene >= 0x1B ? 0xFF402A20u : 0xFF282828u;               /* lis -0xc0; addi 0x2a20 */
    g_w32(ctx, self + FOOTSTAMP_COLOUR, colour);
    g_w16(ctx, self + FOOTSTAMP_VARIANT, arg5);

    /* a normal stamp (arg6 == 0) needs a valid owner id; k31/k30/k29 (f31/f30/f29) are the RGB table scales */
    f32 k31 = 0, k30 = 0, k29 = 0;                       /* f31, f30, f29 */
    if (arg6 == 0) {
        const u32 id = guest_call(ctx, PSO3_TObjFieldBase_GetU16_1C_8000F0E0, owner);                /* TObjFieldBase_GetU16_1C */
        if ((id & 0xFFFF) >= 4) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);                            /* MarkForDelete */
            ctx->gpr[3] = self;
            return;
        }
    }
    if (arg6 != 0) {
        guest_call(ctx, PSO3_TPlayerFootStamp_SetFootKind, self, 0);                             /* SetFootKind(self, 0) */
        const f32 one = g_f32(ctx, GUEST_R2 - FOOT_R2_ONE);
        k31 = g_f32(ctx, H132_G2_FOOT_TBL_RGB + 0x0C) * one;
        k30 = g_f32(ctx, H132_G2_FOOT_TBL_RGB + 0x10) * one;
        k29 = g_f32(ctx, H132_G2_FOOT_TBL_RGB + 0x14) * one;
    } else {
        const u32 cls = (u32)(s32)(s8)guest_call(ctx, PSO3_TObjPlayer_GetClassId, owner); /* TObjPlayer_GetClassId: extsb */
        const u32 row = cls > 11 ? 0 : cls;
        guest_call(ctx, PSO3_TPlayerFootStamp_SetFootKind, self, h132_g2_foot_rows[row].kind);   /* SetFootKind(self, kind) */
        const u32 ko = H132_G2_FOOT_TBL_K + h132_g2_foot_rows[row].koff;
        const u32 to = H132_G2_FOOT_TBL_RGB + h132_g2_foot_rows[row].toff;
        const f32 height = g_f32(ctx, owner + FOOTSTAMP_OWNER_HEIGHT);
        const f32 diff = (f32)(height - g_f32(ctx, ko));
        const f32 scale = (f32)h132_g2_fma(ctx, g_f32(ctx, ko + 4), diff, g_f32(ctx, GUEST_R2 - FOOT_R2_ONE), false, false);
        k31 = g_f32(ctx, to + 0) * scale;
        k30 = g_f32(ctx, to + 4) * scale;
        k29 = g_f32(ctx, to + 8) * scale;
    }
    set_fpr(ctx, 31, k31); set_fpr(ctx, 30, k30); set_fpr(ctx, 29, k29);

    /* the four corner records (colour word at +8, floats before it) */
    const f32 c0 = g_f32(ctx, GUEST_R2 - FOOT_R2_ZERO), c1 = g_f32(ctx, GUEST_R2 - FOOT_R2_ONE);
    const u32 col = g_u32(ctx, self + FOOTSTAMP_COLOUR);
    write_f32(ctx, self + FOOTSTAMP_VERT0_U, c0); write_f32(ctx, self + FOOTSTAMP_VERT0_V, c0); g_w32(ctx, self + FOOTSTAMP_VERT0_COLOUR, col);
    write_f32(ctx, self + FOOTSTAMP_VERT1_U, c0); write_f32(ctx, self + FOOTSTAMP_VERT1_V, c1); g_w32(ctx, self + FOOTSTAMP_VERT1_COLOUR, g_u32(ctx, self + FOOTSTAMP_COLOUR));
    write_f32(ctx, self + FOOTSTAMP_VERT2_U, c1); write_f32(ctx, self + FOOTSTAMP_VERT2_V, c0); g_w32(ctx, self + FOOTSTAMP_VERT2_COLOUR, g_u32(ctx, self + FOOTSTAMP_COLOUR));
    write_f32(ctx, self + FOOTSTAMP_VERT3_U, c1); write_f32(ctx, self + FOOTSTAMP_VERT3_V, c1); g_w32(ctx, self + FOOTSTAMP_VERT3_COLOUR, g_u32(ctx, self + FOOTSTAMP_COLOUR));
    set_fpr(ctx, 1, c0);

    /* put the decal on the floor under the owner: copy its position, lift it, ray-test downwards */
    const u32 stamp = guest_call(ctx, PSO3_TPlayerFootStamp_GetPtr_5C, owner);                 /* GetPtr_5C(owner) = owner + 0x5C */
    ctx->gpr[29] = stamp;
    const u32 pos = guest_call(ctx, PSO3_TObjFieldBase_GetPosPtr, owner);                   /* TObjFieldBase_GetPosPtr */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + FOOTSTAMP_POS, pos);                        /* Vec3_Copy(self+0x7C, pos) */
    const f32 y0 = g_f32(ctx, self + FOOTSTAMP_POS + 4);
    set_fpr(ctx, 1, y0);
    write_f32(ctx, self + FOOTSTAMP_POS + 4, (f32)(y0 + g_f32(ctx, GUEST_R2 - FOOT_R2_RAY_LIFT)));
    const u32 hit = guest_call(ctx, PSO3_csnVecterUnder, self + FOOTSTAMP_POS, 0x16EF);     /* csnVecterUnder */
    ctx->gpr[31] = hit;
    if (!hit) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        ctx->gpr[3] = self;
        return;
    }
    /* turn the decal to the owner's angle (stamp + 4), half a circle for variant 1, and slide it by a random amount */
    s32 ang = (s16)g_u32(ctx, stamp + 4);                                  /* extsh */
    ctx->gpr[28] = (u32)ang;
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + FOOTSTAMP_POS, g_u32(ctx, hit + 4));        /* Vec3_Copy(self+0x7C, hit->pos) */
    const u32 rnd = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + STK_FOOTSTAMP_RAND_LO, rnd ^ 0x80000000u);
    g_w32(ctx, sp + STK_FOOTSTAMP_RAND_HI, FISH_BIAS_HI);
    {
        const f32 span = g_f32(ctx, GUEST_R2 - FOOT_R2_RAND_SCALE), base = g_f32(ctx, GUEST_R2 - FOOT_R2_HALF);
        const f32 r = (f32)(read_f64(ctx, sp + STK_FOOTSTAMP_RAND_HI) - read_f64(ctx, H132_G2_FOOT_BIAS));   /* int -> float, bias kept as double */
        const f32 s = (f32)(span * r);
        const f32 off = (f32)h132_g2_fma(ctx, base, s, base, false, false);
        write_f32(ctx, self + FOOTSTAMP_POS + 4, (f32)(g_f32(ctx, self + FOOTSTAMP_POS + 4) + off));
    }
    const s32 variant = (s16)g_u16(ctx, self + FOOTSTAMP_VARIANT);
    if (variant != 0) {
        if (variant == 1) ang += 0x8000;                                   /* addis 1; addi -0x8000 */
        else {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
            ctx->gpr[3] = self;
            return;
        }
    }
    ang = (s16)ang;
    ctx->gpr[28] = (u32)ang;
    /* move the position along the angle: x += scale * cos, z -= scale * sin */
    guest_call(ctx, PSO3_Nj_Cos_8038479C, (u32)ang);                                /* Nj_Cos */
    {
        const f32 x = (f32)h132_g2_fma(ctx, ctx->fpr[29], ctx->fpr[1], g_f32(ctx, self + FOOTSTAMP_POS), false, false);
        write_f32(ctx, self + FOOTSTAMP_POS, x);
    }
    guest_call(ctx, PSO3_Nj_Sin_80384780, (u32)ang);                                /* Nj_Sin */
    {
        const f32 z = (f32)h132_g2_fma(ctx, ctx->fpr[29], ctx->fpr[1], g_f32(ctx, self + FOOTSTAMP_POS + 8), true, true);  /* fnmsubs */
        write_f32(ctx, self + FOOTSTAMP_POS + 8, z);
    }
    {
        const f32 z0 = g_f32(ctx, GUEST_R2 - FOOT_R2_ZERO), o = g_f32(ctx, GUEST_R2 - FOOT_R2_ONE);
        write_f32(ctx, sp + STK_FOOTSTAMP_VEC_A, z0); write_f32(ctx, sp + STK_FOOTSTAMP_VEC_A + 4, z0); write_f32(ctx, sp + STK_FOOTSTAMP_VEC_A + 8, o);
        write_f32(ctx, sp + STK_FOOTSTAMP_VEC_B, z0); write_f32(ctx, sp + STK_FOOTSTAMP_VEC_B + 4, o);  write_f32(ctx, sp + STK_FOOTSTAMP_VEC_B + 8, z0);
    }
    /* the floor normal gives the slope of the decal; reject floors that are too steep or too flat */
    guest_call(ctx, PSO3_AngleAndDistB, g_u32(ctx, hit + 4) + 0x0C, sp + STK_FOOTSTAMP_YAW, sp + STK_FOOTSTAMP_PITCH);  /* AngleAndDistB(pos, &a, &b) */
    const s32 pitch = g_s32(ctx, sp + STK_FOOTSTAMP_PITCH);
    if (pitch < FOOTSTAMP_PITCH_MIN || pitch > FOOTSTAMP_PITCH_MAX) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        ctx->gpr[3] = self;
        return;
    }
    /* rotate the unit quad axes by the owner angle and the slope, then scale them into the 4 corner offsets */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                                          /* Nj_PushMatrix */
    guest_call(ctx, PSO3_Nj_UnitMatrix_80387358, 0);                                       /* Nj_UnitMatrix(current) */
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, stamp + 4));                /* Nj_RotateY */
    guest_call(ctx, PSO3_Nj_RotateZ_80387920, 0, g_u32(ctx, sp + STK_FOOTSTAMP_PITCH));                   /* Nj_RotateZ */
    guest_call(ctx, 0x80387464u, 0, sp + STK_FOOTSTAMP_VEC_A, sp + STK_FOOTSTAMP_VEC_A, 2);              /* MTXMultVecArraySR(current, v, v, 2) */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                          /* Nj_PopMatrix */

    const f32 sc = g_f32(ctx, GUEST_R2 - FOOT_R2_TWO);
    const f32 a = g_f32(ctx, sp + STK_FOOTSTAMP_VEC_B), b = g_f32(ctx, sp + STK_FOOTSTAMP_VEC_B + 4), c = g_f32(ctx, sp + STK_FOOTSTAMP_VEC_B + 8);
    const f32 negA = -a;
    const f32 p30 = (f32)(k30 * sc), p31 = (f32)(k31 * sc);
    set_fpr(ctx, 30, p30); set_fpr(ctx, 31, p31);
    const f32 vx = g_f32(ctx, sp + STK_FOOTSTAMP_VEC_A), vy = g_f32(ctx, sp + STK_FOOTSTAMP_VEC_A + 4), vz = g_f32(ctx, sp + STK_FOOTSTAMP_VEC_A + 8);
    const f32 t3 = (f32)(a * p30), t4 = (f32)(b * p30), t5 = (f32)(vy * p31);
    const f32 o1 = (f32)h132_g2_fma(ctx, vx, p31, t3, false, false);
    const f32 t7 = (f32)(c * p30), t6 = (f32)(vz * p31), t8 = (f32)(vx * p31);
    write_f32(ctx, self + FOOTSTAMP_OFFSETS, o1);
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 4, (f32)(t4 + t5));
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 8, (f32)(t7 + t6));
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 12, (f32)(t3 - t8));
    const f32 u9 = (f32)(negA * p30), u10 = (f32)((-b) * p30), u11 = (f32)((-c) * p30);
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 16, (f32)(t4 - t5));
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 20, (f32)(t7 - t6));
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 24, (f32)(u9 + t8));
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 28, (f32)(u10 + t5));
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 32, (f32)(u11 + t6));
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 36, (f32)(u9 - t8));
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 40, (f32)(u10 - t5));
    write_f32(ctx, self + FOOTSTAMP_OFFSETS + 44, (f32)(u11 - t6));
    set_fpr(ctx, 1, (f32)(u10 - t5));                                        /* last f1 of the original */
    g_w32(ctx, self + FOOTSTAMP_LIFE, FOOTSTAMP_LIFE_FRAMES);
    ctx->gpr[3] = self;
}

/* TObjFish (the school object): fields */
enum {
    FISHSCHOOL_VTABLE = 0x18,
    FISHSCHOOL_VT_VISIBLE = 0x28,     /* vtable slot: is the school visible at this distance (f1 / f2 from the pool) */
    FIELDOBJ_POS_X = 0x38,            /* field object: f32 position x (y, z follow) */
    FISHSCHOOL_POS = 0x38,            /* float x,y,z: origin of the school */
    FISHSCHOOL_YAW = 0x60,            /* s16: heading of the school */
    FISHSCHOOL_BOUNDS = 0x68,         /* float x,y,z: the fish bounce at +-bound around the origin */
    FISHSCHOOL_COUNT = 0x94,          /* u32: number of fish */
    FISHSCHOOL_FRAME = 0x98,          /* u32: frame counter (staggers the per-fish work) */
    FISHSCHOOL_FISH = 0xA0,           /* -> the fish records */
    FISH_RECORD_SIZE = 0x44,
    FISH_CAM_POS = 0x178,             /* float x,y,z in the camera object (G_GAME_CAMERA_OBJ) */
    FISH_QUARTER_TURN = 0x4000,       /* a quarter of the 16-bit angle circle */
    FISH_LOBBY_SCENE = 0x1C,          /* scene id of the lobby (the fish are drawn as plain objects there) */
    FISH_MODEL_BANK = -0x4E50,        /* r13 word: -> the fish model bank (model / texture list / motion per type) */
    STK_FISHDRAW_TURN = 0x08,         /* s16: turn angle wrapped into +-0x4000 */
    STK_FISHDRAW_WORD_HI = 0x10,      /* int-to-float / fctiwz scratch double: high word */
    STK_FISHDRAW_WORD_LO = 0x14       /*   and low word */
};

/* helper from draft 3 */
/* restore of f26..f31 as the epilogue's psq_l + lfd do it: ps0 exact, ps1 through a single (denormal -> 0) */
static void h132_g3_frestore(CPUState* c, unsigned r, double scalar, double paired) {
    union { float f; u32 u; } p = { (float)paired };
    if (!(p.u & 0x7F800000u) && (p.u & 0x7FFFFFu)) p.u = 0;
    c->fpr[r] = scalar;
    c->ps1[r] = p.f;
}

/* Draws the fish of one TObjFish; the part of 80190AC0 between the prologue and the epilogue (early exits `return`). */
static void h132_g3_fish_body(CPUState* ctx, u32 self, u32 sp) {
    /* nothing is drawn while the draw-line control is active */
    if (guest_call(ctx, PSO3_TAdDrawLineCtrl_GetInstance) == 1) return;
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - FISH_R2_400));
    const u32 vtable = g_u32(ctx, self + FISHSCHOOL_VTABLE);
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - FISH_R2_200));
    const u32 method = g_u32(ctx, vtable + FISHSCHOOL_VT_VISIBLE);
    ctx->gpr[12] = method; ctx->ctr = method;
    if (!guest_call(ctx, method, self)) return;                        /* virtual: is it visible at this distance */
    if (g_u32(ctx, self + FISHSCHOOL_FISH) == 0) return;                          /* no fish array */
    if (!guest_call(ctx, PSO3_TObjFish_UpdateVisibility, self)) return;

    /* set up the school: matrix at the school origin, rotated by the school yaw */
    ctx->gpr[31] = g_u32(ctx, self + FISHSCHOOL_FISH);                            /* the fish records (0x44 bytes each) */
    ctx->gpr[30] = g_u32(ctx, self + FISHSCHOOL_COUNT);                            /* their count */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_TranslateV_80387300, 0, self + FISHSCHOOL_POS);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, self + FISHSCHOOL_YAW));

    const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    if (cam) {                                                         /* camera - object offset (f31, f28, f27) */
        set_fpr(ctx, 1, g_f32(ctx, cam + FISH_CAM_POS));
        set_fpr(ctx, 0, g_f32(ctx, self + FISHSCHOOL_POS));
        set_fpr(ctx, 3, g_f32(ctx, cam + FISH_CAM_POS + 4));
        set_fpr(ctx, 2, g_f32(ctx, self + FISHSCHOOL_POS + 4));
        set_fpr(ctx, 31, (float)(ctx->fpr[1] - ctx->fpr[0]));
        set_fpr(ctx, 1, g_f32(ctx, cam + FISH_CAM_POS + 8));
        set_fpr(ctx, 0, g_f32(ctx, self + FISHSCHOOL_POS + 8));
        set_fpr(ctx, 28, (float)(ctx->fpr[3] - ctx->fpr[2]));
        set_fpr(ctx, 27, (float)(ctx->fpr[1] - ctx->fpr[0]));
    }
    /* loop constants: f29 = turn smoothing 0.2, f30 = the int-to-float bias double, r28 = its high word */
    ctx->gpr[3] = 0x80410000u;                                         /* lis -0x7fbf */
    set_fpr(ctx, 29, g_f32(ctx, GUEST_R2 - FISH_R2_0_2));
    ctx->fpr[30] = read_f64(ctx, FISH_INT_BIAS /* lis -0x7fbf; addi -0x79a0 */);   /* the 2^52 + 2^31 int-to-float bias */
    ctx->gpr[28] = FISH_BIAS_HI;

    while (1) {
        const u32 more = ctx->gpr[30];
        ctx->gpr[30] = more - 1;
        if (more == 0) break;
        const u32 fish = ctx->gpr[31];

        /* the turning angle toward the target heading, wrapped into +-0x4000 */
        const s32 diff = (s32)(s16)g_u32(ctx, fish + H132_G1_HEADING) - g_s16(ctx, fish + H132_G1_YAW);
        ctx->gpr[3] = (u32)(s32)(s16)diff;
        g_w16(ctx, sp + STK_FISHDRAW_TURN, (u32)diff);
        if ((s16)diff > 0) g_w16(ctx, sp + STK_FISHDRAW_TURN, (u32)((s16)diff - FISH_QUARTER_TURN));
        else g_w16(ctx, sp + STK_FISHDRAW_TURN, (u32)((s16)diff + FISH_QUARTER_TURN));
        const u32 biased = (u32)g_s16(ctx, sp + STK_FISHDRAW_TURN) ^ 0x80000000u;
        set_fpr(ctx, 6, g_f32(ctx, fish + H132_G1_POS));
        set_fpr(ctx, 7, g_f32(ctx, fish + H132_G1_POS + 4));
        g_w32(ctx, sp + STK_FISHDRAW_WORD_LO, biased);
        set_fpr(ctx, 3, (float)(ctx->fpr[31] - ctx->fpr[6]));
        set_fpr(ctx, 8, g_f32(ctx, fish + H132_G1_POS + 8));
        set_fpr(ctx, 4, (float)(ctx->fpr[28] - ctx->fpr[7]));
        g_w32(ctx, sp + STK_FISHDRAW_WORD_HI, ctx->gpr[28]);
        set_fpr(ctx, 0, g_f32(ctx, fish + H132_G1_GOAL));
        set_fpr(ctx, 5, (float)(ctx->fpr[27] - ctx->fpr[8]));
        ctx->fpr[2] = read_f64(ctx, sp + STK_FISHDRAW_WORD_HI);
        set_fpr(ctx, 1, g_f32(ctx, fish + H132_G1_GOAL + 4));
        set_fpr(ctx, 6, (float)(ctx->fpr[0] - ctx->fpr[6]));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] - ctx->fpr[30]));
        set_fpr(ctx, 0, g_f32(ctx, fish + H132_G1_GOAL + 8));
        const u32 homed = g_u32(ctx, fish + H132_G1_CLEARED);
        set_fpr(ctx, 7, (float)(ctx->fpr[1] - ctx->fpr[7]));
        set_fpr(ctx, 8, (float)(ctx->fpr[0] - ctx->fpr[8]));
        set_fpr(ctx, 26, (float)(ctx->fpr[29] * ctx->fpr[2]));
        int reset = 1;
        if (homed != 0) {                                              /* does the fish still head for its goal */
            set_fpr(ctx, 1, (float)(ctx->fpr[4] * ctx->fpr[4]));
            set_fpr(ctx, 0, (float)(ctx->fpr[7] * ctx->fpr[7]));
            fmadds_to_fpr(ctx, 1, 3, 3, 1);
            fmadds_to_fpr(ctx, 0, 6, 6, 0);
            fmadds_to_fpr(ctx, 1, 5, 5, 1);
            fmadds_to_fpr(ctx, 0, 8, 8, 0);
            reset = ctx->fpr[1] < ctx->fpr[0];                         /* fcmpo + bge: NaN keeps the goal */
        }
        if (reset) {                                                   /* new goal: the camera offset */
            g_w32(ctx, fish + H132_G1_CLEARED, 1);
            write_f32(ctx, fish + H132_G1_GOAL, ctx->fpr[31]);
            write_f32(ctx, fish + H132_G1_GOAL + 4, ctx->fpr[28]);
            write_f32(ctx, fish + H132_G1_GOAL + 8, ctx->fpr[27]);
        }

        /* draw one fish: translate to it, yaw = its yaw + the smoothed turn, then model variant by type */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        guest_call(ctx, PSO3_Nj_Translate_80388288, fish);
        {
            u64 converted;
            if (ppc_fctiw(ctx, ctx->fpr[26], true, &converted)) {
                union { u64 u; double d; } value = { converted };
                ctx->fpr[0] = value.d;
            }
            union { double d; u64 u; } bits = { ctx->fpr[0] };
            g_w32(ctx, sp + STK_FISHDRAW_WORD_HI, (u32)(bits.u >> 32));
            g_w32(ctx, sp + STK_FISHDRAW_WORD_LO, (u32)bits.u);
        }
        const u32 angle = (u32)g_s16(ctx, fish + H132_G1_YAW) + g_u32(ctx, sp + STK_FISHDRAW_WORD_LO);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, angle);
        guest_call(ctx, PSO3_Nj_SetModel_8009EDC8, 3);

        const s32 kind = g_s16(ctx, fish + H132_G1_TYPE);
        const u32 variant = kind == 1 ? 1 : (kind == 2 ? 2 : 0);
        if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == FISH_LOBBY_SCENE) {                    /* PSO3_Scene_GetCurrentSub: lobby scene */
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, SMALL_DATA(FISH_MODEL_BANK)), variant));
            guest_call(ctx, PSO3_Nj_DrawObject_80389B50, guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SMALL_DATA(FISH_MODEL_BANK)), variant));
        } else {
            guest_call(ctx, PSO3_Nj_MotionRotAltInterpOn_80393FE4);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, SMALL_DATA(FISH_MODEL_BANK)), variant));
            ctx->gpr[29] = guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, SMALL_DATA(FISH_MODEL_BANK)), variant);
            const u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SMALL_DATA(FISH_MODEL_BANK)), variant);
            set_fpr(ctx, 1, g_f32(ctx, fish + H132_G1_PHASE));
            guest_call(ctx, PSO3_Nj_DrawMotion_8038AFF0, entry, ctx->gpr[29]);
            guest_call(ctx, PSO3_Nj_MotionRotAltInterpOff_80393FF0);
        }
        guest_call(ctx, PSO3_Call38af88With804a07d8_8009ED9C);
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        ctx->gpr[31] = fish + FISH_RECORD_SIZE;
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
}

/* helper from draft 5 */
/* fctiwz of `value` stored with stfd at `addr` (both words, as the original leaves them in the frame);
 * returns the low word (what the following `lwz` reads) */
static u32 h132_g5_fctiwz_store(CPUState* ctx, u32 addr, double value) {
    u64 bits;
    if (!ppc_fctiw(ctx, value, true, &bits)) { union { double d; u64 u; } x = { value }; bits = x.u; }
    g_w32(ctx, addr, (u32)(bits >> 32));
    g_w32(ctx, addr + 4, (u32)bits);
    return (u32)bits;
}

/** 8001E898 PSO3_Camera_GetViewMatrixForLocalPlayer (36 instructions). Multiplies the current Ninja matrix by the view
 *  matrix of the local player: without split screen the single view matrix (0x80496650), with split screen the entry
 *  (0x80496680 + 0x30 * index) where the index is the global at r13-0x7A98 minus 1 when the object at 0x804AA294 has
 *  bit 0 set at +0x1C, else the local player index. */
void port_Camera_GetViewMatrixForLocalPlayer(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0)) {
        const u32 flag = guest_call(ctx, PSO3_Obj_Get1C_8001E930, G_GAME_SPECIALCAM_OBJ /* lis -0x7fb5; addi -0x5d6c */);
        u32 index;
        if (flag & 1) index = guest_call(ctx, PSO3_GetGlobal7A98) - 1;
        else index = guest_call(ctx, PSO3_Battle_GetLocalPlayerIndexEx_800C66E0);
        guest_call(ctx, PSO3_Nj_MultiMatrixPre_80387DF0, 0, G_GAME_PLAYER_VIEWS /* lis -0x7fb7; addi 0x6680 */ + index * 0x30);
    } else {
        guest_call(ctx, PSO3_Nj_MultiMatrixPre_80387DF0, 0, G_GAME_VIEW_MATRIX /* lis -0x7fb7; addi 0x6650 */);
    }
    port_frame_leave(ctx, 0x10);
}

/* TItemEquip_CallWithSlot frame: the saved r29..r31 (stmw r29) */
enum { STK_ITEM_R29 = 0x14, STK_ITEM_R30 = 0x18, STK_ITEM_R31 = 0x1C };

/** 8007B970 PSO3_TItemEquip_CallWithSlot (21 instructions). Temporarily sets the equipment's byte 0x179 (a slot index) to
 * the sign-extended low byte of r4, redraws the model, then restores the old byte. r3 = item, r4 = slot. */
void port_TItemEquip_CallWithSlot(CPUState* ctx) {
    const u32 self = ctx->gpr[3], slot = ctx->gpr[4];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* save r29-r31, then remember the old slot byte in r31 so it can be put back after the draw */
    g_w32(ctx, sp + STK_ITEM_R29, old29); g_w32(ctx, sp + STK_ITEM_R30, old30); g_w32(ctx, sp + STK_ITEM_R31, old31);   /* stmw r29 */
    ctx->gpr[29] = self;
    ctx->gpr[30] = slot;
    ctx->gpr[31] = (u32)(s32)(s8)guest_call(ctx, PSO3_Object_GetSigned179_80065BBC, self);               /* old byte 0x179 (signed) */
    guest_call(ctx, PSO3_TItemEquipBase_SetByte179, self, (u32)(s32)(s8)slot);                         /* SetByte179(slot) */
    guest_call(ctx, PSO3_TItemEquip_DrawModel_8007B67C, self);                                             /* DrawModel */
    guest_call(ctx, PSO3_TItemEquipBase_SetByte179, self, ctx->gpr[31]);                               /* restore the old byte */
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* TItemType03_Tick53_Open: item field stepped toward a clamp, and the two constant-pool offsets (r2 - x) */
enum {
    ITEM03_STEP_VALUE = 0x200,        /* float: the value Math_StepTowardClamp moves */
    ITEM03_MODE_OPEN = 5,             /* mode byte (+0xEE) value that makes the item step */
    ITEM03_POOL_F1 = 0x724C,          /* r2 - 0x724C: f32 0.5 -> f1 */
    ITEM03_POOL_F2 = 0x7258           /* r2 - 0x7258: f32 1.0 -> f2 */
};

/** 8007D094 PSO3_TItemType03_Tick53_Open (18 instructions). If the item's mode byte (+0xEE) is 5, steps the float at
 *  +0x200 toward a clamp (Math_StepTowardClamp with the r2 constants -0x724C / -0x7258). Arg r3 = item. */
void port_TItemType03_Tick53_Open(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 mode = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, self);          /* TItemEquipBase_GetByteEE: lbz 0xEE(r3) */
    if ((mode & 0xFF) == ITEM03_MODE_OPEN) {
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - ITEM03_POOL_F1));      /* f32 0.5 */
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - ITEM03_POOL_F2));      /* f32 1.0 */
        guest_call(ctx, PSO3_Math_StepTowardClamp, self + ITEM03_STEP_VALUE);              /* Math_StepTowardClamp(&self->f200, f1, f2) */
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TItemType06_ReapplyOwnerStats: item type byte (+0xEE) that triggers the reapply; the saved r31 slot */
enum { ITEM06_TYPE_REAPPLY = 6, STK_ITEM06_R31 = 0x0C };

/** 80081744 PSO3_TItemType06_ReapplyOwnerStats (16 instructions). If the equipment's type byte (0xEE) is 6, reapply the
 * owner's stats (0x8005BE34). r3 = item. */
void port_TItemType06_ReapplyOwnerStats(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + STK_ITEM06_R31, old31);
    ctx->gpr[31] = self;
    const u32 type = guest_call(ctx, PSO3_TItemEquipBase_GetByteEE, self);
    if ((type & 0xFF) == ITEM06_TYPE_REAPPLY) guest_call(ctx, PSO3_TItemEquipBase_ReapplyOwnerStats, self);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* Tree_DestroyRecursive: node children, the three small-data words (r13 - x) and the saved r31 stack slot */
enum {
    TREE_CHILD_A = 0x2C,             /* first child node */
    TREE_CHILD_B = 0x30,             /* second child node */
    TREE_VISIT_COUNT = -0x5A28,      /* r13 word: nodes visited so far */
    TREE_ROOT_AT_COUNT = -0x5A24,    /* r13 word: visit count at which the current root is recorded */
    TREE_ROOT = -0x5A20,             /* r13 word: root node of the walk (zero = keep visiting children) */
    STK_TREE_R31 = 0x0C
};

/** 8008C298 PSO3_Tree_DestroyRecursive (29 instructions). Walks a binary tree (children at +0x2C and +0x30) depth first,
 * counting visited nodes in small-data word -0x5A28(r13); the root of a walk is remembered in -0x5A20(r13) when the
 * counter equals -0x5A24(r13); while that root word is zero the children are visited. r3 = node. */
void port_Tree_DestroyRecursive(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + STK_TREE_R31, old31);
    ctx->gpr[31] = self;
    /* remember this node as the walk root when the visit count equals the recorded one */
    ctx->gpr[4] = g_u32(ctx, SMALL_DATA(TREE_VISIT_COUNT));
    ctx->gpr[0] = g_u32(ctx, SMALL_DATA(TREE_ROOT_AT_COUNT));
    if (ctx->gpr[4] == ctx->gpr[0]) g_w32(ctx, SMALL_DATA(TREE_ROOT), self);
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(TREE_VISIT_COUNT));
    ctx->gpr[0] = g_u32(ctx, SMALL_DATA(TREE_ROOT));
    ctx->gpr[3] += 1;                                                /* count this node */
    g_w32(ctx, SMALL_DATA(TREE_VISIT_COUNT), ctx->gpr[3]);
    /* no root recorded yet: recurse into both children */
    if (ctx->gpr[0] == 0) {
        ctx->gpr[3] = g_u32(ctx, self + TREE_CHILD_A);
        if (ctx->gpr[3]) guest_call(ctx, PSO3_Tree_DestroyRecursive, ctx->gpr[3]);
        ctx->gpr[3] = g_u32(ctx, self + TREE_CHILD_B);
        if (ctx->gpr[3]) guest_call(ctx, PSO3_Tree_DestroyRecursive, ctx->gpr[3]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* ---- PSO3_TObjFish_Update helpers ---- */

/* AngleAndDistB: the angle scale double (65536 / 2pi), the two fctiwz scratch slots */
#define ANGLE_UNITS_PER_RADIAN (0x803F0000u - 0x4C80u)   /* f64 at 0x803EB380: 10430.378 */
enum { STK_ANGLE_FCTIWZ_A = 0x08, STK_ANGLE_FCTIWZ_B = 0x10 };

/** 8009F7D8 PSO3_AngleAndDistB (39 instructions). Converts the vector at `vec` (x,y,z floats) into two fixed-point angles:
 *  *angleA = -(atan2(vec.y, vec.x) * K) and *angleB = atan2(vec.z, sqrt(y*y + x*x)) * K (K = double at 0x803EB380).
 *  Args: r3 = vec, r4 = &angleA, r5 = &angleB. */
void port_AngleAndDistB(CPUState* ctx) {
    const u32 vec = ctx->gpr[3], outA = ctx->gpr[4], outB = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30); (void)sp;
    ctx->gpr[29] = vec; ctx->gpr[30] = outA; ctx->gpr[31] = outB;
    set_fpr(ctx, 1, g_f32(ctx, vec + 8));
    set_fpr(ctx, 2, g_f32(ctx, vec + 0));
    guest_call(ctx, PSO3_atan2f_8001594C);                                   /* PSO3_atan2f(f1 = y, f2 = x) */
    const double units_per_radian = read_f64(ctx, ANGLE_UNITS_PER_RADIAN);   /* lis -0x7fc1; lfd -0x4c80 */
    const u32 angle_a_raw = h132_g5_fctiwz_store(ctx, sp + STK_ANGLE_FCTIWZ_A, units_per_radian * ctx->fpr[1]);
    g_w32(ctx, outA, (u32)(0u - angle_a_raw));
    const double fy = g_f32(ctx, vec + 8), fx = g_f32(ctx, vec + 0);
    const float yy = (float)(fy * fy), xx = (float)(fx * fx);
    set_fpr(ctx, 1, (float)((double)yy + (double)xx));
    guest_call(ctx, PSO3_sqrtf_80015100);                                   /* PSO3_sqrtf(f1) */
    ctx->fpr[2] = ctx->fpr[1]; ctx->ps1[2] = ctx->ps1[1];
    set_fpr(ctx, 1, g_f32(ctx, vec + 4));
    guest_call(ctx, PSO3_atan2f_8001594C);                                   /* PSO3_atan2f(f1 = z, f2 = hypot) */
    ctx->gpr[3] = 0x803F0000u;                                      /* lis r3,-0x7fc1 (last r3 write) */
    const u32 angle_b_raw = h132_g5_fctiwz_store(ctx, sp + STK_ANGLE_FCTIWZ_B, units_per_radian * ctx->fpr[1]);
    g_w32(ctx, outB, angle_b_raw);
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 800C9214 PSO3_Kbd_HasQueuedChar (31 instructions). Returns 1 when the low byte of r3 is among the characters in the
 *  keyboard queue (0x8049AA10), else 0. */
void port_Kbd_HasQueuedChar(CPUState* ctx) {
    const u32 want = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    const u32 kbd = G_KBD_STATE;                                    /* lis r4,-0x7fb6; addi -0x55f0 */
    ctx->gpr[29] = want;
    /* ask the keyboard for its queued-char count, then scan the queue for the wanted byte */
    const u32 count = guest_call(ctx, PSO3_Kbd_GetQueuedCount_8008D0C4, kbd) & 0xFF;
    ctx->gpr[28] = count;
    ctx->gpr[30] = kbd;
    ctx->gpr[31] = want & 0xFF;
    u32 result = 0;
    for (u32 i = 0; (s32)i < (s32)count; i++) {
        ctx->gpr[29] = i;
        const u32 ch = guest_call(ctx, PSO3_Kbd_GetQueuedChar_8008D0A0, kbd, i & 0xFF) & 0xFF;
        if ((want & 0xFF) == ch) { result = 1; break; }
    }
    ctx->gpr[3] = result;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* TObjPlayer_SetBit10 */
enum { TOBJPLAYER_BIT_10 = 0x10 };

/** 800D4DD8 PSO3_TObjPlayer_SetBit10 (9 instructions). Sets bit 0x10 in the word at r3 (Bits32_Set(r3, 0x10)). */
void port_TObjPlayer_SetBit10(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Bits32_Set, self, TOBJPLAYER_BIT_10);
    port_frame_leave(ctx, 0x10);
}



/* TObjFish_UpdateVisibility: school object fields, states, and the r13 "always draw" flag */
enum {
    FISH_STATE = 0x90,               /* s16 visibility state */
    FISH_STATE_TIMER = 0x92,         /* s16 countdown used in state 2 */
    FISH_ALWAYS_DRAW = -0x4E4C,      /* r13 word: non-zero = draw regardless of state */
    FISH_STATE_IDLE = 0,
    FISH_STATE_COUNTDOWN = 2,        /* waiting for the timer to run out */
    FISH_STATE_DRAW = 3,             /* the fish are drawn */
    FISH_COUNTDOWN_FRAMES = 0x28     /* 40 frames */
};

/** 801909FC PSO3_TObjFish_UpdateVisibility (49 instructions). State machine of a lobby fish (state s16 at +0x90, timer
 *  s16 at +0x92): state 0 turns into 2 (timer 0x28) when the lobby has no valid mode; state 2 counts the timer down and
 *  becomes 3 at 0; any other state returns to 0 once the lobby has a valid mode. Returns 1 when drawing is always on
 *  (global r13-0x4E4C set) or the state is 3, else 0. */
void port_TObjFish_UpdateVisibility(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (g_u32(ctx, SMALL_DATA(FISH_ALWAYS_DRAW)) != 0) {
        ctx->gpr[3] = 1;
    } else {
        /* advance the state machine, then report whether the fish are drawn */
        const s32 state = g_s16(ctx, self + FISH_STATE);
        if (state == FISH_STATE_COUNTDOWN) {
            g_w16(ctx, self + FISH_STATE_TIMER, (u32)(g_s16(ctx, self + FISH_STATE_TIMER) - 1));
            if (g_s16(ctx, self + FISH_STATE_TIMER) <= 0) g_w16(ctx, self + FISH_STATE, FISH_STATE_DRAW);
        } else if (state == FISH_STATE_IDLE) {
            if (guest_call(ctx, PSO3_Lobby_GetValidMode598C_Thunk3) == 0) {
                g_w16(ctx, self + FISH_STATE, FISH_STATE_COUNTDOWN);
                g_w16(ctx, self + FISH_STATE_TIMER, FISH_COUNTDOWN_FRAMES);
            }
        } else {
            if (guest_call(ctx, PSO3_Lobby_GetValidMode598C_Thunk3) != 0) g_w16(ctx, self + FISH_STATE, FISH_STATE_IDLE);
        }
        ctx->gpr[3] = g_s16(ctx, self + FISH_STATE) == FISH_STATE_DRAW ? 1 : 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum { STK_FISHRENDER_FPRS = 0x30 };   /* TObjFish_Render frame: f26..f31 saved at 0x30 + 0x10 * k */

/** 80190AC0 PSO3_TObjFish_Render (235 instructions). Draws the lobby fish: when the draw-line control is not active, the
 *  object is visible (vtable +0x28 with f1/f2 from the constant pool) and has fish records (+0xA0, count +0x94), each
 *  fish is steered (goal vector at +0xC..+0x14, reset when it is reached), turned and drawn as model variant 0/1/2
 *  (field +0x30), as a plain object in lobby scene 0x1C and as a motion otherwise. Saves/restores r28-r31 and f26-f31. */
void port_TObjFish_Render_h132(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    double scalar[6], paired[6];                                       /* f26..f31 as the epilogue must restore them */
    const u32 sp = port_frame_enter(ctx, 0x90);
    for (u32 k = 0; k < 6; k++) {                                      /* f26..f31: stfd + psq_st at 0x30 + 0x10 * k */
        scalar[k] = ctx->fpr[26 + k];
        paired[k] = ctx->ps1[26 + k];
        port_save_fpr(ctx, sp + STK_FISHRENDER_FPRS + 0x10 * k, 26 + k);
    }
    ctx->gpr[28] = self;
    /* the body draws every fish; early exits return here so the registers below are always restored */
    h132_g3_fish_body(ctx, self, sp);
    /* epilogue: f26..f31 and r28..r31 */
    for (u32 k = 0; k < 6; k++) h132_g3_frestore(ctx, 26 + k, scalar[k], paired[k]);
    ctx->gpr[28] = old28;
    ctx->gpr[29] = old29;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x90);
}

/* TObjFish_Update: the frame (stmw r28 + f25..f31 saves), scratch slots of the int-to-float / fctiwz idioms, the lobby animation set */
enum {
    STK_FISHUPD_R28 = 0x30, STK_FISHUPD_R29 = 0x34, STK_FISHUPD_R30 = 0x38, STK_FISHUPD_R31 = 0x3C,
    STK_FISHUPD_FPRS = 0x40,          /* f25..f31, 0x10 bytes each */
    STK_FISH_SCR_08 = 0x08, STK_FISH_SCR_10 = 0x10, STK_FISH_SCR_18 = 0x18, STK_FISH_SCR_20 = 0x20,
    STK_FISH_SCR_24 = 0x24, STK_FISH_SCR_28 = 0x28, STK_FISH_SCR_2C = 0x2C,
    FISH_ANIM_SET = -0x4E4C,          /* r13 word: which row set of the per-type animation tables is used (same word as FISH_ALWAYS_DRAW) */
    FISH_ANIM_SET_STRIDE = 12         /* bytes per row set: 3 floats, one per fish type */
};

/** 80190E6C PSO3_TObjFish_Update (511 instructions). Per frame, moves every fish of the school (array at owner+0xA0, count
 * at +0x94): integrates the velocity, bounces at the school bounds (owner+0x68/6C/70), damps the velocity, picks new random
 * courses when a fish' timer runs out, smooths yaw/heading and advances the animation phase through per-type tables
 * (0x804085DC / 0x80408618 indexed by small-data word -0x4E4C). Finally the school's frame counter (+0x98) is incremented.
 * Fish are visited by a countdown; r29 = frame counter + remaining count staggers the work (every 8th / 4th fish only).
 * r3 = school object. Host effects: rand() draws (random state), fabsf/sqrtf/atan2f calls only. */
void port_TObjFish_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    f64 saved_fpr[7], saved_ps1[7];                                  /* f25..f31 */
    for (unsigned i = 0; i < 7; i++) { saved_fpr[i] = ctx->fpr[25 + i]; saved_ps1[i] = ctx->ps1[25 + i]; }
    const u32 sp = port_frame_enter(ctx, 0xB0);
    for (unsigned r = 31; r >= 25; r--) port_save_fpr(ctx, sp + STK_FISHUPD_FPRS + 0x10 * (r - 25), r);
    g_w32(ctx, sp + STK_FISHUPD_R28, old28); g_w32(ctx, sp + STK_FISHUPD_R29, old29); g_w32(ctx, sp + STK_FISHUPD_R30, old30); g_w32(ctx, sp + STK_FISHUPD_R31, old31);  /* stmw r28 */
    ctx->gpr[28] = self;
    /* the school's fish records; nothing to do without them */
    u32 fish = g_u32(ctx, self + FISHSCHOOL_FISH);
    ctx->gpr[0] = fish;
    if (fish) {
        u32 count = g_u32(ctx, self + FISHSCHOOL_COUNT);
        ctx->gpr[30] = count; ctx->gpr[31] = fish;
        const float c29 = H132_G1_R2F(-FISH_R2_DAMP_Y), c30 = H132_G1_R2F(-FISH_R2_BUOYANCY), c31 = H132_G1_R2F(-FISH_R2_DAMP_XZ);
        set_fpr(ctx, 29, c29); set_fpr(ctx, 30, c30); set_fpr(ctx, 31, c31);
        float f26 = 0, f27 = 0, f28 = 0;                              /* always set before use on the paths that read them */
        /* visit every fish record; r29 = frame counter + remaining count decides which fish work this frame */
        for (; count != 0; fish += FISH_RECORD_SIZE) {
            count--;
            ctx->gpr[30] = count; ctx->gpr[31] = fish;
            /* count its course timer down (stays at 0 once run out); r29 = frame counter + remaining fish count */
            const s16 timer = (s16)(g_s16(ctx, fish + H132_G1_TIMER) - 1);
            ctx->gpr[3] = (u32)(s32)g_s16(ctx, fish + H132_G1_TIMER) - 1;
            ctx->gpr[4] = g_u32(ctx, self + FISHSCHOOL_FRAME);
            g_w16(ctx, fish + H132_G1_TIMER, (u32)timer);
            u32 r29 = ctx->gpr[4] + count;
            ctx->gpr[29] = r29;
            if (!(timer > 0)) g_w16(ctx, fish + H132_G1_TIMER, 0);

            /* integrate the velocity */
            for (u32 i = 0; i < 12; i += 4)
                write_f32(ctx, fish + H132_G1_POS + i, (float)(g_f32(ctx, fish + H132_G1_POS + i) + g_f32(ctx, fish + H132_G1_VEL + i)));
            /* bounce at the school bounds (owner+0x68, +0x6C, +0x70): x, y, then z */
            for (u32 i = 0; i < 12; i += 4) {
                set_fpr(ctx, 1, g_f32(ctx, fish + H132_G1_POS + i));
                guest_call(ctx, PSO3_fabsf_80013FE8);                          /* fabsf */
                const double a = ctx->fpr[1], limit = g_f32(ctx, self + FISHSCHOOL_BOUNDS + i);
                if (a > limit || a == limit) {
                    write_f32(ctx, fish + H132_G1_POS + i, (float)(g_f32(ctx, fish + H132_G1_POS + i) - g_f32(ctx, fish + H132_G1_VEL + i)));
                    write_f32(ctx, fish + H132_G1_VEL + i, -g_f32(ctx, fish + H132_G1_VEL + i));
                }
            }
            /* damp the velocity: vy = c29*(c30 + vy), vx *= c31, vz *= c31 */
            write_f32(ctx, fish + H132_G1_VEL + 4, (float)(c29 * (float)(c30 + g_f32(ctx, fish + H132_G1_VEL + 4))));
            write_f32(ctx, fish + H132_G1_VEL + 0, (float)(g_f32(ctx, fish + H132_G1_VEL + 0) * c31));
            write_f32(ctx, fish + H132_G1_VEL + 8, (float)(g_f32(ctx, fish + H132_G1_VEL + 8) * c31));

            /* chasing the goal: stop when it is close enough */
            if (g_s32(ctx, fish + H132_G1_MODE) == 1) {
                const float dy = g_f32(ctx, fish + H132_G1_GOAL + 4) - g_f32(ctx, fish + H132_G1_POS + 4);
                const float dx = g_f32(ctx, fish + H132_G1_GOAL) - g_f32(ctx, fish + H132_G1_POS);
                const float dz = g_f32(ctx, fish + H132_G1_GOAL + 8) - g_f32(ctx, fish + H132_G1_POS + 8);
                const float lim = H132_G1_R2F(-FISH_R2_GOAL_NEAR_SQ);
                float d = (float)(dy * dy);
                d = h132_g1_fma(ctx, dx, dx, d, 0);
                d = h132_g1_fma(ctx, dz, dz, d, 0);
                set_fpr(ctx, 1, d);
                if (d < lim) g_w32(ctx, fish + H132_G1_MODE, 0);
                else if ((r29 & 7) == 0) continue;                    /* far away and not this fish' turn: next fish */
                else { r29 = (u32)((s32)r29 >> 3); ctx->gpr[29] = r29; }
            }

            /* every 8th fish whose timer ran out: pick a new course */
            if ((r29 & 7) == 0 && g_s16(ctx, fish + H132_G1_TIMER) == 0) {
                guest_call(ctx, PSO3_FieldObjRegistry_CountLow);
                const u32 other = guest_call(ctx, PSO3_FieldObj_FindById_800B0D30, g_u32(ctx, G_GAME_HUD_SEAT) & 0xFFFF);   /* FieldObj_FindById */
                float f25 = H132_G1_R2F(-FISH_R2_AVOID_SQ);
                if (other) {
                    const float t1 = g_f32(ctx, other + FIELDOBJ_POS_X + 4) - g_f32(ctx, self + FISHSCHOOL_POS + 4);
                    const float t5 = g_f32(ctx, other + FIELDOBJ_POS_X) - g_f32(ctx, self + FISHSCHOOL_POS);
                    f27 = (float)(t1 - g_f32(ctx, fish + H132_G1_POS + 4));
                    const float t2 = g_f32(ctx, other + FIELDOBJ_POS_X + 8) - g_f32(ctx, self + FISHSCHOOL_POS + 8);
                    f28 = (float)(t5 - g_f32(ctx, fish + H132_G1_POS));
                    float t0 = (float)(f27 * f27);
                    f26 = (float)(t2 - g_f32(ctx, fish + H132_G1_POS + 8));
                    t0 = h132_g1_fma(ctx, f28, f28, t0, 0);
                    t0 = h132_g1_fma(ctx, f26, f26, t0, 0);
                    if (f25 > t0) f25 = t0;
                }
                if (f25 < H132_G1_R2F(-FISH_R2_AVOID_SQ)) {
                    /* a target is near: random timer, then swim away from it (velocity = -dir / |dir| * const) */
                    const float rnd = h132_g1_rand_f(ctx, sp, STK_FISH_SCR_08);
                    const float s1 = (float)(H132_G1_R2F(-FISH_R2_RAND_SCALE) * rnd);
                    const float s2 = (float)(H132_G1_R2F(-FISH_R2_200) * s1);
                    const float timer_f = (float)(H132_G1_R2F(-FISH_R2_0_5) * s2);
                    g_w16(ctx, fish + H132_G1_TIMER, h132_g1_fctiwz_store(ctx, (double)timer_f, sp + STK_FISH_SCR_10));
                    set_fpr(ctx, 1, f25);
                    guest_call(ctx, PSO3_sqrtf_80015100);                      /* sqrtf */
                    const float k = (float)(H132_G1_R2F(-FISH_R2_0_9) / ctx->fpr[1]);
                    f28 = (float)(f28 * k); f27 = (float)(f27 * k); f26 = (float)(f26 * k);
                    write_f32(ctx, fish + H132_G1_VEL + 0, -f28);
                    write_f32(ctx, fish + H132_G1_VEL + 4, -f27);
                    write_f32(ctx, fish + H132_G1_VEL + 8, -f26);
                } else {
                    const float s0 = g_f32(ctx, fish + H132_G1_VEL), s1 = g_f32(ctx, fish + H132_G1_VEL + 4), s2 = g_f32(ctx, fish + H132_G1_VEL + 8);
                    float speed2 = (float)(s0 * s0);
                    const float vy2 = (float)(s1 * s1), vz2 = (float)(s2 * s2);
                    speed2 = (float)(speed2 + vy2);
                    speed2 = (float)(vz2 + speed2);
                    const float lim = H132_G1_R2F(-FISH_R2_STILL_SQ);
                    if (speed2 < lim || speed2 == lim) {
                        /* nearly still: random timer and a random kick on each axis */
                        const float rnd = h132_g1_rand_f(ctx, sp, STK_FISH_SCR_10);
                        const float p = (float)(H132_G1_R2F(-FISH_R2_RAND_SCALE) * rnd);
                        const float q = (float)(H132_G1_R2F(-FISH_R2_200) * p);
                        g_w16(ctx, fish + H132_G1_TIMER, h132_g1_fctiwz_store(ctx, (double)q, sp + STK_FISH_SCR_08));
                        h132_g1_kick(ctx, fish + H132_G1_VEL, h132_g1_rand_f(ctx, sp, STK_FISH_SCR_18), 1, H132_G1_R2F(-FISH_R2_0_9));
                        h132_g1_kick(ctx, fish + H132_G1_VEL + 4, h132_g1_rand_f(ctx, sp, STK_FISH_SCR_20), 1, H132_G1_R2F(-FISH_R2_0_9));
                        h132_g1_kick(ctx, fish + H132_G1_VEL + 8, h132_g1_rand_f(ctx, sp, STK_FISH_SCR_28), 1, H132_G1_R2F(-FISH_R2_0_9));
                    } else {
                        /* moving: when the goal is farther than the limit, start chasing it */
                        f27 = (float)(g_f32(ctx, fish + H132_G1_POS + 4) - g_f32(ctx, fish + H132_G1_GOAL + 4));
                        f28 = (float)(g_f32(ctx, fish + H132_G1_POS) - g_f32(ctx, fish + H132_G1_GOAL));
                        f26 = (float)(g_f32(ctx, fish + H132_G1_POS + 8) - g_f32(ctx, fish + H132_G1_GOAL + 8));
                        float g = (float)(f27 * f27);
                        g = h132_g1_fma(ctx, f28, f28, g, 0);
                        g = h132_g1_fma(ctx, f26, f26, g, 0);
                        if (g > H132_G1_R2F(-FISH_R2_GOAL_NEAR_SQ)) g_w32(ctx, fish + H132_G1_MODE, 1);
                    }
                }
                /* a random chance (c547C * rnd < c546C) to kick the velocity again */
                const float rnd2 = h132_g1_rand_f(ctx, sp, STK_FISH_SCR_28);
                const float chance = (float)(H132_G1_R2F(-FISH_R2_RAND_SCALE) * rnd2);
                if (chance < H132_G1_R2F(-FISH_R2_6_67)) {
                    h132_g1_kick(ctx, fish + H132_G1_VEL, h132_g1_rand_f(ctx, sp, STK_FISH_SCR_28), 1, H132_G1_R2F(-FISH_R2_KICK));   /* x */
                    h132_g1_kick(ctx, fish + H132_G1_VEL + 4, h132_g1_rand_f(ctx, sp, STK_FISH_SCR_20), 0, H132_G1_R2F(-FISH_R2_KICK));   /* y: no c5470 factor */
                    h132_g1_kick(ctx, fish + H132_G1_VEL + 8, h132_g1_rand_f(ctx, sp, STK_FISH_SCR_18), 1, H132_G1_R2F(-FISH_R2_KICK));   /* z */
                }
            }

            /* a steep z velocity on every 4th fish: aim the wanted yaw along the velocity */
            set_fpr(ctx, 1, g_f32(ctx, fish + H132_G1_VEL + 8));
            guest_call(ctx, PSO3_fabsf_80013FE8);                               /* fabsf */
            if (ctx->fpr[1] > (double)H132_G1_R2F(-FISH_R2_ZERO) && (r29 & 3) == 0) {
                set_fpr(ctx, 1, g_f32(ctx, fish + H132_G1_VEL));
                set_fpr(ctx, 2, g_f32(ctx, fish + H132_G1_VEL + 8));
                guest_call(ctx, PSO3_atan2f_8001594C);                           /* atan2f(vx, vz) */
                const double scaled = read_f64(ctx, FISH_RAD_TO_ANGLE) * ctx->fpr[1];       /* lis -0x7fbf; lfd -0x7998 */
                g_w16(ctx, fish + H132_G1_YAW_GOAL, h132_g1_fctiwz_store(ctx, scaled, sp + STK_FISH_SCR_28));
            }

            /* ease the yaw toward the wanted yaw */
            {
                const s32 yaw = g_s16(ctx, fish + H132_G1_YAW);
                const s16 diff = (s16)(g_s16(ctx, fish + H132_G1_YAW_GOAL) - yaw);
                g_w32(ctx, sp + STK_FISH_SCR_28, FISH_BIAS_HI);
                g_w32(ctx, sp + STK_FISH_SCR_2C, (u32)(s32)diff ^ 0x80000000u);
                float step = (float)(read_f64(ctx, sp + STK_FISH_SCR_28) - read_f64(ctx, FISH_INT_BIAS));
                step = (float)(step * H132_G1_R2F(-FISH_R2_YAW_EASE));
                const u32 low = h132_g1_fctiwz_store(ctx, (double)step, sp + STK_FISH_SCR_20);
                g_w16(ctx, fish + H132_G1_YAW, (u32)yaw + low);
            }

            /* every 4th fish: ease the heading toward the goal direction */
            if ((r29 & 3) == 0) {
                set_fpr(ctx, 1, (float)(g_f32(ctx, fish + H132_G1_GOAL) - g_f32(ctx, fish + H132_G1_POS)));
                set_fpr(ctx, 2, (float)(g_f32(ctx, fish + H132_G1_GOAL + 8) - g_f32(ctx, fish + H132_G1_POS + 8)));
                guest_call(ctx, PSO3_atan2f_8001594C);                           /* atan2f(dx, dz) */
                const u32 base = g_u32(ctx, self + FISHSCHOOL_YAW);
                const u32 heading = g_u32(ctx, fish + H132_G1_HEADING);
                const double prod = read_f64(ctx, FISH_RAD_TO_ANGLE) * ctx->fpr[1];
                g_w32(ctx, sp + STK_FISH_SCR_20, FISH_BIAS_HI);
                u32 w = h132_g1_fctiwz_store(ctx, prod, sp + STK_FISH_SCR_28);
                w = (u32)(s32)(s16)(w - base);
                w = (u32)(s32)(s16)(w - heading);
                g_w32(ctx, sp + STK_FISH_SCR_24, w ^ 0x80000000u);
                float adj = (float)(read_f64(ctx, sp + STK_FISH_SCR_20) - read_f64(ctx, FISH_INT_BIAS));
                adj = (float)(adj * H132_G1_R2F(-FISH_R2_HEADING_EASE));
                const u32 add = h132_g1_fctiwz_store(ctx, (double)adj, sp + STK_FISH_SCR_18);
                g_w32(ctx, fish + H132_G1_HEADING, heading + add);
            }

            /* advance the animation phase through the per-type tables */
            {
                const u32 type = (u32)g_s16(ctx, fish + H132_G1_TYPE);
                const u32 set = g_u32(ctx, SMALL_DATA(FISH_ANIM_SET)) * FISH_ANIM_SET_STRIDE;
                u32 step_ix, limit_ix;
                if ((s32)type < 0 || (s32)type > 2) {
                    step_ix = set; limit_ix = g_u32(ctx, SMALL_DATA(FISH_ANIM_SET)) * FISH_ANIM_SET_STRIDE;
                    write_f32(ctx, fish + H132_G1_PHASE, (float)(g_f32(ctx, fish + H132_G1_PHASE) + g_f32(ctx, FISH_ANIM_STEP_TBL + step_ix)));
                    limit_ix = g_u32(ctx, SMALL_DATA(FISH_ANIM_SET)) * FISH_ANIM_SET_STRIDE;
                    const float phase = g_f32(ctx, fish + H132_G1_PHASE), lim = g_f32(ctx, FISH_ANIM_LIMIT_TBL + limit_ix);
                    set_fpr(ctx, 1, lim);
                    if (phase > lim || phase == lim) write_f32(ctx, fish + H132_G1_PHASE, (float)(phase - lim));
                } else {
                    step_ix = set + (type << 2);
                    write_f32(ctx, fish + H132_G1_PHASE, (float)(g_f32(ctx, fish + H132_G1_PHASE) + g_f32(ctx, FISH_ANIM_STEP_TBL + step_ix)));
                    limit_ix = g_u32(ctx, SMALL_DATA(FISH_ANIM_SET)) * FISH_ANIM_SET_STRIDE + ((u32)g_s16(ctx, fish + H132_G1_TYPE) << 2);
                    const float phase = g_f32(ctx, fish + H132_G1_PHASE), lim = g_f32(ctx, FISH_ANIM_LIMIT_TBL + limit_ix);
                    set_fpr(ctx, 1, lim);
                    if (phase > lim || phase == lim) write_f32(ctx, fish + H132_G1_PHASE, (float)(phase - lim));
                }
            }
            g_w32(ctx, fish + H132_G1_CLEARED, 0);
        }
        /* one more frame for the school */
        ctx->gpr[3] = g_u32(ctx, self + FISHSCHOOL_FRAME);
        ctx->gpr[0] = ctx->gpr[3] + 1;
        g_w32(ctx, self + FISHSCHOOL_FRAME, ctx->gpr[0]);
    } else {
        ctx->gpr[3] = self;
    }
    /* epilogue: f25..f31 and r28..r31 */
    for (unsigned i = 0; i < 7; i++) h132_g1_restore_fpr(ctx, 25 + i, saved_fpr[i], saved_ps1[i]);
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0xB0);
}

/** 80199F1C PSO3_TPlayerFootStamp_Update (43 instructions). Counts the stamp's life (+0xC0) down; at 0 it is marked for
 *  deletion. Otherwise it writes 4 points (0x18 bytes apart from +0x1C) = position (+0x7C..) + offset i (+0x88 + 0xC*i)
 *  and, once the life is below 0x40, fades the word at +0x14 of each point to (+0xB8) - ((0x40 - life) << 26). */
void port_TPlayerFootStamp_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* count the life down; at 0 the decal removes itself */
    g_w32(ctx, self + FOOTSTAMP_LIFE, g_u32(ctx, self + FOOTSTAMP_LIFE) - 1);
    if ((s32)g_u32(ctx, self + FOOTSTAMP_LIFE) <= 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    } else {
        /* place the 4 vertices: decal position + corner offset i, fading the colour during the last frames */
        u32 point = self + FOOTSTAMP_VERTS;
        u32 offset = 0;
        set_fpr(ctx, 1, g_f32(ctx, self + FOOTSTAMP_POS));
        set_fpr(ctx, 2, g_f32(ctx, self + FOOTSTAMP_POS + 4));
        set_fpr(ctx, 3, g_f32(ctx, self + FOOTSTAMP_POS + 8));
        for (u32 i = 0; i < 4; i++) {
            const u32 life = g_u32(ctx, self + FOOTSTAMP_LIFE);
            if ((s32)life < FOOTSTAMP_FADE_FRAMES) g_w32(ctx, point + FOOTSTAMP_VERT_COLOUR, g_u32(ctx, self + FOOTSTAMP_COLOUR) - ((FOOTSTAMP_FADE_FRAMES - life) << 26));
            const u32 base = self + offset;
            offset += FOOTSTAMP_OFFSET_SIZE;
            set_fpr(ctx, 0, g_f32(ctx, base + FOOTSTAMP_OFFSETS));
            set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
            write_f32(ctx, point + 0, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, base + FOOTSTAMP_OFFSETS + 4));
            set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[0]));
            write_f32(ctx, point + 4, ctx->fpr[0]);
            set_fpr(ctx, 0, g_f32(ctx, base + FOOTSTAMP_OFFSETS + 8));
            set_fpr(ctx, 0, (float)(ctx->fpr[3] + ctx->fpr[0]));
            write_f32(ctx, point + 8, ctx->fpr[0]);
            point += FOOTSTAMP_VERT_SIZE;
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 8019A020 PSO3_TPlayerFootStamp_Ctor (501 instructions). Constructs a footstep decal object (r3 = memory, r4 = owner
 *  player/field object, r5 = variant halfword stored at +0xBC, r6 = flag: nonzero = fixed scale, zero = scale by the
 *  owner's class table). It places the decal on the floor under the owner (csnVecterUnder), randomises it, rotates its
 *  quad corners (+0x88..+0xB4) and marks itself for delete when anything does not fit. Returns r3 = self. */
void port_TPlayerFootStamp_Ctor(CPUState* ctx) {
    /* save r28-r31 and f29-f31 (the body uses them), build the decal in a 0x70 byte frame, restore */
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const f64 of29 = ctx->fpr[29], of30 = ctx->fpr[30], of31 = ctx->fpr[31];
    const f64 ps29 = ctx->ps1[29], ps30 = ctx->ps1[30], ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    /* r3 = memory, r4 = owner, r5 = variant, r6 = flag are read by the body from the registers */
    h132_g2_footstamp_body(ctx, sp);
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    ctx->fpr[29] = of29; ctx->fpr[30] = of30; ctx->fpr[31] = of31;
    ctx->ps1[29] = (f32)ps29; ctx->ps1[30] = (f32)ps30; ctx->ps1[31] = (f32)ps31;
    port_frame_leave(ctx, 0x70);
}

/** 8019A820 PSO3_TPlayerFootStamp_New (22 instructions). Allocates 0xC4 bytes and constructs a foot stamp in them
 *  (args r3, r4, r5 become Ctor's owner, variant and flag: Ctor(mem, r3, r4, r5)); returns the object, or 0 when the
 *  allocation fails. */
void port_TPlayerFootStamp_New(CPUState* ctx) {
    const u32 a4 = ctx->gpr[3], a5 = ctx->gpr[4], a6 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* allocate, and construct only when the allocation worked */
    ctx->gpr[29] = a4; ctx->gpr[30] = a5; ctx->gpr[31] = a6;
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, FOOTSTAMP_SIZE);                    /* Heap_Alloc */
    u32 result = mem;
    if (mem) result = guest_call(ctx, PSO3_TPlayerFootStamp_Ctor, mem, a4, a5, a6);       /* TPlayerFootStamp_Ctor */
    ctx->gpr[0] = result;
    ctx->gpr[3] = result;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* HandUI_MarkPlayableSquares: the UI object's fields, the player / card record strides and the stack args */
enum {
    HANDUI_CUR_PLAYER = 0x04,         /* u32 index of the current player */
    HANDUI_PLAYERS = 0x10,            /* -> the player records, HANDUI_PLAYER_STRIDE bytes each */
    HANDUI_PLAYER_STRIDE = 0x175C,
    HANDUI_CARD_STRIDE = 0x4C,        /* bytes per hand card record */
    HANDUI_HAND_CARDS = 0x30,         /* offset of the hand card records inside a player record */
    HANDUI_HAND_SIZE = 0x10,          /* 16 hand cards */
    HANDUI_PLAYER_COUNT = 4,
    HANDUI_CARDREC_ID = 0x08,         /* s16 card id inside the card record arg4 */
    STK_HANDUI_FLAGS = 0x08,          /* stack arg 9: the flags */
    STK_HANDUI_NO_CARD = 0x0C         /* stack arg 10: -1 */
};

/** 801F2C50 PSO3_HandUI_MarkPlayableSquares (54 instructions). Resets the AI simulation players, optionally marks the
 *  valid set squares for card record arg4 (a s16 at +8) of the current player, then marks, for all 4 players x 16 hand
 *  cards, whether each card is playable (PSO3_HandUI_MarkPlayableCard, stack args arg5 and -1). Saves r23-r31. */
void port_HandUI_MarkPlayableSquares(CPUState* ctx) {
    const u32 self = ctx->gpr[3], card = ctx->gpr[4], flags = ctx->gpr[5];
    const u32 old[9] = { ctx->gpr[23], ctx->gpr[24], ctx->gpr[25], ctx->gpr[26], ctx->gpr[27],
                         ctx->gpr[28], ctx->gpr[29], ctx->gpr[30], ctx->gpr[31] };
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[23] = self;
    ctx->gpr[25] = card;
    ctx->gpr[24] = flags;
    /* reset the simulated players, then (when a card is given) mark where it can be set */
    guest_call(ctx, PSO3_AI_Sim_ResetPlayers);                                      /* PSO3_AI_Sim_ResetPlayers(self) */
    const u32 player = g_u32(ctx, self + HANDUI_CUR_PLAYER);
    ctx->gpr[26] = player;
    if (card != 0) {
        const u32 players = g_u32(ctx, self + HANDUI_PLAYERS) + player * HANDUI_PLAYER_STRIDE;
        guest_call(ctx, PSO3_Board_MarkValidSetSquares, g_u32(ctx, self + 8), (u32)g_s16(ctx, card + HANDUI_CARDREC_ID), g_u32(ctx, players + 0x2C),
                   g_u32(ctx, self + 0x14), 0x10, flags);              /* PSO3_Board_MarkValidSetSquares */
    }
    /* for every player and every hand card: is it playable? */
    const u32 playerOffset = player * HANDUI_PLAYER_STRIDE;
    ctx->gpr[28] = playerOffset;
    for (u32 p = 0; p < HANDUI_PLAYER_COUNT; p++) {
        const u32 groupOffset = p * HANDUI_PLAYER_STRIDE;                            /* r31 */
        ctx->gpr[27] = p;
        ctx->gpr[31] = groupOffset;
        ctx->gpr[29] = 0xFFFFFFFFu;
        for (u32 c = 0; c < HANDUI_HAND_SIZE; c++) {
            const u32 cardOffset = c * HANDUI_CARD_STRIDE;                           /* r30 */
            ctx->gpr[25] = c;
            ctx->gpr[30] = cardOffset;
            const u32 base = g_u32(ctx, self + HANDUI_PLAYERS);                  /* r8 */
            const u32 rec = playerOffset + base;                       /* r7 */
            g_w32(ctx, sp + STK_HANDUI_FLAGS, flags);
            g_w32(ctx, sp + STK_HANDUI_NO_CARD, 0xFFFFFFFFu);
            guest_call(ctx, PSO3_HandUI_MarkPlayableCard, g_u32(ctx, self + 8), player, g_u32(ctx, rec + 0x28), g_u32(ctx, rec + 0x2C),
                       g_u32(ctx, rec + 8), base, base + (groupOffset + cardOffset + HANDUI_HAND_CARDS), g_u32(ctx, self + 0x14));   /* PSO3_HandUI_MarkPlayableCard */
        }
        ctx->gpr[25] = HANDUI_HAND_SIZE;
        ctx->gpr[30] = HANDUI_HAND_SIZE * HANDUI_CARD_STRIDE;
    }
    ctx->gpr[27] = HANDUI_PLAYER_COUNT;
    ctx->gpr[31] = HANDUI_PLAYER_COUNT * HANDUI_PLAYER_STRIDE;
    ctx->gpr[23] = old[0]; ctx->gpr[24] = old[1]; ctx->gpr[25] = old[2]; ctx->gpr[26] = old[3]; ctx->gpr[27] = old[4];
    ctx->gpr[28] = old[5]; ctx->gpr[29] = old[6]; ctx->gpr[30] = old[7]; ctx->gpr[31] = old[8];
    port_frame_leave(ctx, 0x40);
}

/* TCFigureLappy: fields, action flag bits, sound ids and the cached fixed-point values */
#define LAPPY_SE_38F0E 0x00038F0Eu     /* sound effect played by actions 0x10 and 0x400 */
#define LAPPY_SE_38F05 0x00038F05u     /* sound effect played by actions 0x20 and 0x40 */
#define LAPPY_SE_38F23 0x00038F23u     /* sound effect played when the scale-up effect starts */
enum {
    LAPPY_ANIM_STATE = 0xB8,          /* s16 animation state */
    LAPPY_SE_POS = 0x174,             /* the sound source position handed to SE_Play */
    LAPPY_CACHED_VALUE = 0x548,       /* u32 cached fixed-point value of the last 0x10 / 0x400 action */
    LAPPY_ACT_01 = 0x01, LAPPY_ACT_02 = 0x02, LAPPY_ACT_04 = 0x04, LAPPY_ACT_08 = 0x08,
    LAPPY_ACT_10 = 0x10, LAPPY_ACT_20 = 0x20, LAPPY_ACT_40 = 0x40, LAPPY_ACT_400 = 0x400,
    LAPPY_ACT10_SRC = -0x6F00,        /* r13 f32 27.0: converted to the cached value of action 0x10 */
    LAPPY_ACT10_DONE = -0x46A4,       /* r13 byte: the conversion above has been done */
    LAPPY_ACT10_VALUE = -0x46A8,      /* r13 word: its result */
    LAPPY_ACT400_SRC = -0x46C0,       /* r13 f32: converted to the cached value of action 0x400 */
    LAPPY_ACT400_DONE = -0x469C,      /* r13 byte: done flag */
    LAPPY_ACT400_VALUE = -0x46A0,     /* r13 word: its result */
    STK_LAPPY_FCTIWZ = 0x08           /* fctiwz scratch double */
};

/** 802013D8 PSO3_TCFigureLappy_OnActionFlags (92 instructions). Maps the action-flag bits (r4) to the figure's animation
 *  state (halfword at +0xB8), plays the matching sound effect and caches a fixed-point value for the 0x10/0x400 actions
 *  in the +0x548 field. Args: r3 = figure, r4 = flags. Returns 0. Host effects: sound effect calls (SE_Play). */
void port_TCFigureLappy_OnActionFlags(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[31] = flags; ctx->gpr[30] = self;
    /* each action bit selects an animation state; some also play a sound or cache a value */
    if (flags & LAPPY_ACT_01) g_w16(ctx, self + LAPPY_ANIM_STATE, 0);
    if (flags & LAPPY_ACT_02) g_w16(ctx, self + LAPPY_ANIM_STATE, 3);
    if (flags & LAPPY_ACT_08) g_w16(ctx, self + LAPPY_ANIM_STATE, 3);
    if (flags & LAPPY_ACT_10) {
        guest_call(ctx, PSO3_SE_Play_80130608, LAPPY_SE_38F0E /* lis 4; addi -0x70f2 */, self + LAPPY_SE_POS, 0, 0);
        g_w16(ctx, self + LAPPY_ANIM_STATE, 5);
        if (g_s8(ctx, SMALL_DATA(LAPPY_ACT10_DONE)) == 0) {
            const double f0 = g_f32(ctx, SMALL_DATA(LAPPY_ACT10_SRC));
            g_w8(ctx, SMALL_DATA(LAPPY_ACT10_DONE), 1);
            g_w32(ctx, SMALL_DATA(LAPPY_ACT10_VALUE), h132_g5_fctiwz_store(ctx, sp + STK_LAPPY_FCTIWZ, f0));
        }
        g_w32(ctx, self + LAPPY_CACHED_VALUE, g_u32(ctx, SMALL_DATA(LAPPY_ACT10_VALUE)));
    }
    if (flags & LAPPY_ACT_400) {
        guest_call(ctx, PSO3_SE_Play_80130608, LAPPY_SE_38F0E /* lis 4; addi -0x70f2 */, self + LAPPY_SE_POS, 0, 0);
        g_w16(ctx, self + LAPPY_ANIM_STATE, 5);
        if (g_s8(ctx, SMALL_DATA(LAPPY_ACT400_DONE)) == 0) {
            const double f0 = g_f32(ctx, SMALL_DATA(LAPPY_ACT400_SRC));
            g_w8(ctx, SMALL_DATA(LAPPY_ACT400_DONE), 1);
            g_w32(ctx, SMALL_DATA(LAPPY_ACT400_VALUE), h132_g5_fctiwz_store(ctx, sp + STK_LAPPY_FCTIWZ, f0));
        }
        g_w32(ctx, self + LAPPY_CACHED_VALUE, g_u32(ctx, SMALL_DATA(LAPPY_ACT400_VALUE)));
    }
    if (flags & LAPPY_ACT_04) g_w16(ctx, self + LAPPY_ANIM_STATE, 4);
    if (flags & LAPPY_ACT_20) {
        guest_call(ctx, PSO3_SE_Play_80130608, LAPPY_SE_38F05 /* lis 4; addi -0x70fb */, self + LAPPY_SE_POS, 0, 0);
        g_w16(ctx, self + LAPPY_ANIM_STATE, 6);
    }
    if (flags & LAPPY_ACT_40) {
        g_w16(ctx, self + LAPPY_ANIM_STATE, 7);
        guest_call(ctx, PSO3_SE_Play_80130608, LAPPY_SE_38F05 /* lis 4; addi -0x70fb */, self + LAPPY_SE_POS, 0, 0);
    }
    ctx->gpr[3] = 0;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum {
    LAPPY_EFFECT_DONE = 0x538,        /* u32: the scale-up effect already ran */
    LAPPY_SCALE = 0x200,              /* float scaled by the effect */
    LAPPY_QUERY_CACHE = 0x54C,        /* u32 cached query result (+0x10000 - 0x8000: rounded fixed point) */
    LAPPY_EVENT_CARD = 0x58,          /* s16 card slot inside the battle event */
    LAPPY_EVENT_KIND_SCALE = 9,       /* event kind (word at +0) that starts the effect */
    LAPPY_SLOT_BYTE = 0x1C,           /* s8 inside the card slot sub record: effect allowed when <= 0 */
    LAPPY_R2_2_0 = 0x4598,            /* f32 2.0: scale factor */
    STK_LAPPY_QUERY_OUT = 0x08        /* QueryOut14 result */
};

/** 80201668 PSO3_TCFigureLappy_OnBattleEvent (57 instructions). Lappy figure: on the first battle event of kind 9 for a card whose
 *  slot entry is flagged (sub-record byte 0x1C <= 0), plays a sound, scales the field at +0x200 and caches a query result in
 *  +0x54C; then always chains to the base-class handler. Args: r3 = self, r4/r5/r6 passed on (r5 = event, kind at +0, card at +0x58). */
void port_TCFigureLappy_OnBattleEvent(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], event = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[28] = self; ctx->gpr[29] = arg4; ctx->gpr[30] = event; ctx->gpr[31] = arg6;
    /* first matching event only: look the card's slot entry up through the battle context */
    if (g_u32(ctx, self + LAPPY_EFFECT_DONE) == 0 && event != 0) {
        u32 obj = guest_call(ctx, PSO3_TCFigureCreatureBase_GetCardSlotObj_802109FC, self, 0xFFFFFFFFu);          /* GetCardSlotObj(self, -1) */
        obj = guest_call(ctx, PSO3_TCFrameItem_Get_20_80201DA0, obj);                            /* obj->+0x20 */
        const u32 entry = guest_call(ctx, PSO3_BattleCtx_GetSlotEntry5910_8021CA44, obj, (u32)g_s16(ctx, event + LAPPY_EVENT_CARD));
        if (entry != 0) {
            const u32 sub = guest_call(ctx, PSO3_CardSlot_GetSubD8_80144FA0, entry);            /* entry + 0xD8 */
            if ((s8)g_u8(ctx, sub + LAPPY_SLOT_BYTE) <= 0 && g_u32(ctx, event) == LAPPY_EVENT_KIND_SCALE) {
                /* start the effect: sound, remember it, double the scale, cache the query result */
                guest_call(ctx, PSO3_SE_Play_80130608, LAPPY_SE_38F23 /* lis 4; addi -0x70dd */, self + LAPPY_SE_POS, 0, 0);   /* SE_Play */
                g_w32(ctx, self + LAPPY_EFFECT_DONE, 1);
                const float scale = g_f32(ctx, GUEST_R2 - LAPPY_R2_2_0);
                const float cur = g_f32(ctx, self + LAPPY_SCALE);
                set_fpr(ctx, 1, cur);
                set_fpr(ctx, 0, (float)(cur * scale));
                write_f32(ctx, self + LAPPY_SCALE, (float)(cur * scale));
                guest_call(ctx, PSO3_TCFigureCreature_QueryOut14, self, 0, sp + STK_LAPPY_QUERY_OUT);              /* QueryOut14(self, 0, &out) */
                ctx->gpr[3] = g_u32(ctx, sp + STK_LAPPY_QUERY_OUT) + 0x10000u;                /* addis r3,r3,1 */
                g_w32(ctx, self + LAPPY_QUERY_CACHE, ctx->gpr[3] - 0x8000u);            /* addi -0x8000 */
            }
        }
    }
    guest_call(ctx, PSO3_CFigure_OnBattleEvent, self, arg4, event, arg6);                  /* base-class OnBattleEvent */
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/* TCFigureLappy model loading (the RiRi figure uses the same model size) */
#define LAPPY_MODEL_TABLE      G_LAPPY_MODEL_TABLE   /* u32[figure type]: the loaded per-type models */
#define LAPPY_MODEL_NAMES      G_LAPPY_MODEL_NAMES   /* u32[figure type]: name pointers of the per-type models */
#define LAPPY_SHARED_MODEL_ARG G_LAPPY_SHARED_MODEL_ARG   /* last argument of the shared model's LoadByName */
enum {
    MODEL_ALLOC_SIZE = 0x444,         /* bytes of a TBinModel */
    BINMODEL_TEXTURES = 0x430,        /* binary model: -> table of 0x10-byte texture entries */
    LAPPY_FIGURE_TYPE = 0x550,        /* u32 figure type: index of the model tables */
    LAPPY_SHARED_MODEL = -0x46B0,     /* r13 word: -> the shared Lappy model */
    LAPPY_SHARED_NAME = -0x6EF4,      /* r13 word: -> the shared model's name */
    LAPPY_CHAIN_CACHE = -0x46B8,      /* r13 word: cached pointer chain of the type 9 model */
    LAPPY_CHAIN_CACHE_B = -0x46B4,    /* r13 word: cleared with it */
    LAPPY_TYPE_CHAIN = 9              /* figure type that caches the pointer chain */
};

/** 802019FC PSO3_TCFigureLappy_LoadModels (87 instructions). Loads (once) the shared Lappy model (global at r13-0x46B0) and
 *  the per-figure-type model (table 0x804D69F8, index = figure+0x550); returns 1 when both models have bit 10 set in
 *  their first word, else 0. For figure type 9 it also caches a pointer chain of the model into r13-0x46B8. */
void port_TCFigureLappy_LoadModels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 model_table = LAPPY_MODEL_TABLE;                                    /* lis -0x7fb3; addi 0x69f8 */
    ctx->gpr[31] = self;
    /* the shared model: allocate and load by name once */
    if (g_u32(ctx, SMALL_DATA(LAPPY_SHARED_MODEL)) == 0) {
        u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, MODEL_ALLOC_SIZE);
        if (model)
            model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 2, g_u32(ctx, SMALL_DATA(LAPPY_SHARED_NAME)), 0, 0, 0,
                               LAPPY_SHARED_MODEL_ARG /* lis -0x7fb9; addi 0x10d4 */);   /* PSO3_TBinModel_LoadByName */
        g_w32(ctx, SMALL_DATA(LAPPY_SHARED_MODEL), model);
    }
    /* the model of this figure type: the same, from the name table */
    if (g_u32(ctx, model_table + g_u32(ctx, self + LAPPY_FIGURE_TYPE) * 4) == 0) {
        u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, MODEL_ALLOC_SIZE);
        if (model) {
            const u32 idx = g_u32(ctx, self + LAPPY_FIGURE_TYPE);
            const u32 name = g_u32(ctx, LAPPY_MODEL_NAMES /* lis -0x7fb9; addi 0x1034 */ + idx * 4);
            model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 2, name, 0, 0, 0, 0);
        }
        g_w32(ctx, model_table + g_u32(ctx, self + LAPPY_FIGURE_TYPE) * 4, model);
    }
    /* ready when both models are loaded; type 9 also caches a pointer chain of its model */
    u32 result = 0;
    if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, SMALL_DATA(LAPPY_SHARED_MODEL))) != 0 &&
        guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, model_table + g_u32(ctx, self + LAPPY_FIGURE_TYPE) * 4)) != 0) {
        const u32 idx = g_u32(ctx, self + LAPPY_FIGURE_TYPE);
        if (idx == LAPPY_TYPE_CHAIN && g_u32(ctx, SMALL_DATA(LAPPY_CHAIN_CACHE)) == 0) {
            u32 p = g_u32(ctx, model_table + idx * 4);
            p = g_u32(ctx, p + BINMODEL_TEXTURES);
            p = g_u32(ctx, p + 8);
            p = g_u32(ctx, p + 4);
            p = g_u32(ctx, p + 4);
            g_w32(ctx, SMALL_DATA(LAPPY_CHAIN_CACHE), p);
            g_w32(ctx, SMALL_DATA(LAPPY_CHAIN_CACHE_B), 0);
        }
        result = 1;
    }
    ctx->gpr[3] = result;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TCFigureRiRi: fields, constants and tables */
#define RIRI_SCALE_TABLE       G_RIRI_SCALE_TABLE   /* f32[variant][3]: model scale per figure variant (12 bytes each) */
#define RIRI_MODEL_TABLE       G_FIG_TABLE_6A88   /* u32[variant]: the loaded per-variant models */
#define RIRI_MODEL_NAMES       G_RIRI_MODEL_NAMES   /* u32[variant]: name pointers of the per-variant models */
#define RIRI_SHARED_MODEL_ARG  G_RIRI_SHARED_MODEL_ARG   /* last argument of the shared model's LoadByName */
enum {
    RIRI_VTABLE = 0x18,
    RIRI_ANIM_STATE = 0xB8,           /* s16: nonzero while a motion plays (the particle is removed) */
    RIRI_TEXLIST = 0xFC,              /* -> the texture list */
    RIRI_SE_POS = 0x174,              /* sound source position */
    RIRI_BASE_ANGLE = 0x188,
    RIRI_ANGLE = 0x53C,
    RIRI_Y = 0x540,                   /* float: height of the model */
    RIRI_VARIANT = 0x544,             /* u32 figure variant: 2 / 3 / 4 cast a technique, others throw a bomb */
    RIRI_PARTICLE = 0x548,            /* -> the particle object that follows the figure */
    RIRI_STATE = 0x54C,               /* s32: 1 = spawn the effect when the motion frame is crossed */
    RIRI_VEC_A = 0x550,               /* float x,y,z: motion node point A (effect source) */
    RIRI_VEC_B = 0x55C,               /* float x,y,z: motion node point B (the particle position) */
    FIG_POS = 0x38,                   /* f32[3] world position (FIG_POS + 4 = y) */
    FIG_FRAME = 0xC0,                 /* f32 motion frame */
    RIRI_VT_PROGRESS = 0xC0,          /* vtable slot: motion progress (self, which) -> f1 */
    RIRI_SCALE_ENTRY_SIZE = 0xC,
    RIRI_PARTICLE_ID = 0xD1,
    RIRI_BOMB_SIZE = 0x70,            /* bytes of a RiRiBomb */
    RIRI_SHARED_MODEL = -0x45F8,      /* r13 word: -> the shared RiRi model */
    RIRI_SHARED_NAME = -0x6E74,       /* r13 word: -> its name */
    RIRI_R2_ZERO = 0x450C,            /* f32 0.0 */
    RIRI_R2_2_0 = 0x4500,             /* f32 2.0 */
    RIRI_R2_7_0 = 0x4504,             /* f32 7.0 */
    RIRI_R2_15 = 0x44FC,              /* f32 15.0: motion frame limit of the particle position */
    RIRI_R2_12 = 0x44F8,              /* f32 12.0: motion frame that spawns the effect */
    RIRI_R2_0_5 = 0x44F4              /* f32 0.5: sound trigger threshold */
};

/** 80205458 PSO3_TCFigureRiRi_DrawModel (54 instructions). Draws the RiRi figure's model: sets the texture list, pushes a
 *  matrix, translates by the figure's Y (+0x540), rotates by (+0x53C - +0x188), fills the figure's motion-parameter block
 *  (+0x550..+0x564) and three globals, scales by the entry [+0x544] of the 12-byte table at 0x8047219C and draws the
 *  motion with the env-map callback 0x802056D0. Host effects: GX/Ninja draw calls. */
void port_TCFigureRiRi_DrawModel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    /* texture list, matrix: move to the figure height, turn by (angle - base angle) */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, self + RIRI_TEXLIST));
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    const double c0 = g_f32(ctx, GUEST_R2 - RIRI_R2_ZERO);
    set_fpr(ctx, 1, c0);
    set_fpr(ctx, 2, g_f32(ctx, self + RIRI_Y));
    set_fpr(ctx, 3, c0);
    guest_call(ctx, PSO3_Nj_TranslateM_80387CA8, 0);                                /* PSO3_Nj_TranslateM(f1,f2,f3) */
    const u32 diff = g_u32(ctx, self + RIRI_ANGLE) - g_u32(ctx, self + RIRI_BASE_ANGLE);
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, diff);
    const u32 ang = g_u32(ctx, self + RIRI_ANGLE), base = g_u32(ctx, self + RIRI_BASE_ANGLE);
    /* publish the motion node data (globals) and fill the point block of the figure */
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - RIRI_R2_ZERO));
    g_w32(ctx, G_GAME_RIRI_NODE_INDEX, 0);
    g_w32(ctx, G_GAME_RIRI_NODE_ANGLE, base - ang);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - RIRI_R2_2_0));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - RIRI_R2_7_0));
    g_w32(ctx, G_GAME_RIRI_NODE_POINTS, self + RIRI_VEC_A);
    write_f32(ctx, self + RIRI_VEC_A, ctx->fpr[2]);
    write_f32(ctx, self + RIRI_VEC_A + 4, ctx->fpr[1]);
    write_f32(ctx, self + RIRI_VEC_A + 8, ctx->fpr[2]);
    write_f32(ctx, self + RIRI_VEC_B, ctx->fpr[2]);
    write_f32(ctx, self + RIRI_VEC_B + 4, ctx->fpr[0]);
    write_f32(ctx, self + RIRI_VEC_B + 8, ctx->fpr[2]);
    /* scale by the variant, then draw the motion with the env-map node callback */
    guest_call(ctx, PSO3_Nj_ScaleV_80388228, RIRI_SCALE_TABLE /* lis -0x7fb9; addi 0x219c */ + g_u32(ctx, self + RIRI_VARIANT) * RIRI_SCALE_ENTRY_SIZE);
    guest_call(ctx, PSO3_Nj_SetMotionCallback_80394100, PSO3_TCFigureRiRi_MotionNodeCallback /* lis -0x7fe0; addi 0x56d0 */);
    guest_call(ctx, PSO3_TCFigureCreatureBase_DrawMotionEnvMap, self);
    guest_call(ctx, PSO3_Nj_SetMotionCallback_80394100, 0);                                /* PSO3_Nj_SetMotionCallback(0) */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80205530 PSO3_TCFigureRiRi_MotionTick (104 instructions). RiRi figure per-frame update: keeps the particle at +0x548 alive and
 *  positioned (or deletes it while the motion halfword +0xB8 is non-zero), spawns the bomb / tech effect when the motion frame
 *  is crossed in state +0x54C == 1, then plays a sound when the motion progress (vtable +0xC0) passes the threshold. Arg: r3 = self. */
void port_TCFigureRiRi_MotionTick(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* idle: keep the particle alive and at the effect point, spawn the effect when the motion frame is crossed */
    if (g_s16(ctx, self + RIRI_ANIM_STATE) == 0) {
        if (g_u32(ctx, self + RIRI_PARTICLE) == 0) {
            const u32 particle = guest_call(ctx, PSO3_Particle_CreateFlag0, self + RIRI_VEC_B, RIRI_PARTICLE_ID);   /* Particle_CreateFlag0 */
            g_w32(ctx, self + RIRI_PARTICLE, particle);
            ctx->gpr[3] = g_u32(ctx, self + RIRI_PARTICLE);
            if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Flags2C_Set1, ctx->gpr[3]);        /* Flags2C_Set1 */
        }
        ctx->gpr[3] = g_u32(ctx, self + RIRI_PARTICLE);
        if (ctx->gpr[3] != 0) {
            const float limit = g_f32(ctx, GUEST_R2 - RIRI_R2_15);
            const float cur = g_f32(ctx, self + FIG_FRAME);
            set_fpr(ctx, 1, cur);
            set_fpr(ctx, 0, limit);
            if (cur < limit) guest_call(ctx, PSO3_TObj_SetPos70, ctx->gpr[3], self + RIRI_VEC_B);   /* TObj_SetPos70 */
            else guest_call(ctx, PSO3_Flags2C_Set1, ctx->gpr[3]);                              /* Flags2C_Set1 (also when NaN) */
        }
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - RIRI_R2_12));
        if (guest_call(ctx, PSO3_TObjMotion_FrameCrossed, self) != 0 && g_s32(ctx, self + RIRI_STATE) == 1) {   /* TObjMotion_FrameCrossed(self, f1) */
            guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 8, self + RIRI_VEC_A);                           /* Vec3_Copy(&pos, self+0x550) */
            const float base = g_f32(ctx, GUEST_R2 - RIRI_R2_12);
            const float zofs = g_f32(ctx, self + FIG_POS + 4);
            set_fpr(ctx, 1, base);
            set_fpr(ctx, 0, (float)(base + zofs));
            write_f32(ctx, sp + 0xC, (float)(base + zofs));
            const u32 kind = g_u32(ctx, self + RIRI_VARIANT);
            if (kind == 4 || kind == 2 || kind == 3) {
                ctx->gpr[3] = guest_call(ctx, PSO3_Global_Get46d0);                               /* Global_Get46d0 */
                guest_call(ctx, PSO3_TechEffect17C_New, ctx->gpr[3], sp + 8, g_u32(ctx, self + RIRI_BASE_ANGLE), 0xF);   /* TechEffect17C_New */
            } else {
                const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, RIRI_BOMB_SIZE);                       /* Heap_Alloc */
                if (mem != 0)
                    guest_call(ctx, PSO3_TCFigureRiRiBomb_Ctor, mem, self, sp + 8, g_u32(ctx, self + RIRI_BASE_ANGLE));   /* RiRiBomb_Ctor */
            }
        }
    } else {
        /* a motion plays: remove the particle */
        ctx->gpr[3] = g_u32(ctx, self + RIRI_PARTICLE);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);                                    /* MarkForDelete */
            g_w32(ctx, self + RIRI_PARTICLE, 0);
        }
    }
    {
        /* sound: when the motion progress rises through the threshold */
        const float thresh = g_f32(ctx, GUEST_R2 - RIRI_R2_0_5);
        u32 method = g_u32(ctx, g_u32(ctx, self + RIRI_VTABLE) + RIRI_VT_PROGRESS);
        ctx->gpr[12] = method; ctx->ctr = method;
        guest_call(ctx, method, self, 0);                                                 /* vtable +0xC0 (self, 0) -> f1 */
        set_fpr(ctx, 0, thresh);
        if (ctx->fpr[1] <= (double)thresh) {                                              /* cror eq,lt,eq; bne */
            method = g_u32(ctx, g_u32(ctx, self + RIRI_VTABLE) + RIRI_VT_PROGRESS);
            ctx->gpr[12] = method; ctx->ctr = method;
            guest_call(ctx, method, self, 1);                                             /* vtable +0xC0 (self, 1) -> f1 */
            set_fpr(ctx, 0, thresh);
            if (ctx->fpr[1] > (double)thresh)
                guest_call(ctx, PSO3_SE_Play_80130608, 0x40038F3Bu /* lis 0x4004; addi -0x70c5 */, self + RIRI_SE_POS, 0, 0);   /* SE_Play */
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802058C4 PSO3_TCFigureRiRi_LoadModels (70 instructions). Loads (once) the shared RiRi model at r13-0x45F8 and the
 *  model of this figure's variant (table 0x804D6A88, index = word at +0x544; model names at 0x80472188), allocating
 *  0x444 bytes for each and loading by name. Returns 1 when both models have bit 10 of word 0 set, else 0. */
void port_TCFigureRiRi_LoadModels(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    /* the shared RiRi model: allocate and load by name once */
    u32 model = g_u32(ctx, SMALL_DATA(RIRI_SHARED_MODEL));
    if (model == 0) {
        const u32 object = guest_call(ctx, PSO3_SysAlloc_8002C654, MODEL_ALLOC_SIZE);
        model = object;
        if (object)
            model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, object, 2, g_u32(ctx, SMALL_DATA(RIRI_SHARED_NAME)), 0, 0, 0,
                               RIRI_SHARED_MODEL_ARG /* lis -0x7fb9; addi 0x21d8 */);   /* PSO3_TBinModel_LoadByName */
        g_w32(ctx, SMALL_DATA(RIRI_SHARED_MODEL), model);
    }
    const u32 model_table = RIRI_MODEL_TABLE;                                     /* lis -0x7fb3; addi 0x6a88 */
    /* the model of this variant */
    if (g_u32(ctx, model_table + (g_u32(ctx, self + RIRI_VARIANT) << 2)) == 0) {
        const u32 object = guest_call(ctx, PSO3_SysAlloc_8002C654, MODEL_ALLOC_SIZE);
        u32 loaded = object;
        if (object) {
            const u32 name = g_u32(ctx, RIRI_MODEL_NAMES /* lis -0x7fb9; addi 0x2188 */ + (g_u32(ctx, self + RIRI_VARIANT) << 2));
            loaded = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, object, 2, name, 0, 0, 0, 0);
        }
        g_w32(ctx, model_table + (g_u32(ctx, self + RIRI_VARIANT) << 2), loaded);
    }
    /* 1 only when both models have bit 10 of word 0 set (loaded) */
    if (guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, g_u32(ctx, SMALL_DATA(RIRI_SHARED_MODEL))) != 0) {
        const u32 variant = g_u32(ctx, model_table + (g_u32(ctx, self + RIRI_VARIANT) << 2));
        ctx->gpr[3] = guest_call(ctx, PSO3_Word0_TestBit10_8001B67C, variant) != 0 ? 1 : 0;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8020C384 PSO3_TCFigureCreatureBase_SpawnFootStamp (18 instructions). Spawns a foot stamp for the creature (self):
 *  arg4 == 1 -> stamp kind 0, arg4 == 2 -> kind 1 (PSO3_TPlayerFootStamp_New(self, kind, self)); otherwise nothing. */
void port_TCFigureCreatureBase_SpawnFootStamp(CPUState* ctx) {
    const u32 self = ctx->gpr[3], kind = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* creature action 1 leaves a foot stamp of kind 0, action 2 one of kind 1 (the creature is also the owner) */
    if ((s32)kind == 1) guest_call(ctx, PSO3_TPlayerFootStamp_New, self, 0, self);
    else if ((s32)kind == 2) guest_call(ctx, PSO3_TPlayerFootStamp_New, self, 1, self);
    port_frame_leave(ctx, 0x10);
}

enum { GRIDREGION_ROWS = 16, GRIDREGION_LAST_WORD = 60 };   /* a region is 16 u32 rows of 16 bits; byte offset of its last row */

/** 80259388 PSO3_GridRegion_DrawLine (60 instructions). Bresenham line from (x0,y0) to (x1,y1) into the 16x16 bit grid
 *  `region`: clears it, then sets the bit of every cell on the line. Args: r3 = region, r4 = x0, r5 = y0, r6 = x1, r7 = y1. */
void port_GridRegion_DrawLine(CPUState* ctx) {
    const u32 region = ctx->gpr[3];
    s32 x = (s32)ctx->gpr[4], y = (s32)ctx->gpr[5];
    const s32 x1 = (s32)ctx->gpr[6], y1 = (s32)ctx->gpr[7];
    u32 saved_gprs[10];
    for (int i = 0; i < 10; i++) saved_gprs[i] = ctx->gpr[22 + i];
    const u32 sp = port_frame_enter(ctx, 0x30); (void)sp;
    ctx->gpr[22] = region; ctx->gpr[26] = (u32)x; ctx->gpr[25] = (u32)y; ctx->gpr[23] = (u32)x1; ctx->gpr[24] = (u32)y1;
    /* clear the region, then walk the line (Bresenham): steps along the longer axis, err accumulates the other */
    guest_call(ctx, PSO3_GridRegion_Clear, region);
    const s32 adx = (s32)guest_call(ctx, PSO3_Gx_Flush2, (u32)(x - x1));   /* PSO3_Gx_Flush2 (absolute value) */
    const s32 ady = (s32)guest_call(ctx, PSO3_Gx_Flush2, (u32)(y1 - y));
    const s32 stepx = (x < x1) ? 1 : -1;
    const s32 stepy = (y < y1) ? 1 : -1;
    s32 err;
    /* more horizontal than vertical: one cell per x */
    if (adx >= ady) {
        err = -adx;
        const s32 inc = (s32)((u32)ady << 1), dec = (s32)((u32)adx << 1);
        for (;;) {
            ctx->gpr[27] = (u32)err; ctx->gpr[26] = (u32)x; ctx->gpr[25] = (u32)y;
            guest_call(ctx, PSO3_GridRegion_SetBit, region, (u32)x, (u32)y);
            if (x == x1) break;
            err = (s32)((u32)err + (u32)inc);
            x += stepx;
            if (err >= 0) { err = (s32)((u32)err - (u32)dec); y += stepy; }
        }
    } else {
        /* more vertical: one cell per y */
        err = -ady;
        const s32 inc = (s32)((u32)adx << 1), dec = (s32)((u32)ady << 1);
        for (;;) {
            ctx->gpr[27] = (u32)err; ctx->gpr[26] = (u32)x; ctx->gpr[25] = (u32)y;
            guest_call(ctx, PSO3_GridRegion_SetBit, region, (u32)x, (u32)y);
            if (y == y1) break;
            err = (s32)((u32)err + (u32)inc);
            y += stepy;
            if (err >= 0) { err = (s32)((u32)err - (u32)dec); x += stepx; }
        }
    }
    for (int i = 0; i < 10; i++) ctx->gpr[22 + i] = saved_gprs[i];
    port_frame_leave(ctx, 0x30);
}

/** 802596C8 PSO3_GridRegion_AnyBit (12 instructions). Returns 1 when any of the 16 words at r3 is nonzero, else 0. */
void port_GridRegion_AnyBit(CPUState* ctx) {
    const u32 base = ctx->gpr[3];
    /* scan the rows; r4 ends up as the byte offset reached */
    u32 off = 0;
    for (u32 i = 0; i < GRIDREGION_ROWS; i++, off += 4) {
        ctx->gpr[0] = g_u32(ctx, base + off);
        if (ctx->gpr[0] != 0) { ctx->gpr[4] = off; ctx->gpr[3] = 1; return; }
    }
    ctx->gpr[4] = off;
    ctx->gpr[3] = 0;
}

/** 8025D874 PSO3_StructRows_Copy8 (10 instructions). Copies 64 bytes (16 words) from r4 to r3, two words per step. */
void port_StructRows_Copy8(CPUState* ctx) {
    const u32 dst = ctx->gpr[3], src = ctx->gpr[4];
    /* 8 steps of two words; a / b stay in r4 / r0 afterwards, r5 / r6 point at the last words */
    u32 a = 0, b = 0;
    for (int i = 0; i < 8; i++) {
        a = g_u32(ctx, src + i * 8);
        b = g_u32(ctx, src + i * 8 + 4);
        g_w32(ctx, dst + i * 8 + 0, a);
        g_w32(ctx, dst + i * 8 + 4, b);
    }
    ctx->gpr[0] = b; ctx->gpr[4] = a;
    ctx->gpr[5] = src + GRIDREGION_LAST_WORD; ctx->gpr[6] = dst + GRIDREGION_LAST_WORD;
    ctx->ctr = 0;
}

enum {
    AUCTION_TEXT_GROUP = 0x17,        /* text group of the menu string */
    AUCTION_TEXT_OK = 6,              /* string id: OK */
    AUCTION_OK_ITEM = 0x21,           /* item id of the OK entry */
    AUCTION_R2_ENTRY_WIDTH = 0x390C   /* f32 190.0: layout argument of LayoutEntriesVertical */
};

/** 802ACCE4 PSO3_AuctionUi_CreateOkMenu (30 instructions). Builds a one-item "OK" window menu: Create4(r4, 1), adds the
 *  text (group 0x17, id 6) with id 0x21, sets the window flags and lays the entries out vertically. Returns the menu. */
void port_AuctionUi_CreateOkMenu(CPUState* ctx) {
    const u32 parent = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 menu = guest_call(ctx, PSO3_TWindowMenu_Create4, parent, 1);              /* TWindowMenu_Create4 */
    ctx->gpr[31] = menu;
    /* one OK entry, window flags, vertical layout */
    const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, AUCTION_TEXT_GROUP, AUCTION_TEXT_OK);                /* Text_GetString */
    guest_call(ctx, PSO3_TWindow_AddItem, menu, text, AUCTION_OK_ITEM, 0);                     /* TWindow_AddItem */
    guest_call(ctx, PSO3_TWindowBase_SetFlag40, menu);                                    /* SetFlag40 */
    guest_call(ctx, PSO3_TWindow_SetFlag74Bit7, menu);                                    /* SetFlag74Bit7 */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - AUCTION_R2_ENTRY_WIDTH));
    guest_call(ctx, PSO3_TWindow_LayoutEntriesVertical, menu);                                    /* LayoutEntriesVertical(menu, f1) */
    ctx->gpr[3] = menu;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* Character select screens (TAdSinglePlyChrSelectGC / TAdEnterText / TAdChrSelSingle share this layout): fields of the screen object */
#define CHRSEL_SE_CANCEL      0x00051426u   /* sound effect: cancel */
#define CHRSEL_BUTTON_ROWS_A  G_CHRSEL_SLOT_POS_TABLE   /* button rect rows of group 1 (8 bytes each) */
#define CHRSEL_BUTTON_ROWS_B  G_ADSEL_PLAYER_BUTTONS   /* button rect rows of group 2 */
enum {
    CHRSEL_REQUEST_50 = 0x50,         /* nonzero: go on to state 0x15 (cleared when the screen closes) */
    CHRSEL_STEP = 0x20,               /* u32 sequence step */
    CHRSEL_SAVE_SLOT = 0x38,          /* u32 save slot being handled */
    CHRSEL_CURSOR_SLOT = 0x58,        /* u32 selected slot */
    CHRSEL_PLATE = 0x5C,              /* -> the character plate window */
    CHRSEL_PREVIEW = 0x60,            /* -> the character preview object */
    CHRSEL_PARENT = 0x68,             /* -> the parent selection object (has a state) */
    CHRSEL_CHILD = 0x6C,              /* -> the child selection object (state at +0x1C) */
    CHRSEL_BUTTON_MENU = 0x70,        /* -> the select menu that takes button rects */
    CHRSEL_POPUP_A = 0x80,            /* -> pop-up window A (closed on input) */
    CHRSEL_POPUP_B = 0x84,            /* -> pop-up window B (closed on input) */
    CHRSEL_MENU = 0x88,               /* -> the vertical menu */
    CHRSEL_SMALL_WINDOW = 0x8C,       /* -> the small window */
    CHRSEL_YESNO = 0x98,              /* -> the yes/no pop-up */
    CHRSEL_CARDOBJ = 0xA4,            /* -> the card object whose 0x80 flag is set */
    CHRSEL_FLAG_BYTE = -0x4FE4,       /* r13 byte cleared when the screen goes back */
    CHRSEL_SLOT_COUNT = 3,
    CHRSEL_FIRST_SAVE_SLOT = 4,       /* save slot index of cursor slot 0 */
    CHRSEL_PAD_CANCEL = 2             /* pad button that cancels */
};

/** 802AD008 PSO3_TAdSinglePlyChrSelectGC_CloseOnParentState (53 instructions). Closes the small window at +0x8C, then depending on
 *  the object at +0x6C (state +0x1C) and the parent state at +0x68 resets/sets menu state (+0x20 = 0x1D) and the flag byte at
 *  r13-0x4FE4. Arg: r3 = self. */
void port_TAdSinglePlyChrSelectGC_CloseOnParentState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    /* close the small window */
    ctx->gpr[3] = g_u32(ctx, self + CHRSEL_SMALL_WINDOW);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);                      /* MarkForDelete */
        g_w32(ctx, self + CHRSEL_SMALL_WINDOW, 0);
    }
    /* child state below 0x14: back to step 0x1D; state 0x1D: parent -> 1, child -> 1 */
    ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CHILD);
    ctx->gpr[3] = guest_call(ctx, PSO3_Get1C_801a56a4, ctx->gpr[3]);            /* +0x1C of the child */
    if ((s32)ctx->gpr[3] < 0x14) {
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, ctx->gpr[3]);        /* parent state */
        if ((s32)ctx->gpr[3] < 0xE) g_w32(ctx, self + CHRSEL_CURSOR_SLOT, 0);
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CARDOBJ);
        if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_CardObjFlags_Set80_Thunk, ctx->gpr[3]);   /* CardObjFlags_Set80_Thunk */
        ctx->gpr[3] = 0;
        g_w8(ctx, SMALL_DATA(CHRSEL_FLAG_BYTE), 0);
        g_w32(ctx, self + CHRSEL_STEP, 0x1D);
    } else {
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CHILD);
        ctx->gpr[3] = guest_call(ctx, PSO3_Get1C_801a56a4, ctx->gpr[3]);
        if (ctx->gpr[3] == 0x1D) {
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CARDOBJ);
            if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_CardObjFlags_Set80_Thunk, ctx->gpr[3]);
            ctx->gpr[3] = 0;
            g_w8(ctx, SMALL_DATA(CHRSEL_FLAG_BYTE), 0);
            g_w32(ctx, self + CHRSEL_STEP, 0x1D);
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
            guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_SetState, ctx->gpr[3], 1);               /* Parent_SetState(parent, 1) */
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CHILD);
            guest_call(ctx, PSO3_Object_Set1cB, ctx->gpr[3], 1);               /* Object_Set1cB(child, 1) */
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802AD160 PSO3_TAdSinglePlyChrSelectGC_CloseOnParentStateAlt (59 instructions). Per-frame step of the character
 *  select window: while the child object (+0x6C) state (+0x1C) is below 0x14 it clears +0x58 (parent state < 0xE),
 *  sets the card object's 0x80 flag, clears the byte at r13-0x4FE4 and goes to step 0x1D; when the parent state is 0x14
 *  it sets the child state to 0x1B and goes to step 0x25; when it is 0x13 it deletes the object at +0x80, sets the card
 *  flag, builds the vertical menu (stored at +0x88) and goes to step 0x24. Step is stored at +0x20. */
void port_TAdSinglePlyChrSelectGC_CloseOnParentStateAlt(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 childState = guest_call(ctx, PSO3_Get1C_801a56a4, g_u32(ctx, self + CHRSEL_CHILD));
    if ((s32)childState < 0x14) {
        if ((s32)guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) < 0xE)           /* Parent_GetState */
            g_w32(ctx, self + CHRSEL_CURSOR_SLOT, 0);
        const u32 cardObj = g_u32(ctx, self + CHRSEL_CARDOBJ);
        ctx->gpr[3] = cardObj;
        if (cardObj != 0) guest_call(ctx, PSO3_CardObjFlags_Set80_Thunk, cardObj);
        ctx->gpr[3] = 0;
        g_w8(ctx, SMALL_DATA(CHRSEL_FLAG_BYTE), 0);
        g_w32(ctx, self + CHRSEL_STEP, 0x1D);
    } else if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) == 0x14) {
        guest_call(ctx, PSO3_Object_Set1cB, g_u32(ctx, self + CHRSEL_CHILD), 0x1B);
        g_w32(ctx, self + CHRSEL_STEP, 0x25);
    } else if (guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) == 0x13) {
        const u32 old = g_u32(ctx, self + CHRSEL_POPUP_A);
        ctx->gpr[3] = old;
        if (old != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, old);
            g_w32(ctx, self + CHRSEL_POPUP_A, 0);
        }
        guest_call(ctx, PSO3_CardObjFlags_Set80_Thunk, g_u32(ctx, self + CHRSEL_CARDOBJ));
        g_w8(ctx, SMALL_DATA(CHRSEL_FLAG_BYTE), 0);
        const u32 menu = guest_call(ctx, PSO3_TWindow_BuildVerticalMenuAlt, self, 0);
        g_w32(ctx, self + CHRSEL_MENU, menu);
        g_w32(ctx, self + CHRSEL_STEP, 0x24);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802AD5E4 PSO3_TAdEnterText_HandleInput (99 instructions). Input handling of the character-slot text-entry screen: closes
 *  the two pop-up windows, then either cancels (pad button 2: sound, state 0x1A) or, with a slot selected, starts the
 *  overwrite confirmation (state 0x20) for the first used slot, or falls to state 0x26 when no slot is used. */
void port_TAdEnterText_HandleInput(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[31] = self;
    /* close both pop-ups */
    u32 w = g_u32(ctx, self + CHRSEL_POPUP_A);
    if (w) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + CHRSEL_POPUP_A, 0); }
    w = g_u32(ctx, self + CHRSEL_POPUP_B);
    if (w) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + CHRSEL_POPUP_B, 0); }
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */, CHRSEL_PAD_CANCEL)) {
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_CANCEL /* lis 5; addi 0x1426 */, 0, 0, 0);
        ctx->gpr[3] = 0x1B;
        g_w32(ctx, self + 0x28, 0x1B);
        g_w32(ctx, self + CHRSEL_STEP, 0x1A);
    } else if ((s32)guest_call(ctx, PSO3_Get1C_801a56a4, g_u32(ctx, self + CHRSEL_CHILD)) < 0x14) {
        if ((s32)guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, g_u32(ctx, self + CHRSEL_PARENT)) < 0xE)         /* ..._Parent_GetState */
            g_w32(ctx, self + CHRSEL_CURSOR_SLOT, 0);
        g_w32(ctx, self + CHRSEL_STEP, 0x1D);
    } else {
        /* from the cursor slot on, find the first used save slot and ask before overwriting it */
        u32 slot = g_u32(ctx, self + CHRSEL_CURSOR_SLOT);
        ctx->gpr[30] = slot;
        for (;;) {
            if (slot >= CHRSEL_SLOT_COUNT) { g_w32(ctx, self + CHRSEL_STEP, 0x26); break; }
            const u32 save = slot + CHRSEL_FIRST_SAVE_SLOT;
            ctx->gpr[29] = save;
            g_w32(ctx, self + CHRSEL_SAVE_SLOT, save);
            guest_call(ctx, PSO3_SaveSlot_SelectAndCopy, save);
            if (guest_call(ctx, PSO3_SaveSlot_IsUsed_Thunk3, save) != 0) {
                guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Preview_SetMode, g_u32(ctx, self + CHRSEL_PREVIEW), 2);   /* ..._Preview_SetMode */
                guest_call(ctx, PSO3_TAdEnterText_ResetFields, g_u32(ctx, self + CHRSEL_BUTTON_MENU));
                guest_call(ctx, PSO3_AdSelectMenu_AddButtonRect, g_u32(ctx, self + CHRSEL_BUTTON_MENU),
                           CHRSEL_BUTTON_ROWS_A /* lis -0x7fbe; addi -0xb58 */ + slot * 8);   /* PSO3_AdSelectMenu_AddButtonRect */
                guest_call(ctx, PSO3_TAdEnter_SetFlagB0, g_u32(ctx, self + CHRSEL_BUTTON_MENU));
                g_w32(ctx, self + CHRSEL_CURSOR_SLOT, slot);
                if (g_u32(ctx, self + CHRSEL_CARDOBJ))
                    guest_call(ctx, PSO3_TAdPlyStatusGC_UpdateLayoutC, g_u32(ctx, self + CHRSEL_CARDOBJ), 2);
                if (g_u32(ctx, self + CHRSEL_CARDOBJ))
                    guest_call(ctx, PSO3_TCCAdAeMultiPlyMoveFile_MoveCursorTo, g_u32(ctx, self + CHRSEL_CARDOBJ), 0, g_u32(ctx, self + CHRSEL_CURSOR_SLOT));   /* ..._MoveCursorTo */
                const u32 popup = guest_call(ctx, PSO3_Popup_CreateYesNoB2, self);
                g_w32(ctx, self + CHRSEL_YESNO, popup);
                g_w32(ctx, self + CHRSEL_STEP, 0x20);
                break;
            }
            slot++;
            ctx->gpr[30] = slot;
        }
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802AD770 PSO3_AdSelectMenu_HandleAddPlayerB (88 instructions). Menu handler: sets the pose, and on a pad press (Pad_IsPressed at
 *  0x804A2AE8, button 2) plays the cancel sound and goes to state 0x1A; otherwise returns to 0x1D (small state) or, for a larger
 *  child state, rebuilds the add-player buttons (7 buttons) and goes to state 0x1F. Arg: r3 = self. Host effects: pad read, sound. */
void port_AdSelectMenu_HandleAddPlayerB(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PREVIEW);
    guest_call(ctx, PSO3_TCCAdObjChrPlayer_SetPoseByMode_Thunk, ctx->gpr[3], 2);                       /* SetPoseByMode_Thunk(obj, 2) */
    if (guest_call(ctx, PSO3_Pad_IsPressed, G_PAD_MAIN /* lis -0x7fb6; addi 0x2ac8; addi 0x20 */, CHRSEL_PAD_CANCEL) != 0) {   /* Pad_IsPressed */
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_CANCEL /* lis 5; addi 0x1426 */, 0, 0, 0);   /* SE_Play */
        ctx->gpr[3] = 0x1B;
        g_w32(ctx, self + 0x28, 0x1B);
        g_w32(ctx, self + CHRSEL_STEP, 0x1A);
    } else {
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CHILD);
        ctx->gpr[3] = guest_call(ctx, PSO3_Get1C_801a56a4, ctx->gpr[3]);        /* child +0x1C */
        if ((s32)ctx->gpr[3] < 0x14) {
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
            ctx->gpr[3] = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, ctx->gpr[3]);    /* parent state */
            if ((s32)ctx->gpr[3] < 0xE) g_w32(ctx, self + CHRSEL_CURSOR_SLOT, 0);
            g_w32(ctx, self + CHRSEL_STEP, 0x1D);
        } else {
            /* rebuild the add-player buttons; button table rows: {0x8041F4A8 (lis -0x7fbe; addi -0xb58) : group 1}, {0x8041F4E0 (addi -0xb20) : group 2} */
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PLATE);
            guest_call(ctx, PSO3_TAdChrSelPlyPlateGC_ResetSelections, ctx->gpr[3]);                  /* ResetSelections */
            guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + CHRSEL_PLATE), CHRSEL_BUTTON_ROWS_A + 0x00, 1);
            guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + CHRSEL_PLATE), CHRSEL_BUTTON_ROWS_A + 0x08, 1);
            guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + CHRSEL_PLATE), CHRSEL_BUTTON_ROWS_A + 0x10, 1);
            guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + CHRSEL_PLATE), CHRSEL_BUTTON_ROWS_B + 0x00, 2);
            guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + CHRSEL_PLATE), CHRSEL_BUTTON_ROWS_B + 0x08, 2);
            guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + CHRSEL_PLATE), CHRSEL_BUTTON_ROWS_B + 0x10, 2);
            guest_call(ctx, PSO3_AdSelectMenu_AddPlayerButton, g_u32(ctx, self + CHRSEL_PLATE), CHRSEL_BUTTON_ROWS_B + 0x18, 2);
            g_w32(ctx, self + CHRSEL_STEP, 0x1F);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TAdChrSelSingle fields (named in readability round 3). */
enum {
    CHRSEL_SKIP_RELEASE = 0x54,   /* nonzero: leave the plate slot unreleased on re-create */
};

/** 802AE0F8 PSO3_TAdChrSelSingle_HandleInputJ (67 instructions). Back-out handler of the single-player character select: when the
 *  child state (+0x6C -> +0x1C) is <= 1 resets the plate slots (if the parent state is 1), plays the cancel sound and closes the
 *  parent (+0x68) and +0xA4 objects, state +0x20 = 0xB; for a larger child state with parent state 1 does the same close with
 *  +0x54 = 1. Arg: r3 = self. Host effect: sound. */
void port_TAdChrSelSingle_HandleInputJ(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CHILD);
    ctx->gpr[3] = guest_call(ctx, PSO3_Get1C_801a56a4, ctx->gpr[3]);
    if ((s32)ctx->gpr[3] <= 1) {
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, ctx->gpr[3]);
        if (ctx->gpr[3] == 1) {
            guest_call(ctx, PSO3_ChrSelPlate_ResetSlots);                               /* ChrSelPlate_ResetSlots */
            guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);                               /* ReleaseAllSlots */
        }
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PLATE);
        guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, ctx->gpr[3]);                      /* SetFlag4FC */
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_CANCEL /* lis 5; addi 0x1426 */, 0, 0, 0);   /* SE_Play */
        g_w32(ctx, self + CHRSEL_REQUEST_50, 0);
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, self + CHRSEL_PARENT, 0);
        }
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CARDOBJ);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, self + CHRSEL_CARDOBJ, 0);
        }
        g_w32(ctx, self + CHRSEL_STEP, 0xB);
    } else {
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, ctx->gpr[3]);
        if (ctx->gpr[3] == 1) {
            ctx->gpr[3] = 0;
            g_w32(ctx, self + CHRSEL_REQUEST_50, 0);
            g_w32(ctx, self + CHRSEL_SKIP_RELEASE, 1);
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
            if (ctx->gpr[3] != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
                g_w32(ctx, self + CHRSEL_PARENT, 0);
            }
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CARDOBJ);
            if (ctx->gpr[3] != 0) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
                g_w32(ctx, self + CHRSEL_CARDOBJ, 0);
            }
            g_w32(ctx, self + CHRSEL_STEP, 0xB);
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802AE2E0 PSO3_TAdChrSelSingle_HandleInputG (79 instructions). Like HandleInputJ (closes +0x8C first, no +0x50 store); for a
 *  child state > 1: state 0x19 sets the parent state 0xF and menu state 0x13; state 0x18 closes +0x80, flags +0xA4, builds the
 *  alternate vertical menu into +0x88 and sets state 0x12. Arg: r3 = self. Host effect: sound. */
void port_TAdChrSelSingle_HandleInputG(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, self + CHRSEL_SMALL_WINDOW);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
        g_w32(ctx, self + CHRSEL_SMALL_WINDOW, 0);
    }
    ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CHILD);
    ctx->gpr[3] = guest_call(ctx, PSO3_Get1C_801a56a4, ctx->gpr[3]);
    if ((s32)ctx->gpr[3] <= 1) {
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
        ctx->gpr[3] = guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_GetState, ctx->gpr[3]);
        if (ctx->gpr[3] == 1) {
            guest_call(ctx, PSO3_ChrSelPlate_ResetSlots);                               /* ChrSelPlate_ResetSlots */
            guest_call(ctx, PSO3_TCCAdMultiPlyChrSelect_ReleaseAllSlots);                               /* ReleaseAllSlots */
        }
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PLATE);
        guest_call(ctx, PSO3_TAdEnter_SetFlag4FC, ctx->gpr[3]);
        guest_call(ctx, PSO3_SE_Play_80130608, CHRSEL_SE_CANCEL /* lis 5; addi 0x1426 */, 0, 0, 0);   /* SE_Play */
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, self + CHRSEL_PARENT, 0);
        }
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CARDOBJ);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
            g_w32(ctx, self + CHRSEL_CARDOBJ, 0);
        }
        g_w32(ctx, self + CHRSEL_STEP, 0xB);
    } else {
        ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CHILD);
        ctx->gpr[3] = guest_call(ctx, PSO3_Get1C_801a56a4, ctx->gpr[3]);
        if (ctx->gpr[3] == 0x19) {
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_PARENT);
            guest_call(ctx, PSO3_TAdSinglePlyChrSelectGC_Parent_SetState, ctx->gpr[3], 0xF);             /* Parent_SetState(parent, 0xF) */
            g_w32(ctx, self + CHRSEL_STEP, 0x13);
        } else {
            ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CHILD);
            ctx->gpr[3] = guest_call(ctx, PSO3_Get1C_801a56a4, ctx->gpr[3]);
            if (ctx->gpr[3] == 0x18) {
                ctx->gpr[3] = g_u32(ctx, self + CHRSEL_POPUP_A);
                if (ctx->gpr[3] != 0) {
                    guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, ctx->gpr[3]);
                    g_w32(ctx, self + CHRSEL_POPUP_A, 0);
                }
                ctx->gpr[3] = g_u32(ctx, self + CHRSEL_CARDOBJ);
                guest_call(ctx, PSO3_CardObjFlags_Set80_Thunk, ctx->gpr[3]);              /* CardObjFlags_Set80_Thunk (no null check) */
                g_w8(ctx, SMALL_DATA(CHRSEL_FLAG_BYTE), 0);
                const u32 menu = guest_call(ctx, PSO3_TWindow_BuildVerticalMenuAlt, self, 1); /* TWindow_BuildVerticalMenuAlt(self, 1) */
                g_w32(ctx, self + CHRSEL_MENU, menu);
                g_w32(ctx, self + CHRSEL_STEP, 0x12);
            }
        }
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802B0F38 PSO3_TCCAdMultiPlyChrSelect_SetSubMenuStateOne (9 instructions). Sets the menu sequence state of r3 to 1. */
void port_TCCAdMultiPlyChrSelect_SetSubMenuStateOne(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    (void)port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCCMenuSeqBase_SetState, self, 1);                              /* TCCMenuSeqBase_SetState(self, 1) */
    port_frame_leave(ctx, 0x10);
}

/* Trade lists and the TTradeCardPlayer object */
enum {
    TRADELIST_ENTRIES = 0,            /* list: -> the entries */
    TRADELIST_COUNT = 4,              /* list: number of entries */
    TRADELIST_ENTRY_SIZE = 8,         /* entry: u32 card id (-1 = free), u32 count */
    TRADEPAIR_COUNT = 4,              /* offset of the count inside an entry */
    TRADE_CARD_COUNT = 0x2F0,         /* number of card ids */
    TRADE_OFFER_MAX = 3,              /* entries of the offered list */
    TRADEPLAYER_VTABLE = 0x18,
    TRADEPLAYER_ID = 0x20,            /* u32 player id */
    TRADEPLAYER_PARENT = 0x28,
    TRADEPLAYER_CTRL = 0x2C,          /* -> the trade control window */
    TRADEPLAYER_SUB_30 = 0x30,        /* -> a second trade window */
    TRADEPLAYER_OFFER = 0x34,         /* list: the cards offered (3 entries) */
    TRADEPLAYER_OWNED = 0x3C,         /* list: the cards the player owns (0x2F0 entries) */
    TRADECTRL_SIZE = 0x50             /* bytes of a TWindowTradeCtrl */
};

/** 802B6008 PSO3_List_FindSentinel (13 instructions). Leaf: walks the list {entries at +0, count at +4}, 8-byte entries, and
 *  returns the first entry whose first word is -1 (0 if none). Arg: r3 = list. */
void port_List_FindSentinel(CPUState* ctx) {
    const u32 list = ctx->gpr[3];
    const u32 count = g_u32(ctx, list + TRADELIST_COUNT);
    u32 entry = g_u32(ctx, list);
    ctx->gpr[0] = count;
    ctx->ctr = count;
    /* an entry is free when its card id word is -1 (0x10000 + id == 0xFFFF) */
    ctx->gpr[3] = entry;
    if ((s32)count > 0) {
        do {
            ctx->gpr[4] = g_u32(ctx, entry);
            ctx->gpr[0] = ctx->gpr[4] + 0x10000u;
            if (ctx->gpr[0] == 0xFFFFu) { ctx->gpr[3] = entry; return; }   /* word == -1 */
            entry += TRADELIST_ENTRY_SIZE;
            ctx->gpr[3] = entry;
            ctx->ctr = ctx->ctr - 1;
        } while (ctx->ctr != 0);
    }
    ctx->gpr[3] = 0;
}

/** 802B612C PSO3_TTradeCardPlayer_BuildCardCountList (54 instructions). Fills the (card id, count) pair list at self+0x3C
 *  with the cards the player owns: from the battle-stats counters (ids 0..0x2EF, count > 0) when online or the stats
 *  belong to this player's id, otherwise from the byte array returned by Object_ProcessGlobal2 (ids 1..0x2EF); then sorts it. */
void port_TTradeCardPlayer_BuildCardCountList(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[28] = self;
    u32 out = g_u32(ctx, self + TRADEPLAYER_OWNED);
    ctx->gpr[30] = out;
    /* offline and not this machine's player: only the owned-card byte array is known; otherwise read the battle stats */
    int use_stats = 1;
    if (guest_call(ctx, PSO3_Scene_IsOnlineOrOffline) == 0 &&
        g_u32(ctx, self + TRADEPLAYER_ID) != g_u32(ctx, G_GAME_HUD_SEAT))
        use_stats = 0;
    if (use_stats) {
        const u32 stats = guest_call(ctx, PSO3_GetBattleStats, g_u32(ctx, self + TRADEPLAYER_ID));
        ctx->gpr[29] = stats;
        guest_call(ctx, PSO3_BattleStats_Unscramble, stats);
        for (u32 id = 0; id < TRADE_CARD_COUNT; id++) {
            ctx->gpr[31] = id;
            const u32 n = guest_call(ctx, PSO3_CardCount_Get, stats, (u32)(s32)(int16_t)id);
            if ((s32)n > 0) {
                g_w32(ctx, out, id);
                g_w32(ctx, out + TRADEPAIR_COUNT, n);
                out += TRADELIST_ENTRY_SIZE;
                ctx->gpr[30] = out;
            }
        }
        guest_call(ctx, PSO3_BattleStats_Scramble, stats);
    } else {
        /* card id i + 1 owned n times when byte i = n */
        const u32 bytes = guest_call(ctx, PSO3_Object_ProcessGlobal2);
        if (bytes == 0) {
            ctx->gpr[3] = 0;
            goto done;
        }
        for (u32 i = 0; i < TRADE_CARD_COUNT - 1; i++) {
            const u32 n = g_u8(ctx, bytes + i);
            if ((s32)n > 0) {
                g_w32(ctx, out, i + 1);
                g_w32(ctx, out + TRADEPAIR_COUNT, n);
                out += TRADELIST_ENTRY_SIZE;
                ctx->gpr[30] = out;
            }
        }
    }
    /* sort the finished list by card name */
    guest_call(ctx, PSO3_CardCountList_SortByName, self + TRADEPLAYER_OWNED);
done:
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802B6204 PSO3_CardTrade_ApplyReceiveCards (37 instructions). Adds every received (card id, count) pair of the trade list
 *  (self->+0x30 query result) to the player's battle stats (unscramble, CardCount_Add per copy, scramble). Arg: r3 = self. */
void port_CardTrade_ApplyReceiveCards(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x20);
    ctx->gpr[26] = self;
    const u32 list = guest_call(ctx, PSO3_Object_QuerySub30, self);                /* Object_QuerySub30 */
    ctx->gpr[31] = list;
    if (list == 0) {
        ctx->gpr[3] = 0;
    } else {
        const u32 stats = guest_call(ctx, PSO3_GetBattleStats, g_u32(ctx, self + TRADEPLAYER_ID));   /* GetBattleStats */
        ctx->gpr[26] = stats;
        if (stats == 0) {
            ctx->gpr[3] = 0;
        } else {
            /* each pair is (card id, copies): add every copy to the stats */
            u32 pair = g_u32(ctx, list);
            ctx->gpr[27] = pair;
            guest_call(ctx, PSO3_BattleStats_Unscramble, stats);                        /* BattleStats_Unscramble */
            s32 index = 0;
            ctx->gpr[30] = 0;
            while (index < g_s32(ctx, list + TRADELIST_COUNT)) {
                const u32 cardId = g_u32(ctx, pair), copies = g_u32(ctx, pair + TRADEPAIR_COUNT);
                ctx->gpr[29] = cardId;
                ctx->gpr[28] = copies;
                s32 left = (s32)copies;
                while (left > 0) {
                    guest_call(ctx, PSO3_CardCount_Add, stats, (u32)(s32)(s16)cardId);    /* CardCount_Add(stats, (s16)id) */
                    left--;
                    ctx->gpr[28] = (u32)left;
                }
                index++;
                pair += TRADELIST_ENTRY_SIZE;
                ctx->gpr[30] = (u32)index;
                ctx->gpr[27] = pair;
            }
            guest_call(ctx, PSO3_BattleStats_Scramble, stats);                        /* BattleStats_Scramble */
        }
    }
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802B6298 PSO3_CardTrade_ApplyGiveCards (37 instructions). Removes the cards of a trade's give list from the battle
 *  stats: for each (card id, count) pair of the list at GetAt34(r3)->[0] (count of pairs at +4), CardCount_Remove(stats,
 *  id) is called `count` times, with BattleStats_Unscramble before and Scramble after. */
void port_CardTrade_ApplyGiveCards(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old26 = ctx->gpr[26], old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[26] = self;
    const u32 trade = guest_call(ctx, PSO3_Object_GetAt34, self);                  /* Object_GetAt34 = self + 0x34 */
    ctx->gpr[31] = trade;
    if (trade) {
        const u32 stats = guest_call(ctx, PSO3_GetBattleStats, g_u32(ctx, self + TRADEPLAYER_ID));   /* GetBattleStats */
        ctx->gpr[26] = stats;
        if (stats) {
            /* each entry is (card id, copies): remove every copy from the stats */
            u32 entry = g_u32(ctx, trade);
            ctx->gpr[27] = entry;
            guest_call(ctx, PSO3_BattleStats_Unscramble, stats);                           /* BattleStats_Unscramble */
            for (s32 i = 0; i < g_s32(ctx, trade + TRADELIST_COUNT); i++, entry += TRADELIST_ENTRY_SIZE) {
                const u32 card = g_u32(ctx, entry);
                s32 count = g_s32(ctx, entry + TRADEPAIR_COUNT);
                ctx->gpr[30] = (u32)i; ctx->gpr[27] = entry; ctx->gpr[29] = card; ctx->gpr[28] = (u32)count;
                while (count > 0) {
                    guest_call(ctx, PSO3_CardCount_Remove, stats, (u32)(s32)(s16)card);   /* CardCount_Remove(stats, extsh id) */
                    count--;
                    ctx->gpr[28] = (u32)count;
                }
            }
            guest_call(ctx, PSO3_BattleStats_Scramble, stats);                           /* BattleStats_Scramble */
        }
    }
    ctx->gpr[26] = old26; ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802B6444 PSO3_Object_ProcessSub2c (11 instructions). If the sub-object at +0x2C exists, calls Object_Set1cByte20 on it. */
void port_Object_ProcessSub2c(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    const u32 sub = g_u32(ctx, self + TRADEPLAYER_CTRL);
    ctx->gpr[3] = sub;
    if (sub) guest_call(ctx, PSO3_Object_Set1cByte20, sub);
    port_frame_leave(ctx, 0x10);
}

/** 802B6470 PSO3_TWindow_ResetFilteredViaThunk (11 instructions). If the window has a sub object at +0x2C, resets it through
 * 0x8029E9D0. r3 = window. */
void port_TWindow_ResetFilteredViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[3] = g_u32(ctx, self + TRADEPLAYER_CTRL);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_TWindow_ResetAndClampWithFilterViaThunk, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 802B649C PSO3_TWindow_ResetFilteredViaThunk2 (11 instructions). Calls PSO3_TWindow_ResetAndClampWithFilterViaThunk2
 *  on the object at +0x2C when there is one. */
void port_TWindow_ResetFilteredViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 inner = g_u32(ctx, self + TRADEPLAYER_CTRL);
    ctx->gpr[3] = inner;
    if (inner != 0) guest_call(ctx, PSO3_TWindow_ResetAndClampWithFilterViaThunk2, inner);
    port_frame_leave(ctx, 0x10);
}

/** 802B6520 PSO3_TWindowTradeCtrl_Create (26 instructions). Replaces the trade-control window object at +0x2C: marks the old
 *  one for deletion, allocates a new 0x50-byte object and constructs it with (self, [+0x20], [+0x28]). */
void port_TWindowTradeCtrl_Create(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = self;
    const u32 old = g_u32(ctx, self + TRADEPLAYER_CTRL);
    if (old) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, old);
        g_w32(ctx, self + TRADEPLAYER_CTRL, 0);
    }
    u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, TRADECTRL_SIZE);
    if (obj)
        obj = guest_call(ctx, PSO3_TWindowTradeCtrl_Ctor, obj, self, g_u32(ctx, self + TRADEPLAYER_ID), g_u32(ctx, self + TRADEPLAYER_PARENT));   /* ..._Ctor */
    g_w32(ctx, self + TRADEPLAYER_CTRL, obj);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802B66D4 PSO3_List_AddToEntryByKey (45 instructions). Moves `amount` (r5) of item `key` (r4) from list +0x3C to list
 *  +0x34: adds to the existing entry, or fills the first free (sentinel) slot, then subtracts from the source entry and
 *  refreshes the windows. Returns 1 on success, 0 when no free slot / no source entry. */
void port_List_AddToEntryByKey(CPUState* ctx) {
    const u32 self = ctx->gpr[3], key = ctx->gpr[4], amount = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20); (void)sp;
    ctx->gpr[29] = self; ctx->gpr[30] = key; ctx->gpr[31] = amount;
    /* add to the entry of the offer list, or take a free slot for it */
    u32 entry = guest_call(ctx, PSO3_List_FindEntryByKey, self + TRADEPLAYER_OFFER, key, amount);
    if (entry) {
        g_w32(ctx, entry + TRADEPAIR_COUNT, g_u32(ctx, entry + TRADEPAIR_COUNT) + amount);
    } else {
        entry = guest_call(ctx, PSO3_List_FindSentinel, self + TRADEPLAYER_OFFER);
        if (entry == 0) { ctx->gpr[3] = 0; goto done; }
        g_w32(ctx, entry, key);
        g_w32(ctx, entry + TRADEPAIR_COUNT, amount);
    }
    /* take the same amount from the owned list */
    entry = guest_call(ctx, PSO3_List_FindEntryByKey, self + TRADEPLAYER_OWNED, key);
    if (entry == 0) { ctx->gpr[3] = 0; goto done; }
    g_w32(ctx, entry + TRADEPAIR_COUNT, g_u32(ctx, entry + TRADEPAIR_COUNT) - amount);
    guest_call(ctx, PSO3_TWindow_ResetFilteredViaThunk2, self);
    if (g_u32(ctx, self + TRADEPLAYER_SUB_30))
        guest_call(ctx, PSO3_TWindow_ResetFilteredViaThunk, g_u32(ctx, self + TRADEPLAYER_SUB_30));
    ctx->gpr[3] = 1;
done:
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802B67D8 PSO3_Scene_IsOnlineOrOfflineViaThunk (24 instructions). Adds (key r4, amount r5) via List_AddToEntryByKey; on success
 *  forwards the same pair to the object at +0x28 (if any) and returns 1, else returns 0. Args: r3 = self, r4 = key, r5 = amount. */
void port_Scene_IsOnlineOrOfflineViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self; ctx->gpr[30] = arg4; ctx->gpr[31] = arg5;
    if (guest_call(ctx, PSO3_List_AddToEntryByKey, self, arg4, arg5) != 0) {
        ctx->gpr[3] = g_u32(ctx, self + TRADEPLAYER_PARENT);
        if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Scene_IsOnlineOrOffline_Thunk2, ctx->gpr[3], arg4, arg5);
        ctx->gpr[3] = 1;
    } else {
        ctx->gpr[3] = 0;
    }
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 802B6B54 PSO3_TTradeCardPlayer_Dtor (27 instructions). Destructor: sets the vtable (0x80480790) at +0x18, frees the
 *  buffers at +0x3C and +0x34, runs the TObject destructor, and frees the object when arg4 (s16) > 0. Returns self. */
void port_TTradeCardPlayer_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        ctx->gpr[4] = G_CARDRULER_HI;                                     /* lis -0x7fb8 */
        g_w32(ctx, self + TRADEPLAYER_VTABLE, VTABLE_TTradeCardPlayer);
        guest_call(ctx, PSO3_SysFree_Thunk19, self + TRADEPLAYER_OWNED);
        guest_call(ctx, PSO3_SysFree_Thunk19, self + TRADEPLAYER_OFFER);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802B6BC0 PSO3_TTradeCardPlayer_Ctor (34 instructions). Constructs a trade-card player object: base TObject ctor (r4 passed
 *  through), vtable 0x80480790, fields +0x20 = r5, +0x28 = r4, two card-count lists (3 and 0x2F0 entries) and the built count
 *  list. Args: r3 = self, r4 = parent/owner, r5 = id. Returns self. */
void port_TTradeCardPlayer_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self; ctx->gpr[30] = arg4; ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);                           /* TObject_Ctor(self, r4) */
    g_w32(ctx, self + TRADEPLAYER_VTABLE, VTABLE_TTradeCardPlayer);
    g_w32(ctx, self, g_u32(ctx, G_TTRADECARDPLAYER_CLASS_PTR));
    g_w16(ctx, self + 0x1C, 0);
    g_w32(ctx, self + TRADEPLAYER_ID, arg5);
    g_w32(ctx, self + 0x24, 0);
    g_w32(ctx, self + TRADEPLAYER_PARENT, arg4);
    g_w32(ctx, self + TRADEPLAYER_CTRL, 0);
    g_w32(ctx, self + TRADEPLAYER_SUB_30, 0);
    guest_call(ctx, PSO3_CardCountList_Alloc, self + TRADEPLAYER_OFFER, TRADE_OFFER_MAX);                       /* CardCountList_Alloc(&list, 3) */
    guest_call(ctx, PSO3_CardCountList_Alloc, self + TRADEPLAYER_OWNED, TRADE_CARD_COUNT);                   /* CardCountList_Alloc(&list, 0x2F0) */
    guest_call(ctx, PSO3_TTradeCardPlayer_BuildCardCountList, self);                                 /* BuildCardCountList */
    ctx->gpr[3] = self;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

enum {
    CCRULE_ENTRY_SIZE = 0x8C,         /* bytes per rule table entry */
    CCRULE_DECK_CHECK_BYTE = 0x66     /* s8 inside an entry */
};
#define CCRULE_TABLE G_RESULT_TABLE      /* the rule table */

/** 802C5828 PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk2 (21 instructions). When IsDeckCheckEnabled(r3) is true, returns
 *  the signed byte at +0x66 of entry r3 of the 0x8C-byte table at 0x804F2FE8, else 0. */
void port_TCCRuleSelectMenu_IsDeckCheckEnabled_Thunk2(CPUState* ctx) {
    const u32 rule = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10); (void)sp;
    ctx->gpr[31] = rule;
    if (guest_call(ctx, PSO3_TCCRuleSelectMenu_IsDeckCheckEnabled, rule) != 0)
        ctx->gpr[3] = (u32)g_s8(ctx, CCRULE_TABLE /* lis -0x7fb1; addi 0x2fe8 */ + rule * CCRULE_ENTRY_SIZE + CCRULE_DECK_CHECK_BYTE);
    else
        ctx->gpr[3] = 0;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

enum {
    TEXCTRL_VTABLE = 0x18,
    TEXCTRL_VALUE = 0x1C,             /* u32: becomes TEXCTRL_VALUE_DEFAULT for classes without a texture entry */
    TEXCTRL_CLASS = 0x20,             /* s32 player class index (0..0x17) */
    TEXCTRL_PORTRAIT = 0x24,          /* portrait texture object */
    TEXCTRL_BODY = 0x28,              /* body texture object */
    TEXCTRL_FACE = 0x2C,              /* face texture object */
    TEXCTRL_OBJ = 0x38,               /* u32: the constructor argument (the player / the other object) */
    TEXCTRL_CLASS_COUNT = 0x18,
    TEXCTRL_ENTRY_UNUSED = 0x40,      /* table value: class has no entry */
    TEXCTRL_VALUE_DEFAULT = 0xC
};
#define TEXCTRL_CLASS_TABLE G_TEXCTRL_CLASS_TABLE   /* s32[class]: texture entry per player class */

/* TCCPlayerTexCtrl fields (named in readability round 3). */
enum {
    TEXCTRL_MODEL = 0x30,   /* model object, released in the destructor */
    TEXCTRL_PLAYER = 0x34,   /* the player object */
    TEXCTRL_SAVED_TEX = 0x3C,   /* saved portrait texture word 0 (3 words) */
    TEXCTRL_SAVED_TEX_1 = 0x40,   /* saved portrait texture word 1 */
    TEXCTRL_SAVED_TEX_2 = 0x44,   /* saved portrait texture word 2 */
};

/** 802CA1F8 PSO3_TCCPlayerTexCtrl_Ctor (45 instructions). Constructs a player texture controller: TObject ctor with parent = r5,
 *  vtable 0x80481108, small-data copies into +0x00 / +0x20, zeroed fields, +0x38 = r4; the value at +0x1C becomes 0xC when the
 *  +0x20 index is out of 0..0x17 or its entry in the table at 0x80421DB8 is 0x40. Args: r3 = self, r4 = value, r5 = parent. Returns self. */
void port_TCCPlayerTexCtrl_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg4; ctx->gpr[30] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg5);                           /* TObject_Ctor(self, parent) */
    g_w32(ctx, self + TEXCTRL_VTABLE, VTABLE_TCCPlayerTexCtrl);
    g_w32(ctx, self, g_u32(ctx, G_TCCPLAYERTEXCTRL_CLASS_PTR));
    g_w32(ctx, self + TEXCTRL_VALUE, 0);
    g_w32(ctx, self + TEXCTRL_CLASS, g_u32(ctx, SMALL_DATA(-0x6978)));
    g_w32(ctx, self + TEXCTRL_PORTRAIT, 0);
    g_w32(ctx, self + TEXCTRL_BODY, 0);
    g_w32(ctx, self + TEXCTRL_FACE, 0);
    g_w32(ctx, self + TEXCTRL_MODEL, 0);
    g_w32(ctx, self + TEXCTRL_PLAYER, 0);
    g_w32(ctx, self + TEXCTRL_OBJ, arg4);
    g_w32(ctx, self + TEXCTRL_SAVED_TEX, 0);
    g_w32(ctx, self + TEXCTRL_SAVED_TEX_1, 0);
    g_w32(ctx, self + TEXCTRL_SAVED_TEX_2, 0);
    /* classes outside the table, or without an entry, use the default value */
    const s32 index = g_s32(ctx, self + TEXCTRL_CLASS);
    if (index < 0 || index >= TEXCTRL_CLASS_COUNT || g_s32(ctx, TEXCTRL_CLASS_TABLE /* lis -0x7fbe; addi 0x1db8 */ + (u32)index * 4u) == TEXCTRL_ENTRY_UNUSED)
        g_w32(ctx, self + TEXCTRL_VALUE, TEXCTRL_VALUE_DEFAULT);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TAnimLoopCtrl: fields and the shared vtable */
#define ANIMLOOP_VTABLE G_ANIMLOOP_VTABLE
enum {
    ANIMLOOP_VT_FIELD = 0x18,
    ANIMLOOP_TARGET = 0x1C,           /* -> the controlled object */
    ANIMLOOP_COUNTDOWN = 0x20,        /* u32 frames the flag stays set */
    ANIMLOOP_HOLD_FRAMES = 2,
    STK_ANIMLOOP_R31 = 0x0C
};

/** 802D1424 PSO3_TAnimLoopCtrl_Update (35 instructions). Keeps a countdown at +0x20: while the animation sub object of the
 * controller's target (+0x1C) is playing (or the target's object has a nonzero field A0) the countdown is set to 2; a
 * nonzero countdown is decremented and flag 0x10 is set in the control, a zero one clears the flag. r3 = controller. */
void port_TAnimLoopCtrl_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + STK_ANIMLOOP_R31, old31);
    ctx->gpr[31] = self;
    /* playing (or the target's object has a nonzero A0): restart the countdown */
    const u32 sub = guest_call(ctx, PSO3_Obj_GetSub20_801DEA0C, g_u32(ctx, self + ANIMLOOP_TARGET));        /* GetSub20 */
    if (sub) {
        int refresh = guest_call(ctx, PSO3_AnimCtl_IsPlaying_8021767C, sub, 0xFFFFFFFFu) != 0;         /* AnimCtl_IsPlaying(sub, -1) */
        if (!refresh) {
            const u32 word0 = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, g_u32(ctx, self + ANIMLOOP_TARGET));
            refresh = guest_call(ctx, PSO3_Object_GetA0_801DF484, word0) != 0;                    /* Object_GetA0 */
        }
        if (refresh) { ctx->gpr[0] = ANIMLOOP_HOLD_FRAMES; g_w32(ctx, self + ANIMLOOP_COUNTDOWN, ANIMLOOP_HOLD_FRAMES); }
    }
    /* running: count down and keep flag 0x10 set; run out: clear it */
    ctx->gpr[3] = g_u32(ctx, self + ANIMLOOP_COUNTDOWN);
    if (ctx->gpr[3]) {
        ctx->gpr[0] = ctx->gpr[3] - 1;
        const u32 left = ctx->gpr[0];
        ctx->gpr[3] = self;
        g_w32(ctx, self + ANIMLOOP_COUNTDOWN, left);
        guest_call(ctx, PSO3_UIObject_SetFlag0x10_80018538, self);                                        /* UIObject_SetFlag0x10 */
    } else {
        guest_call(ctx, PSO3_TAdDrawLineTask_ClearFlag10_80018220, self);                                        /* ClearFlag10 */
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802D14B0 PSO3_TAnimLoopCtrl_Dtor (22 instructions). Destructor: sets the vtable (0x80481470) at +0x18, runs the
 *  TObject destructor and frees the object when arg4 (s16) > 0. Returns self. */
void port_TAnimLoopCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self != 0) {
        ctx->gpr[5] = G_CARDRULER_HI;                                     /* lis -0x7fb8 */
        g_w32(ctx, self + ANIMLOOP_VT_FIELD, ANIMLOOP_VTABLE /* lis -0x7fb8; addi 0x1470 */);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 802D1508 PSO3_Object_CtorThunk5 (19 instructions). Constructs a small object: TObject ctor (r4 passed through), vtable
 *  0x80481470, +0x1C = r5, +0x20 = 0. Args: r3 = self, r4 = parent, r5 = value. Returns self. */
void port_Object_CtorThunk5(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    (void)port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self; ctx->gpr[31] = arg5;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);                           /* TObject_Ctor(self, r4) */
    g_w32(ctx, self + ANIMLOOP_VT_FIELD, ANIMLOOP_VTABLE /* lis -0x7fb8; addi 0x1470 */);
    g_w32(ctx, self + ANIMLOOP_TARGET, arg5);
    g_w32(ctx, self + ANIMLOOP_COUNTDOWN, 0);
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
