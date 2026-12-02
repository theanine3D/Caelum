/* Batch73 readable ports: object list queries, memory card build / open, camera springs, menu updates (temp/audit_1108/b73) (pso_ep3_ports_batch73.md). */
#include "port.h"
#include "../ui/pc_prompts.h"
#include "canonical_data.h"

/* Constant pool entries (f32 at r2 - offset) used below; values read with tools/port_peek.py. */
#define MOVETO_MIN CONST_POOL_BELOW(0x7B50)        /* f32 0.0: lower clamp of Vec3_MoveToward */
#define MOVETO_MAX CONST_POOL_BELOW(0x7B4C)        /* f32 1.0: upper clamp of Vec3_MoveToward */
#define SPRING_STEP CONST_POOL_BELOW(0x5758)       /* f32 0.003: rate change per frame */
#define SPRING_MAX_A CONST_POOL_BELOW(0x575C)      /* f32 0.1: upper rate limit, far ladder step */
#define SPRING_MAX_B CONST_POOL_BELOW(0x5754)      /* f32 0.0066667: upper rate limit, near ladder step */
#define SPRING_MIN_A CONST_POOL_BELOW(0x5750)      /* f32 -0.1: lower rate limit, far ladder step */
#define SPRING_MIN_B CONST_POOL_BELOW(0x574C)      /* f32 -0.0066667: lower rate limit, near ladder step */
#define SPRING_REST CONST_POOL_BELOW(0x5764)       /* f32 0.0: rate once on target */
#define CHARCREATE_ZOOM CONST_POOL_BELOW(0x5760)   /* f32 1.0: char-create camera zoom */
#define SEG_ZERO CONST_POOL_BELOW(0x7CE8)          /* f32 0.0 */
#define SEG_EPSILON CONST_POOL_BELOW(0x7CDC)       /* f32 1e-5: replaces a zero segment length */
#define SEG_ONE CONST_POOL_BELOW(0x7CCC)           /* f32 1.0 */
#define DFLY_ZERO CONST_POOL_BELOW(0x6C68)         /* f32 0.0 */
#define DFLY_RAND_SCALE G_DFLY_RAND_SCALE   /* f32 1/32768: maps a signed rand() to -1..1 */
#define DFLY_FULL_TURN CONST_POOL_BELOW(0x6C74)    /* f32 360.0: degrees */
#define DFLY_DEG_TO_ANGLE CONST_POOL_BELOW(0x6C78) /* f32 182.044 = 65536 / 360: degrees to angle units */
#define SWING_RAND_SCALE CONST_POOL_BELOW(0x6C50)  /* f32 1/32768 */
#define SWING_P1 CONST_POOL_BELOW(0x6C4C)          /* f32 0.125: state 1 when roll <= this */
#define SWING_P2 CONST_POOL_BELOW(0x6C48)          /* f32 0.25 */
#define SWING_P3 CONST_POOL_BELOW(0x6C44)          /* f32 0.375 */
#define SWING_P4 CONST_POOL_BELOW(0x6C40)          /* f32 0.5 */
#define ENVSND_ZERO CONST_POOL_BELOW(0x62C0)       /* f32 0.0 */
#define ENVSND_MAX_DIST CONST_POOL_BELOW(0x62B0)   /* f32 300.0: audible distance */
#define ENVSND_DIST_MUL CONST_POOL_BELOW(0x62AC)   /* f32 2.0: distance factor on the large scenes */
#define ENVSND_FAR CONST_POOL_BELOW(0x62A8)        /* f32 10000.0: start value of the nearest-player search */
#define ENVSND_LEVEL_MAX CONST_POOL_BELOW(0x62B4)  /* f32 127.0: top of the pan / volume range */
#define ENVSND_NEAR CONST_POOL_BELOW(0x62A4)       /* f32 40.0: full-volume distance */
#define MENU_FADE_OUT_STEP CONST_POOL_BELOW(0x569C) /* f32 -1/12: fade-out change per frame */
#define MENU_FADE_MIN CONST_POOL_BELOW(0x56B4)     /* f32 0.0 */
#define MENU_FADE_IN_STEP CONST_POOL_BELOW(0x5698) /* f32 1/6: fade-in change per frame */
#define MENU_FADE_MAX CONST_POOL_BELOW(0x56D4)     /* f32 1.0 */
#define MENU_SCROLL_EASE CONST_POOL_BELOW(0x55C4)  /* f32 1/3: scroll offset change per frame */
#define OPTMENU_SCROLL_Y CONST_POOL_BELOW(0x5B88)  /* f32 470.0: scroll value passed to SetScrollTop */
#define ADFADE_RISE CONST_POOL_BELOW(0x5168)       /* f32 60.0: state 0 increment */
#define ADFADE_RISE_CAP CONST_POOL_BELOW(0x5178)   /* f32 640.0: state 0 cap */
#define ADFADE_ONE CONST_POOL_BELOW(0x5164)        /* f32 1.0: end of the fade-in (state 1) */
#define ADFADE_ALPHA_MAX CONST_POOL_BELOW(0x5160)  /* f32 255.0: progress to alpha byte */
#define ADFADE_ZERO CONST_POOL_BELOW(0x5180)       /* f32 0.0: end of the fade-out (state 2) */
#define FLYCOM_SCROLL_STEP CONST_POOL_BELOW(0x2BE0) /* f32 1.0: scroll added per frame */
/* Data tables (f64 constants, 0x4330... int-to-double bias, strings). */
#define RAD_TO_ANGLE G_RAD_TO_ANGLE                   /* f64 10430.38 = 65536 / 2pi: radians to angle units */
#define RAD_TO_ANGLE_B G_RAD_TO_ANGLE_B                 /* f64 10430.38: the same constant (second copy) */
#define BIAS_SWING G_BIAS_SWING                     /* f64 0x4330000080000000: signed int to double bias */
#define BIAS_MENU G_AUTOMK_I2D_MAGIC                      /* f64 0x4330000080000000: signed int to double bias */
#define BIAS_FLYCOM G_BIAS_FLYCOM                    /* f64 0x4330000000000000: unsigned int to double bias */
#define TITLE_EP12 G_TITLE_EP12                     /* "PSO EPISODE I & II" */
#define TITLE_EP3 G_TITLE_EP3                      /* "PSO EPISODE III" */
#define FMT_S CONST_POOL_BELOW(0x6828)             /* "%s" */
#define FMT_S_SPACE CONST_POOL_BELOW(0x6824)       /* "%s " */
#define HITOBJ_RESULTS G_COLL_CANDIDATES                 /* 0x100-entry array of the objects found, null terminated */
#define SEG_TEST_VEC G_SEG_TEST_VEC                   /* scratch: +0 unused, +4 random angle (dragonfly) */

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
/* single-precision fused multiply-add (fmadds) on plain values */
static double q73_g1_fmadds(CPUState* c, double a, double b, double add) {
    double value = 0;
    ppc_fma(c, a, b, add, true, false, false, &value);
    return value;
}

/* fctiwz of `value`, stored as the 8 bytes of "stfd" at `at`; returns the low word (lwz at + 4) */
static u32 q73_g1_ctiwz_store(CPUState* c, double value, u32 at) {
    u64 bits = 0;
    ppc_fctiw(c, value, true, &bits);
    g_w32(c, at, (u32)(bits >> 32));
    g_w32(c, at + 4, (u32)bits);
    return (u32)bits;
}

/* helper from draft 3 */
/** 80030B5C: one axis of PSO3_Vec3_MoveToward. pos/tgt are guest addresses of the float, f1 = step, t = scratch FPR
 *  (f3 for the first two axes, f1 for the last, as in the original). */
static void q73_g3_axis(CPUState* c, u32 pos, u32 tgt, unsigned t) {
    double f0 = g_f32(c, pos), f2 = g_f32(c, tgt), f1 = c->fpr[1];
    set_fpr(c, 0, f0);
    set_fpr(c, 2, f2);
    if (f0 < f2) {                                   /* fcmpo f0,f2 ; bge not taken */
        set_fpr(c, t, (float)(f0 + f1));
        const double lo = g_f32(c, MOVETO_MIN);
        set_fpr(c, 0, lo);
        const double nv = c->fpr[t];
        if (nv < lo) { /* keep f0 = lo */ }
        else if (nv < f2) set_fpr(c, 0, nv);
        else set_fpr(c, 0, f2);
        write_f32(c, pos, c->fpr[0]);
    } else {
        f0 = (float)(f0 - f1);
        set_fpr(c, 0, f0);
        if (f0 < f2) {
            /* store f2 */
        } else {
            const double hi = g_f32(c, MOVETO_MAX);
            set_fpr(c, 2, hi);
            if (f0 < hi) set_fpr(c, 2, f0);
        }
        write_f32(c, pos, c->fpr[2]);
    }
}

/* helper from draft 3 */
static void q73_g3_release(CPUState* ctx, s32 off, u32 fn) {
    const u32 obj = g_u32(ctx, SMALL_DATA(off));
    ctx->gpr[3] = obj;
    if (obj) {
        guest_call(ctx, fn, obj);
        g_w32(ctx, SMALL_DATA(off), 0);
    }
}

/* helper from draft 3 */
static void q73_g3_se(CPUState* ctx, u32 id) {
    guest_call(ctx, PSO3_SE_Play_80130608, id, 0, 0, 0);
}

/* helper from draft 5 */
/** helper: fctiwz f0, v ; stfd f0, at(sp). Writes both words, leaves f0 = converted bits, returns the low word. */
static u32 q73_g5_fctiwz_store(CPUState* c, u32 at, double v) {
    u64 conv = 0;
    c->fpr[0] = v;
    if (ppc_fctiw(c, v, true, &conv)) { union { u64 u; double d; } x = { conv }; c->fpr[0] = x.d; }
    union { double d; u64 u; } b = { c->fpr[0] };
    g_w32(c, at, (u32)(b.u >> 32)); g_w32(c, at + 4, (u32)b.u);
    return (u32)b.u;
}

/** helper: stmw first..r31 at `at`. */
static void q73_g5_stmw(CPUState* c, u32 at, unsigned first) {
    for (unsigned r = first; r <= 31; r++) g_w32(c, at + 4 * (r - first), c->gpr[r]);
}

/* helper from draft 5 */
static void q73_g5_spring_axis(CPUState* c, u32 rate, double diff, int first_ladder) {
    const float step = g_f32(c, SPRING_STEP);
    const float k0 = g_f32(c, SPRING_MAX_A);
    const float k1 = g_f32(c, SPRING_MAX_B);
    const float k2 = g_f32(c, SPRING_MIN_A);
    const float k3 = g_f32(c, SPRING_MIN_B);
    (void)first_ladder;
    double v;
    if (diff > k0) {
        v = (float)(g_f32(c, rate) + step);
        write_f32(c, rate, v);
        if (v > k0) write_f32(c, rate, k0);
    } else if (diff > k1) {
        v = (float)(g_f32(c, rate) - step);
        write_f32(c, rate, v);
        if (v < k1) write_f32(c, rate, k1);
    } else if (diff < k2) {
        v = (float)(g_f32(c, rate) - step);
        write_f32(c, rate, v);
        if (v < k2) write_f32(c, rate, k2);
    } else if (diff < k3) {
        v = (float)(g_f32(c, rate) + step);
        write_f32(c, rate, v);
        if (v > k3) write_f32(c, rate, k3);
    } else {
        write_f32(c, rate, g_f32(c, SPRING_REST));
    }
}

/** 8001A44C PSO3_Aram_WriteSync_Thunk (16 instructions). Forwards to Aram_WriteSync (r7 == 0) or Aram_LoadAndFrame, passing the object's field 8. */
void port_Aram_WriteSync_Thunk(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)arg3; (void)sp;
    /* arg7 == 0: write-sync with the object at arg5+8; otherwise load-and-frame with the object at arg4+8 */
    if (arg7 == 0) {
        const u32 obj = g_u32(ctx, arg5 + 8);
        guest_call(ctx, PSO3_Aram_WriteSync, 0, arg4, obj, arg6, arg7);
    } else {
        const u32 obj = g_u32(ctx, arg4 + 8);
        guest_call(ctx, PSO3_Aram_LoadAndFrame, 0, obj, arg5, arg6, arg7);
    }
    port_frame_leave(ctx, 0x10);
}

/* A collidable object of the global list: position, sphere radius and flag word. */
enum {
    HITOBJ_POS = 0x04,     /* vec3 position */
    HITOBJ_RADIUS = 0x10,  /* f32 sphere radius */
    HITOBJ_FLAGS = 0x14,   /* u32 flags; bit 0x8000 = takes part in the segment test */
};
enum { STK_SEG_DELTA = 0x08 /* vec3 b - a (x at +0, z at +8) */ };

/** 800280B4 PSO3_Vec3_DistanceToGlobal58B8Sq (94 instructions). Collect objects of the global list whose flagged sphere
 *  is hit by the segment a->b into the 0x100-entry array HITOBJ_RESULTS (null terminated), return the first entry.
 *  The candidates are first culled by the squared distance of a to the object, then tested exactly. */
void port_Vec3_DistanceToGlobal58B8Sq(CPUState* ctx) {
    const u32 seg_a = ctx->gpr[3], seg_b = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f29 = ctx->fpr[29], saved_f30 = ctx->fpr[30], saved_f31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x60);
    port_save_fpr(ctx, sp + 0x50, 31);
    port_save_fpr(ctx, sp + 0x40, 30);
    port_save_fpr(ctx, sp + 0x30, 29);
    q73_g5_stmw(ctx, sp + 0x18, 26);
    ctx->gpr[26] = seg_a; ctx->gpr[27] = seg_b; ctx->gpr[31] = 0;
    u32 count = 0;
    /* the object list of the current area */
    guest_call(ctx, PSO3_GetGlobal58B8);
    u32 list = guest_call(ctx, PSO3_Object_GetAt1c);
    u32 results = HITOBJ_RESULTS; /* lis -0x7fb7; addi 0x6b58 : 0x80490000 + 0x6B58 */
    ctx->gpr[29] = list; ctx->gpr[28] = results;
    /* squared XZ length of the segment (1e-5 if zero) and its inverse, then its length */
    guest_call(ctx, PSO3_Vec3_Sub_8009FA50, seg_a, seg_b, sp + STK_SEG_DELTA);
    double f0 = g_f32(ctx, sp + STK_SEG_DELTA);
    double f1 = g_f32(ctx, sp + STK_SEG_DELTA + 8);
    double f2 = (float)(f0 * f0);
    f0 = g_f32(ctx, SEG_ZERO);
    f1 = (float)(f1 * f1);
    double f30 = (float)(f2 + f1);
    if (f0 == f30) f30 = g_f32(ctx, SEG_EPSILON);
    f0 = g_f32(ctx, SEG_ONE);
    set_fpr(ctx, 1, f30);
    const double f29 = (float)(f0 / f30);
    set_fpr(ctx, 30, f30); set_fpr(ctx, 29, f29);
    guest_call(ctx, PSO3_sqrtf_80015100);
    const double f31 = ctx->fpr[1];
    ctx->fpr[31] = ctx->ps1[31] = f31; /* fmr f31, f1 */
    /* walk the list: keep flagged objects whose sphere (plus the segment half length) reaches the segment */
    for (;;) {
        u32 obj = g_u32(ctx, list);
        list += 4;
        ctx->gpr[30] = obj; ctx->gpr[29] = list;
        if (obj == 0) break;
        if ((g_u32(ctx, obj + HITOBJ_FLAGS) & 0x8000u) == 0) continue;
        guest_call(ctx, PSO3_Vec3_Sub_8009FA50, seg_a, obj + HITOBJ_POS, G_COLL_SCRATCH); /* lis -0x7fb6; addi 0x680 : 0x804A0000 + 0x0680 */
        guest_call(ctx, PSO3_Nj_Vec3_LengthSq_80387384, G_COLL_SCRATCH);              /* lis -0x7fb6; addi 0x680 */
        const double length_sq = ctx->fpr[1];
        f0 = g_f32(ctx, obj + HITOBJ_RADIUS);
        f2 = (float)(f31 + f0);
        f2 = (float)(f2 * f2);
        if (!(length_sq <= f2)) continue; /* fcmpo; cror eq,lt,eq; bne */
        set_fpr(ctx, 1, f0); set_fpr(ctx, 2, f30); set_fpr(ctx, 3, f29);
        if (guest_call(ctx, PSO3_Geometry_SegmentDistanceTest, obj + HITOBJ_POS, seg_a, seg_b, sp + STK_SEG_DELTA) == 0) continue;
        count++;
        ctx->gpr[31] = count;
        if ((s32)count >= 0x100) break;
        g_w32(ctx, results, obj);
        results += 4;
        ctx->gpr[28] = results;
    }
    /* terminate the result array, return its first entry */
    g_w32(ctx, results, 0);
    ctx->gpr[3] = HITOBJ_RESULTS; /* lis -0x7fb7; addi 0x6b58 */
    guest_call(ctx, PSO3_Stub_Nop_FQ, HITOBJ_RESULTS);
    ctx->gpr[3] = g_u32(ctx, HITOBJ_RESULTS); /* lis -0x7fb7; addi 0x6b58 ; lwz 0(r3) */
    /* restore the callee-saved registers */
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->ps1[31] = g_f32(ctx, sp + 0x5C); ctx->fpr[31] = saved_f31;
    ctx->ps1[30] = g_f32(ctx, sp + 0x4C); ctx->fpr[30] = saved_f30;
    ctx->ps1[29] = g_f32(ctx, sp + 0x3C); ctx->fpr[29] = saved_f29;
    port_frame_leave(ctx, 0x60);
}

/* Group record of a list entry (u32 at +0 of the entry points to it) and its elements. */
enum {
    COLLGRP_TAG = 0x04,    /* u32 copied behind each output record */
    COLLGRP_COUNT = 0x08,  /* s32 element count */
    COLLGRP_ELEMS = 0x0C,  /* element array */
    COLLEL_X = 0x14,       /* f32 centre x (z at +0x1C) */
    COLLEL_Z = 0x1C,
    COLLEL_RADIUS = 0x20,  /* f32 sphere radius */
    COLLEL_SIZE = 0x24,    /* bytes per element */
    OUTREC_TAG = 0x24,     /* u32 tag behind the copied element */
    OUTREC_SIZE = 0x28,    /* bytes per output record */
};

/** 8002822C PSO3_ReadGlobal58B8Derived (99 instructions). Collects the entries of the global list whose flags match the mask and
 * that lie inside radius (squared XZ distance to self), then copies the matching records of each into the output array;
 * returns the number of matches (0 if there is no list). */
void port_ReadGlobal58B8Derived(CPUState* ctx) {
    const u32 self = ctx->gpr[3], mask = ctx->gpr[4];
    const double radius = ctx->fpr[1];
    u32 saved_gpr[8];
    for (unsigned i = 0; i < 8; i++) saved_gpr[i] = ctx->gpr[24 + i];
    const double saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    port_save_fpr(ctx, sp + 0x30, 31);
    for (unsigned i = 0; i < 8; i++) g_w32(ctx, sp + 0x10 + 4 * i, saved_gpr[i]);
    ctx->fpr[31] = radius;
    ctx->gpr[31] = self;
    ctx->gpr[24] = mask;
    u32 list = guest_call(ctx, PSO3_GetGlobal58B8, self, mask);
    list = guest_call(ctx, PSO3_Object_GetAt1c, list, mask);
    u32 result = 0;
    if (list) {
        /* pass 1: flagged entries whose sphere reaches the radius around self (XZ), up to 0xFF */
        const u32 buf = HITOBJ_RESULTS;
        u32 w = buf, p = list;
        s32 n = 0;
        for (;;) {
            const u32 e = g_u32(ctx, p);
            p += 4;
            if (!e) break;
            if ((g_u32(ctx, e + HITOBJ_FLAGS) & mask) == 0) continue;
            double f2 = g_f32(ctx, e + HITOBJ_POS + 8), f1 = g_f32(ctx, self + 8), f0 = g_f32(ctx, e + HITOBJ_RADIUS);
            const double f4 = (float)(f2 - f1);
            f2 = g_f32(ctx, e + HITOBJ_POS);
            f1 = g_f32(ctx, self);
            double f3 = (float)(radius + f0);
            f1 = (float)(f2 - f1);
            f0 = (float)(f4 * f4);
            f3 = (float)(f3 * f3);
            f0 = q73_g1_fmadds(ctx, f1, f1, f0);
            set_fpr(ctx, 1, f1);
            if (!(f0 <= f3)) continue;
            n++;
            if (n >= 0x100) break;
            g_w32(ctx, w, e);
            w += 4;
        }
        g_w32(ctx, w, 0);
        /* pass 2: copy every element of those entries that is in range into the output array */
        u32 dst = g_u32(ctx, G_COLL_RAY_TRI_LIST);
        s32 total = 0;
        u32 q = buf;
        for (;;) {
            const u32 ent = g_u32(ctx, q);
            q += 4;
            if (!ent) break;
            const u32 grp = g_u32(ctx, ent);
            const s32 count = g_s32(ctx, grp + COLLGRP_COUNT);
            u32 el = g_u32(ctx, grp + COLLGRP_ELEMS);
            for (s32 i = 0; i < count; i++, el += COLLEL_SIZE) {
                double f2 = g_f32(ctx, el + COLLEL_Z), f1 = g_f32(ctx, self + 8), f0 = g_f32(ctx, el + COLLEL_RADIUS);
                const double f3 = (float)(f2 - f1);
                f2 = g_f32(ctx, el + COLLEL_X);
                f1 = g_f32(ctx, self);
                double f4 = (float)(radius + f0);
                f1 = (float)(f2 - f1);
                f0 = (float)(f3 * f3);
                f4 = (float)(f4 * f4);
                f0 = q73_g1_fmadds(ctx, f1, f1, f0);
                set_fpr(ctx, 1, f1);
                if (!(f0 <= f4)) continue;
                total++;
                if (total >= 0x200) break;
                ctx->gpr[24] = dst; ctx->gpr[25] = grp; ctx->gpr[26] = el; ctx->gpr[27] = (u32)total;
                ctx->gpr[28] = (u32)count; ctx->gpr[29] = (u32)i; ctx->gpr[30] = q; ctx->gpr[31] = self;
                guest_call(ctx, PSO3_Struct24_CopyMixed2, dst, el);
                g_w32(ctx, dst + OUTREC_TAG, g_u32(ctx, grp + COLLGRP_TAG));
                dst += OUTREC_SIZE;
            }
        }
        g_w32(ctx, dst + OUTREC_TAG, 0);
        result = (u32)total;
    }
    ctx->gpr[3] = result;
    for (unsigned i = 0; i < 8; i++) ctx->gpr[24 + i] = saved_gpr[i];
    ctx->fpr[31] = saved_f31;
    ctx->ps1[31] = saved_ps31;
    port_frame_leave(ctx, 0x40);
}

/* Vec3 fields (named in readability round 3). */
enum {
    VEC3_W = 0xC,   /* f32 fourth (w) component after x,y,z */
};

/** 80030B5C PSO3_Vec3_MoveToward (76 instructions). Moves y,z,w floats (+4,+8,+0xC) of r3 toward r4 by step f1, clamped. */
void port_Vec3_MoveToward(CPUState* ctx) {
    const u32 pos = ctx->gpr[3], tgt = ctx->gpr[4];
    /* axes 1..3 (y, z, w), each clamped separately */
    q73_g3_axis(ctx, pos + 4, tgt + 4, 3);
    q73_g3_axis(ctx, pos + 8, tgt + 8, 3);
    q73_g3_axis(ctx, pos + VEC3_W, tgt + VEC3_W, 1);
}

/** 80095AAC: release one global UI object pointer (small data offset off) with the given delete function. */

/** 80092FFC PSO3_ByteSwap32InPlace_ThunkL (14 instructions). Byte-swaps the words at self+4 and self+8 through two helpers. */
void port_ByteSwap32InPlace_ThunkL(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + 0xC, saved_r31);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap32InPlace, self + 4);
    guest_call(ctx, PSO3_ByteSwap32InPlace_ThunkM, self + 8);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80095AAC PSO3_Battle_TeardownAllObjects (103 instructions). Marks 16 global UI objects for delete and clears the pointers. */
void port_Battle_TeardownAllObjects(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    q73_g3_release(ctx, -0x592C, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5930, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5960, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x595C, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5958, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5950, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x594C, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5948, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5944, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5940, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x593C, PSO3_UIObject_DeleteWrap);   /* DeleteWrap */
    q73_g3_release(ctx, -0x5938, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5934, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5924, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5928, PSO3_UIObject_MarkForDelete_80017B74);
    q73_g3_release(ctx, -0x5954, PSO3_UIObject_MarkForDelete_80017B74);
    port_frame_leave(ctx, 0x10);
}

/** 8009CB48 PSO3_GetByte0_8009a5ccViaThunk3 (11 instructions). Calls the byte-getter thunk with the fields at +0xC and +0x14 of the object. */
void port_GetByte0_8009a5ccViaThunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_GetByte0_8009a5cc_Thunk3, self + 0xC, self + 0x14);
    port_frame_leave(ctx, 0x10);
}

/** 8009D8B4 PSO3_Bits32_CtorViaThunk3 (14 instructions). Run the object base init, construct the Bits32 member at +8, return self. */
void port_Bits32_CtorViaThunk3(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Object_ProcessF);
    guest_call(ctx, PSO3_Bits32_Ctor, self + 8);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8009E440 PSO3_SysInit_ChrCrBufferBCond_Term (8 instructions). Tail forwarder to the ChrCrBufferB terminator. */
void port_SysInit_ChrCrBufferBCond_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_SysInit_ChrCrBufferB_Term);
    port_frame_leave(ctx, 0x10);
}

/* TODragonfly object fields. */
enum {
    DFLY_POS = 0x38,       /* vec3 current position */
    DFLY_HOME = 0x50,      /* vec3 anchor position the destination is offset from */
    DFLY_YAW = 0x60,       /* s32 heading (angle units) */
    DFLY_SPEED = 0x70,     /* f32 speed */
    DFLY_RANGE = 0xD0,     /* f32 maximum distance of a destination */
    DFLY_DEST = 0xD4,      /* vec3 current destination */
    DFLY_VELOCITY = 0xE0,  /* vec3 velocity */
};
enum {
    STK_CVT = 0x08,        /* f64 scratch of the rand() to double conversion (hi word +0, lo word +4) */
    STK_CVT2 = 0x10,       /* second conversion scratch */
    STK_CTIWZ = 0x18,      /* fctiwz output */
};

/* TODragonfly fields (named in readability round 3). */
enum {
    DFLY_STATE = 0xAC,   /* s32 AI state number */
    DFLY_PERCH_TIMER = 0xCC,   /* u32 calls spent perching, cleared here */
};

/** 800B3BD0 PSO3_TODragonfly_PickNewDestination (114 instructions). Random offset vector rotated about Y, added to the
 *  position at +0x50, stored at +0xD4; returns 1 and sets heading/velocity when the direction normalises, else 0. */
void port_TODragonfly_PickNewDestination(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const double range_hint = ctx->fpr[1];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    q73_g5_stmw(ctx, sp + 0x20, 28);
    const u32 vec = G_COLL_SCRATCH; /* lis -0x7fb6; addi 0x680 : 0x804A0000 + 0x0680 */
    ctx->gpr[30] = vec; ctx->gpr[29] = self;
    /* offset vector (0, range_hint, random depth) in the shared scratch vector */
    write_f32(ctx, vec, g_f32(ctx, DFLY_ZERO));
    write_f32(ctx, vec + 4, range_hint);
    u32 r = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + STK_CVT + 4, r ^ 0x80000000u);
    g_w32(ctx, sp + STK_CVT, 0x43300000u);
    ctx->gpr[31] = vec;
    double f2 = read_f64(ctx, G_BIAS); /* lis -0x7fc1; lfd -0x4180 : 0x803F0000 - 0x4180 */
    double f1 = g_f32(ctx, DFLY_RAND_SCALE);
    double f0 = read_f64(ctx, sp + STK_CVT);
    f2 = (float)(f0 - f2);
    f0 = g_f32(ctx, self + DFLY_RANGE);
    f1 = (float)(f1 * f2);
    f0 = (float)(f0 * f1);
    write_f32(ctx, vec + 8, f0);
    /* random heading in degrees (-180..180), converted to angle units, then rotate the offset about Y */
    r = guest_call(ctx, SDK_rand);
    g_w32(ctx, sp + STK_CVT2 + 4, r ^ 0x80000000u);
    g_w32(ctx, sp + STK_CVT2, 0x43300000u);
    const u32 angle = SEG_TEST_VEC; /* lis -0x7fb6; addi 0x740 : 0x804A0000 + 0x0740 */
    ctx->gpr[28] = angle;
    f1 = read_f64(ctx, G_BIAS); /* lis -0x7fc1; addi -0x4180 */
    f0 = read_f64(ctx, sp + STK_CVT2);
    f2 = g_f32(ctx, DFLY_RAND_SCALE);
    double f3 = (float)(f0 - f1);
    f1 = g_f32(ctx, DFLY_FULL_TURN);
    f0 = g_f32(ctx, DFLY_DEG_TO_ANGLE);
    f2 = (float)(f2 * f3);
    f1 = (float)(f1 * f2);
    f0 = (float)(f0 * f1);
    g_w32(ctx, angle + 4, q73_g5_fctiwz_store(ctx, sp + STK_CTIWZ, f0)); /* lwz 0x1c(sp) -> 4(r28) */
    guest_call(ctx, PSO3_Nj_PushMatrixFrom_80387E78, G_NJ_ENVMAP_MATRIX); /* lis -0x7fac; addi -0x2cc0 : 0x80540000 - 0x2CC0 */
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, angle + 4));
    guest_call(ctx, PSO3_Nj_CalcVector_80387438, 0, vec, vec);
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    /* destination = home + rotated offset; then look from the current position toward it */
    guest_call(ctx, PSO3_Nj_Vec3_Add_80386F6C, vec, self + DFLY_HOME);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + DFLY_DEST, vec);
    guest_call(ctx, PSO3_Nj_Vec3_Sub_803879F4, vec, self + DFLY_POS);
    u32 result;
    /* success: set heading from atan2 and velocity = direction * speed */
    if (guest_call(ctx, PSO3_Nj_Vec3_LengthAndNormalize, vec) == 1) {
        g_w32(ctx, self + DFLY_STATE, 1);
        g_w32(ctx, self + DFLY_PERCH_TIMER, 0);
        set_fpr(ctx, 1, g_f32(ctx, vec));
        set_fpr(ctx, 2, g_f32(ctx, vec + 8));
        guest_call(ctx, PSO3_atan2f_8001594C);
        f0 = read_f64(ctx, RAD_TO_ANGLE); /* lis -0x7fc1; addi -0x4178 : 0x803F0000 - 0x4178 */
        f0 = f0 * ctx->fpr[1];
        g_w32(ctx, self + DFLY_YAW, q73_g5_fctiwz_store(ctx, sp + STK_CTIWZ, f0));
        f1 = g_f32(ctx, vec);
        f0 = g_f32(ctx, self + DFLY_SPEED);
        f0 = (float)(f1 * f0);
        write_f32(ctx, self + DFLY_VELOCITY, f0);
        f1 = g_f32(ctx, vec + 4);
        f0 = g_f32(ctx, self + DFLY_SPEED);
        f0 = (float)(f1 * f0);
        write_f32(ctx, self + DFLY_VELOCITY + 4, f0);
        f1 = g_f32(ctx, vec + 8);
        f0 = g_f32(ctx, self + DFLY_SPEED);
        f0 = (float)(f1 * f0);
        write_f32(ctx, self + DFLY_VELOCITY + 8, f0);
        set_fpr(ctx, 1, f1);
        result = 1;
    } else {
        result = 0;
    }
    ctx->gpr[3] = result;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/* TODragonflyMachine01 swing state fields and constants. */
enum {
    SWING_STATE = 0x100,   /* s16: 0 pick, 1 up, 2 down, 3 up (wide), 4 down (wide), 5 reset */
    SWING_COUNT = 0x102,   /* s16 sweeps done in the current series */
    SWING_ANGLE = 0x104,   /* s32 swing angle */
    SWING_STEP = 0x97B,    /* angle change per frame */
    STK_SWING_CVT = 0x08,  /* f64 scratch of the rand() to double conversion */
};

/** 800B43BC PSO3_TODragonflyMachine01_UpdateSwingState (152 instructions). Swing state machine of the dragonfly machine (state s16 +0x100, count +0x102, angle +0x104). */
void port_TODragonflyMachine01_UpdateSwingState(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    const s32 state = g_s16(ctx, self + SWING_STATE);
    ctx->gpr[3] = self;                     /* leftover r3 = self unless a path overwrites it */
    switch (state) {
    case 0: {   /* idle: roll a random number in 0..0.5 and pick the next swing state from it */
        const u32 r = guest_call(ctx, SDK_rand);
        const u32 hi = r ^ 0x80000000u;                /* xoris r3,r3,0x8000 */
        ctx->gpr[3] = hi;
        g_w32(ctx, sp + STK_SWING_CVT + 4, hi);
        g_w32(ctx, sp + STK_SWING_CVT, 0x43300000u);
        const double f3 = read_f64(ctx, BIAS_SWING);      /* lis -0x7fc1; lfd -0x4158: 0x803F0000 - 0x4158 = 0x803EBEA8 */
        set_fpr(ctx, 3, f3);
        set_fpr(ctx, 1, g_f32(ctx, SWING_RAND_SCALE));
        const double f2raw = read_f64(ctx, sp + STK_SWING_CVT);
        set_fpr(ctx, 0, g_f32(ctx, SWING_P1));
        const float f2 = (float)(f2raw - f3);          /* fsubs */
        set_fpr(ctx, 2, f2);
        const float f1 = (float)((float)ctx->fpr[1] * f2);   /* fmuls */
        set_fpr(ctx, 1, f1);
        if (f1 <= (float)ctx->fpr[0]) { g_w16(ctx, self + SWING_STATE, 1); break; }
        set_fpr(ctx, 0, g_f32(ctx, SWING_P2));
        if (f1 <= (float)ctx->fpr[0]) { g_w16(ctx, self + SWING_STATE, 2); break; }
        set_fpr(ctx, 0, g_f32(ctx, SWING_P3));
        if (f1 <= (float)ctx->fpr[0]) { g_w16(ctx, self + SWING_STATE, 3); break; }
        set_fpr(ctx, 0, g_f32(ctx, SWING_P4));
        if (f1 <= (float)ctx->fpr[0]) { g_w16(ctx, self + SWING_STATE, 4); break; }
        g_w16(ctx, self + SWING_STATE, 5);
        break;
    }
    case 1: {   /* swing up (narrow): turn until the limit, count the sweep */
        const u32 old = g_u32(ctx, self + SWING_ANGLE);
        ctx->gpr[3] = old;
        g_w32(ctx, self + SWING_ANGLE, old + SWING_STEP);
        if ((s32)g_u32(ctx, self + SWING_ANGLE) < 0x238E) break;
        g_w32(ctx, self + SWING_ANGLE, 0x238E);
        const u32 n = (u32)((s32)g_s16(ctx, self + SWING_COUNT) + 1);
        ctx->gpr[3] = n;
        g_w16(ctx, self + SWING_COUNT, n);
        if ((s32)(s16)n < 4) g_w16(ctx, self + SWING_STATE, 2);
        else g_w16(ctx, self + SWING_STATE, 5);
        break;
    }
    case 2: {   /* swing down (narrow) */
        const u32 old = g_u32(ctx, self + SWING_ANGLE);
        ctx->gpr[3] = old;
        g_w32(ctx, self + SWING_ANGLE, old - SWING_STEP);
        if ((s32)g_u32(ctx, self + SWING_ANGLE) > -0x238E) break;
        g_w32(ctx, self + SWING_ANGLE, (u32)-0x238E);
        const u32 n = (u32)((s32)g_s16(ctx, self + SWING_COUNT) + 1);
        ctx->gpr[3] = n;
        g_w16(ctx, self + SWING_COUNT, n);
        if ((s32)(s16)n < 4) g_w16(ctx, self + SWING_STATE, 1);
        else g_w16(ctx, self + SWING_STATE, 5);
        break;
    }
    case 3: {   /* swing up (wide) */
        const u32 old = g_u32(ctx, self + SWING_ANGLE);
        const u32 lim = 0x0000FFFFu;                   /* lis 1; addi -1 */
        ctx->gpr[3] = lim;
        g_w32(ctx, self + SWING_ANGLE, old + SWING_STEP);
        if ((s32)lim > (s32)g_u32(ctx, self + SWING_ANGLE)) break;
        g_w32(ctx, self + SWING_ANGLE, lim);
        const u32 n = (u32)((s32)g_s16(ctx, self + SWING_COUNT) + 1);
        ctx->gpr[3] = n;
        g_w16(ctx, self + SWING_COUNT, n);
        if ((s32)(s16)n < 1) g_w16(ctx, self + SWING_STATE, 4);
        else g_w16(ctx, self + SWING_STATE, 5);
        break;
    }
    case 4: {   /* swing down (wide) */
        const u32 old = g_u32(ctx, self + SWING_ANGLE);
        const u32 lim = 0xFFFF0001u;                   /* lis -1; addi 1 = -0xFFFF */
        const u32 nv = old - SWING_STEP;
        g_w32(ctx, self + SWING_ANGLE, nv);
        ctx->gpr[3] = g_u32(ctx, self + SWING_ANGLE);
        if ((s32)ctx->gpr[3] > (s32)lim) break;
        g_w32(ctx, self + SWING_ANGLE, lim);
        const u32 n = (u32)((s32)g_s16(ctx, self + SWING_COUNT) + 1);
        ctx->gpr[3] = n;
        g_w16(ctx, self + SWING_COUNT, n);
        if ((s32)(s16)n < 1) g_w16(ctx, self + SWING_STATE, 3);
        else g_w16(ctx, self + SWING_STATE, 5);
        break;
    }
    case 5:     /* finished: reset state, angle and sweep count */
        g_w16(ctx, self + SWING_STATE, 0);
        g_w32(ctx, self + SWING_ANGLE, 0);
        g_w16(ctx, self + SWING_COUNT, 0);
        break;
    default:
        break;
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 800DB61C PSO3_Bits32_CtorViaThunk2 (14 instructions). Runs Bits32_Ctor_Thunk2 then Object_Set4Minus1 on self, returns self. */
void port_Bits32_CtorViaThunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Bits32_Ctor_Thunk2, self);
    guest_call(ctx, PSO3_Object_Set4Minus1, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800DB660 PSO3_Bits32_Ctor_Thunk2 (14 instructions). Constructs the bit set, clears it, returns self. */
void port_Bits32_Ctor_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, sp + 0xC, saved_r31);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Bits32_Ctor, self);
    guest_call(ctx, PSO3_Bits32_Clear_Thunk3, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800EF250 PSO3_GetExpToNextLevel (9 instructions). Returns word at +8 of the level entry for r3. */
void port_GetExpToNextLevel(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 entry = guest_call(ctx, PSO3_GetLevelEntry, self);
    ctx->gpr[3] = g_u32(ctx, entry + 8);
    port_frame_leave(ctx, 0x10);
}

/* TPlyPKEditor fields (named in readability round 3). */
enum {
    PALETTE_PAIR_SECOND = 0x24,   /* second action palette of a pair */
};

/** 800F0498 PSO3_TPlyPKEditor_ActionPalette_ByteSwap_Thunk (13 instructions). Byte-swaps the action palette at +0 and +0x24. */
void port_TPlyPKEditor_ActionPalette_ByteSwap_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TPlyPKEditor_ActionPalette_ByteSwap, self);
    guest_call(ctx, PSO3_TPlyPKEditor_ActionPalette_ByteSwap, self + PALETTE_PAIR_SECOND);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 800F059C PSO3_SlotData_Init_Thunk2 (12 instructions). Runs SlotData_Init_Thunk and returns self. */
void port_SlotData_Init_Thunk2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SlotData_Init_Thunk, self);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Memory card save file image (what is written to the card) and the save-data descriptor it is built from. */
enum {
    MCFILE_TITLE = 0x00,       /* char[0x20] game title */
    MCFILE_COMMENT = 0x20,     /* char[0x20] file comment (character name) */
    MCFILE_DATA_A = 0x40,      /* 0x1800 bytes copied from the descriptor */
    MCFILE_DATA_B = 0x1840,    /* 0x800 bytes copied from the descriptor */
    MCFILE_SIZE_WORD = 0x2040, /* u32 payload size */
    MCFILE_CRC = 0x2044,       /* u32 CRC32 of the header (computed with this word 0) */
    MCFILE_HEADER_SIZE = 0x2048, /* header size; the payload follows it */
    MCSRC_NAME = 0x12,         /* char[] character name */
    MCSRC_DATA_A = 0x44,       /* u32 -> 0x1800 bytes */
    MCSRC_DATA_B = 0x48,       /* u32 -> 0x800 bytes */
    MCSRC_NAME_FLAG = 0x54,    /* u16: non-zero selects the "%s" format, zero "%s " */
    MCSRC_PAYLOAD = 0x58,      /* u32 -> payload */
    MCSRC_PAYLOAD_SIZE = 0x5C, /* u32 payload size */
    STK_MC_TIME = 0x08,        /* calendar time result */
    STK_MC_TEXT = 0x14,        /* char[0x80] comment text */
};

/** 800FA048 PSO3_MemCard_BuildFile (93 instructions). Builds the 0x2048-byte memory card file header + data blocks into dest; returns blocks needed (size>>13 rounded toward zero, +3). */
void port_MemCard_BuildFile(CPUState* ctx) {
    const u32 dest = ctx->gpr[3], src = ctx->gpr[4], flag = ctx->gpr[5];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0xB0);
    /* header buffer: title (episode I&II or III), comment (character name), two data blocks, size, CRC */
    ctx->gpr[28] = dest; ctx->gpr[29] = src; ctx->gpr[31] = flag;
    guest_call(ctx, SDK_memset, sp + STK_MC_TEXT, 0, 0x80);
    const u32 buf = guest_call(ctx, PSO3_SysAlloc_8002C654, MCFILE_HEADER_SIZE);
    ctx->gpr[30] = buf;
    guest_call(ctx, SDK_memset, buf, 0, 0x20);
    guest_call(ctx, SDK_memset, buf + MCFILE_COMMENT, 0, 0x20);
    if (flag != 0)
        guest_call(ctx, SDK_strncpy, buf, TITLE_EP12, 0x20);
    else
        guest_call(ctx, SDK_strncpy, buf, TITLE_EP3, 0x20);
    guest_call(ctx, PSO3_GetCalendarTime, sp + STK_MC_TIME);
    guest_call(ctx, SDK_memset, sp + STK_MC_TEXT, 0, 0x80);
    if (g_u16(ctx, src + MCSRC_NAME_FLAG) != 0)
        guest_call(ctx, SDK_sprintf, sp + STK_MC_TEXT, FMT_S, src + MCSRC_NAME);
    else
        guest_call(ctx, SDK_sprintf, sp + STK_MC_TEXT, FMT_S_SPACE, src + MCSRC_NAME);
    guest_call(ctx, SDK_strncpy, buf + MCFILE_COMMENT, sp + STK_MC_TEXT, 0x20);
    guest_call(ctx, SDK_memmove, buf + MCFILE_DATA_A, g_u32(ctx, src + MCSRC_DATA_A), 0x1800);
    guest_call(ctx, SDK_memmove, buf + MCFILE_DATA_B, g_u32(ctx, src + MCSRC_DATA_B), 0x800);
    g_w32(ctx, buf + MCFILE_SIZE_WORD, g_u32(ctx, src + MCSRC_PAYLOAD_SIZE));
    const u32 size = g_u32(ctx, src + MCSRC_PAYLOAD_SIZE);
    ctx->gpr[31] = size;
    g_w32(ctx, buf + MCFILE_CRC, 0);
    const u32 crc = guest_call(ctx, PSO3_CRC32, buf, MCFILE_HEADER_SIZE);
    g_w32(ctx, buf + MCFILE_CRC, crc);
    /* copy header and payload into the destination, free the buffer, return the blocks needed */
    guest_call(ctx, SDK_memmove, dest, buf, MCFILE_HEADER_SIZE);
    guest_call(ctx, SDK_memmove, dest + MCFILE_HEADER_SIZE, g_u32(ctx, src + MCSRC_PAYLOAD), g_u32(ctx, src + MCSRC_PAYLOAD_SIZE));
    guest_call(ctx, PSO3_SysFree_8002C634, buf);
    ctx->gpr[3] = (u32)((s32)size / 8192 + 3);                     /* srawi 13; addze; addi 3 */
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xB0);
}

/** 800FB11C PSO3_MemCard_OpenOrCreate (88 instructions). CARDOpen; on NOFILE (-4) CARDCreate; returns result (-3 -> -0xFF). */
void port_MemCard_OpenOrCreate(CPUState* ctx) {
    const u32 channel = ctx->gpr[3], name = ctx->gpr[4], size = ctx->gpr[6];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    g_w32(ctx, sp + 0x34, saved_r29);                /* stmw r29 */
    g_w32(ctx, sp + 0x38, saved_r30);
    g_w32(ctx, sp + 0x3C, saved_r31);
    ctx->gpr[29] = channel;
    ctx->gpr[30] = name;
    ctx->gpr[31] = size;
    /* keep a zero-padded copy of the file name; remember the size for the create */
    guest_call(ctx, SDK_memset, sp + 8, 0, 0x20);
    guest_call(ctx, SDK_strncpy, sp + 8, name, 0x20);
    g_w32(ctx, G_MEMCARD_WRITE_CALLBACK, size);
    const s32 res = (s32)guest_call(ctx, SDK_CARDOpen, channel, name,
        G_CARD_FILE_INFO /* lis -0x7fb6; addi 0x60fc */);        /* CARDOpen */
    if (res == -4) {   /* CARD_RESULT_NOFILE: create the file */
        const u32 sz = g_u32(ctx, G_MEMCARD_WRITE_CALLBACK);
        guest_call(ctx, SDK_CARDCreate, channel, sp + 8, sz,
            G_CARD_FILE_INFO /* lis -0x7fb6; addi 0x60fc */);    /* CARDCreate; every result is returned as is */
    } else if (res == -3) {   /* CARD_RESULT_BROKEN is reported as -0xFF */
        ctx->gpr[3] = (u32)-0xFF;
    } else {
        ctx->gpr[3] = (u32)res;
    }
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 8011069C PSO3_TDLGraph_ReportProgress_Thunk4 (8 instructions). Forwards to ReportProgress_Thunk3 with the same arguments. */
void port_TDLGraph_ReportProgress_Thunk4(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_TDLGraph_ReportProgress_Thunk3, arg3, arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 801106BC PSO3_TDLGraph_ReportProgress_Thunk3 (10 instructions). Calls TDLGraph_ReportProgress(1, 1). */
void port_TDLGraph_ReportProgress_Thunk3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TDLGraph_ReportProgress, 1, 1);
    port_frame_leave(ctx, 0x10);
}

/** 801181C4 PSO3_MemCard_FillSystemHeaderWithCRC (16 instructions). Zeroes the CRC word of the system header, stores the CRC32 of its
 * 0x12C bytes there, then fills the system file header. */
void port_MemCard_FillSystemHeaderWithCRC(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* the CRC is computed with its own word zeroed, then stored there */
    u32 header = g_u32(ctx, G_MC_CARD_OBJ);
    g_w32(ctx, header, 0);
    header = g_u32(ctx, G_MC_CARD_OBJ);
    const u32 crc = guest_call(ctx, PSO3_CRC32, header, 0x12C);
    header = g_u32(ctx, G_MC_CARD_OBJ);
    g_w32(ctx, header, crc);
    guest_call(ctx, PSO3_MemCard_FillSystemFileHeader, crc, header);
    port_frame_leave(ctx, 0x10);
}

/** 8012040C PSO3_ByteSwap16InPlace_Thunk7 (13 instructions). ByteSwap16InPlace(self) then ByteSwap16And32_Alt14(self + 4); returns the latter's r3. */
void port_ByteSwap16InPlace_Thunk7(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_ByteSwap16InPlace, self);
    guest_call(ctx, PSO3_ByteSwap16And32_Alt14, self + 4);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80121170 PSO3_SysInit_Table7e10_Term (8 instructions). Calls Heap_FreeTo_Thunk2. */
void port_SysInit_Table7e10_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Heap_FreeTo_Thunk2);
    port_frame_leave(ctx, 0x10);
}

/** 8018C7CC: play the menu cursor sound. */

/** 80125860 PSO3_TSetManager_Create (13 instructions). Allocates 0x20 bytes and, if that worked, constructs the TSetManager in it. */
void port_TSetManager_Create(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 mem = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    if (mem) {
        const u32 arg = g_u32(ctx, G_SD_TASK_PARENT_5068);
        guest_call(ctx, PSO3_TSetManager_Ctor, mem, arg);
    }
    port_frame_leave(ctx, 0x10);
}

/* Environment sound fields and stack slots. */
enum {
    ENVSND_FLAGS = 0x08,       /* u32: 2 no pan, 4 no volume, 8 no extra value */
    ENVSND_VOLUME = 0x44,      /* s32 result: volume */
    ENVSND_PAN = 0x54,         /* s32 result: pan */
    ENVSND_EXTRA = 0x60,       /* s32 result: extra value */
    ENVSND_SOURCE = 0x88,      /* u32 -> vec3 position of the sound */
    CAMERA_X = 0x178,          /* f32 camera position x (z at +0x180) */
    CAMERA_Z = 0x180,
    CAMERA_YAW = 0x194,        /* s32 camera heading */
    PLAYER_X = 0x38,           /* f32 player position x (z at +0x40) */
    PLAYER_Z = 0x40,
    STK_SOURCE_POS = 0x08,     /* vec3 source position (x +0, y +4, z +8) */
    STK_LISTENER_POS = 0x14,   /* vec3 listener position */
    STK_CTIWZ_A = 0x20,        /* fctiwz output */
    STK_CTIWZ_B = 0x28,        /* fctiwz output */
};

/** 8014CDD4 PSO3_EnvSound_UpdatePanVolume (213 instructions). Computes the pan, the volume-by-distance and the extra value of an
 * environment sound from the listener position and stores them at self+0x44 / +0x54 / +0x60. */
void port_EnvSound_UpdatePanVolume(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const double saved_f29 = ctx->fpr[29], saved_ps29 = ctx->ps1[29];
    const double saved_f30 = ctx->fpr[30], saved_ps30 = ctx->ps1[30];
    const double saved_f31 = ctx->fpr[31], saved_ps31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    port_save_fpr(ctx, sp + 0x60, 31);
    port_save_fpr(ctx, sp + 0x50, 30);
    port_save_fpr(ctx, sp + 0x40, 29);
    g_w32(ctx, sp + 0x34, saved_r29);
    g_w32(ctx, sp + 0x38, saved_r30);
    g_w32(ctx, sp + 0x3C, saved_r31);
    ctx->gpr[30] = self;
    ctx->gpr[31] = 0;
    u32 vol = 0, pan = 0, extra = 0;    /* r3, r31, r5 */
    /* the listener is the game camera; without one all three results stay 0 */
    const u32 cam = g_u32(ctx, G_GAME_CAMERA_OBJ);
    if (cam) {
        set_fpr(ctx, 1, g_f32(ctx, cam + CAMERA_X));
        const double zero = g_f32(ctx, ENVSND_ZERO);
        write_f32(ctx, sp + STK_LISTENER_POS, ctx->fpr[1]);
        write_f32(ctx, sp + STK_LISTENER_POS + 4, zero);
        write_f32(ctx, sp + STK_LISTENER_POS + 8, g_f32(ctx, cam + CAMERA_Z));
        if (g_u32(ctx, self + ENVSND_SOURCE)) {
            set_fpr(ctx, 30, g_f32(ctx, ENVSND_MAX_DIST));
            if (guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0xE || guest_call(ctx, PSO3_Scene_GetCurrentSub_8011BAB0) == 0x1F)
                ctx->fpr[30] = (float)(ctx->fpr[30] * (double)g_f32(ctx, ENVSND_DIST_MUL));
            const u32 pos = g_u32(ctx, self + ENVSND_SOURCE);
            set_fpr(ctx, 1, g_f32(ctx, pos));
            write_f32(ctx, sp + STK_SOURCE_POS, ctx->fpr[1]);
            write_f32(ctx, sp + STK_SOURCE_POS + 4, g_f32(ctx, ENVSND_ZERO));
            write_f32(ctx, sp + STK_SOURCE_POS + 8, g_f32(ctx, pos + 8));
            if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0) {
                set_fpr(ctx, 31, g_f32(ctx, ENVSND_FAR));
                guest_call(ctx, PSO3_GetGlobal5DA4_8001E1CC);
                s32 i = 0;
                ctx->gpr[29] = 0;
                for (;;) {
                    const s32 total = (s32)guest_call(ctx, PSO3_GetGlobal5DA4_8001E1CC);
                    if (!(i < total)) break;
                    const u32 slot = guest_call(ctx, PSO3_Lobby_GetNthPlayerSlot, (u32)i) & 0xFFFFu;
                    if ((s32)slot < 0xC) {
                        const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, slot);
                        if (player) {
                            set_fpr(ctx, 1, g_f32(ctx, player + PLAYER_X));
                            write_f32(ctx, sp + STK_LISTENER_POS, ctx->fpr[1]);
                            write_f32(ctx, sp + STK_LISTENER_POS + 4, g_f32(ctx, ENVSND_ZERO));
                            write_f32(ctx, sp + STK_LISTENER_POS + 8, g_f32(ctx, player + PLAYER_Z));
                        }
                        guest_call(ctx, PSO3_Vec3_DistXZSq_8009F360, sp + STK_LISTENER_POS, sp + STK_SOURCE_POS);
                        if (ctx->fpr[31] > ctx->fpr[1]) ctx->fpr[31] = ctx->fpr[1];
                    }
                    i++;
                    ctx->gpr[29] = (u32)i;
                }
                const double big = g_f32(ctx, ENVSND_FAR);
                if (!(big == ctx->fpr[31])) {
                    ctx->fpr[1] = ctx->fpr[31];
                    guest_call(ctx, PSO3_sqrtf_80015100);
                    ctx->fpr[31] = ctx->fpr[1];
                }
            } else {
                if (guest_call(ctx, PSO3_TCameraCtrl_GetCurrentMode_Thunk2) != 0) {
                    const u32 c2 = g_u32(ctx, G_GAME_CAMERA_OBJ);
                    set_fpr(ctx, 1, g_f32(ctx, c2 + CAMERA_X));
                    write_f32(ctx, sp + STK_LISTENER_POS, ctx->fpr[1]);
                    write_f32(ctx, sp + STK_LISTENER_POS + 4, g_f32(ctx, ENVSND_ZERO));
                    write_f32(ctx, sp + STK_LISTENER_POS + 8, g_f32(ctx, c2 + CAMERA_Z));
                } else {
                    const u32 player = guest_call(ctx, PSO3_TObjPlayer_GetBySlot_800D7910, g_u32(ctx, G_GAME_HUD_SEAT));
                    if (player) {
                        set_fpr(ctx, 1, g_f32(ctx, player + PLAYER_X));
                        write_f32(ctx, sp + STK_LISTENER_POS, ctx->fpr[1]);
                        write_f32(ctx, sp + STK_LISTENER_POS + 4, g_f32(ctx, ENVSND_ZERO));
                        write_f32(ctx, sp + STK_LISTENER_POS + 8, g_f32(ctx, player + PLAYER_Z));
                    }
                }
                guest_call(ctx, 0x8031F958u, sp + STK_LISTENER_POS, sp + STK_SOURCE_POS);
                ctx->fpr[31] = ctx->fpr[1];
            }
            /* pan: angle between the camera heading and the source direction, as -127..127 */
            if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0 || (g_u32(ctx, self + ENVSND_FLAGS) & 2) != 0) {
                pan = 0;
                ctx->gpr[31] = 0;
            } else {
                const double zero2 = g_f32(ctx, ENVSND_ZERO);
                if (ctx->fpr[31] > zero2) {
                    const u32 c3 = g_u32(ctx, G_GAME_CAMERA_OBJ);
                    const u32 p3 = g_u32(ctx, self + ENVSND_SOURCE);
                    set_fpr(ctx, 1, g_f32(ctx, c3 + CAMERA_Z));
                    const double f3 = g_f32(ctx, p3 + 8);
                    double f2 = g_f32(ctx, p3);
                    const double f0 = g_f32(ctx, c3 + CAMERA_X);
                    set_fpr(ctx, 1, (float)(f3 - ctx->fpr[1]));
                    f2 = (float)(f2 - f0);
                    set_fpr(ctx, 2, f2);
                    guest_call(ctx, PSO3_atan2f_8001594C);
                    const double k = read_f64(ctx, RAD_TO_ANGLE_B);
                    const u32 c4 = g_u32(ctx, G_GAME_CAMERA_OBJ);
                    const u32 base = g_u32(ctx, c4 + CAMERA_YAW);
                    const double scaled = k * ctx->fpr[1];
                    const u32 low = q73_g1_ctiwz_store(ctx, scaled, sp + STK_CTIWZ_A);
                    const u32 angle = low + (base + 0x4000u);
                    guest_call(ctx, PSO3_Nj_Sin_80384780, angle);
                    ctx->fpr[1] = -ctx->fpr[1];
                    const double f0b = (float)((double)g_f32(ctx, ENVSND_LEVEL_MAX) * ctx->fpr[1]);
                    const u32 low2 = q73_g1_ctiwz_store(ctx, f0b, sp + STK_CTIWZ_B);
                    pan = (u32)(s32)(s8)low2;
                    ctx->gpr[31] = pan;
                }
            }
            /* extra value: nearest-player distance times the cosine of the source angle (scaled by the object float) */
            if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) != 0 || (g_u32(ctx, self + ENVSND_FLAGS) & 8) != 0) {
                extra = 0;
            } else {
                const u32 p4 = g_u32(ctx, self + ENVSND_SOURCE);
                set_fpr(ctx, 1, g_f32(ctx, sp + STK_LISTENER_POS + 8));
                const double f3 = g_f32(ctx, p4 + 8);
                double f2 = g_f32(ctx, p4);
                const double f0 = g_f32(ctx, sp + STK_LISTENER_POS);
                set_fpr(ctx, 1, (float)(f3 - ctx->fpr[1]));
                f2 = (float)(f2 - f0);
                set_fpr(ctx, 2, f2);
                guest_call(ctx, PSO3_atan2f_8001594C);
                const u32 c5 = g_u32(ctx, G_GAME_CAMERA_OBJ);
                const u32 obj = g_u32(ctx, self);
                const double k = read_f64(ctx, RAD_TO_ANGLE_B);
                const u32 base = g_u32(ctx, c5 + CAMERA_YAW);
                u32 a29 = base - 0x4000u;
                const double scaled = k * ctx->fpr[1];
                const u32 low = q73_g1_ctiwz_store(ctx, scaled, sp + STK_CTIWZ_B);
                a29 = low + a29;
                ctx->gpr[29] = a29;
                guest_call(ctx, PSO3_Object_GetFloat2a4, obj);
                ctx->fpr[29] = ctx->fpr[1];
                guest_call(ctx, PSO3_Nj_Cos_8038479C, a29);
                double f0c = (float)(ctx->fpr[1] * ctx->fpr[29]);
                f0c = (float)(ctx->fpr[31] * f0c);
                extra = q73_g1_ctiwz_store(ctx, f0c, sp + STK_CTIWZ_A);
            }
            /* volume: falls off linearly between the near (40) and far (distance limit) distances */
            if ((g_u32(ctx, self + ENVSND_FLAGS) & 4) != 0) {
                vol = 0;
            } else {
                const double c1 = g_f32(ctx, ENVSND_NEAR);
                const double zero3 = g_f32(ctx, ENVSND_ZERO);
                const double n2 = (float)(ctx->fpr[31] - c1);
                const double d1 = (float)(ctx->fpr[30] - c1);
                double v = (float)(n2 / d1);
                set_fpr(ctx, 1, v);
                if (ctx->fpr[1] < zero3) ctx->fpr[1] = zero3;
                set_fpr(ctx, 1, (float)(ctx->fpr[1] * (double)g_f32(ctx, ENVSND_LEVEL_MAX)));
                const u32 low = q73_g1_ctiwz_store(ctx, ctx->fpr[1], sp + STK_CTIWZ_B);
                vol = 0u - low;
            }
        }
    }
    g_w32(ctx, self + ENVSND_VOLUME, vol);
    g_w32(ctx, self + ENVSND_PAN, pan);
    g_w32(ctx, self + ENVSND_EXTRA, extra);
    ctx->gpr[3] = vol;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    ctx->fpr[29] = saved_f29; ctx->ps1[29] = saved_ps29;
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = saved_ps30;
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_ps31;
    port_frame_leave(ctx, 0x70);
}

enum { WINCTRL_WINDOW_30 = 0x30 /* TWindowCtrl: window slot (also set by TWindowTimer_CreateAlt_Thunk) */ };
/** 80154AAC PSO3_TWindowTimer_CreateAlt_Thunk (16 instructions). If the global object (-0x4FC8(r13)) exists and its field 0x30 is 0, stores TWindowTimer_CreateAlt(obj) there. */
void port_TWindowTimer_CreateAlt_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 obj = g_u32(ctx, G_WINCTRL_INSTANCE);
    ctx->gpr[3] = obj;
    if (obj != 0 && g_u32(ctx, obj + WINCTRL_WINDOW_30) == 0) {
        const u32 created = guest_call(ctx, PSO3_TWindowTimer_CreateAlt, obj);
        const u32 again = g_u32(ctx, G_WINCTRL_INSTANCE);
        g_w32(ctx, again + WINCTRL_WINDOW_30, created);
    }
    port_frame_leave(ctx, 0x10);
}

/* TWindowCtrl fields: every slot holds a window or UI object pointer (0 when not open). */
enum {
    WINCTRL_VTABLE = 0x18,
    WINCTRL_WINDOW_2C = 0x2C,  /* window */
    WINCTRL_UI_3C = 0x3C,      /* UI object */
    WINCTRL_UI_40 = 0x40,      /* UI object */
    WINCTRL_UI_44 = 0x44,      /* UI object */
    WINCTRL_WINDOW_38 = 0x38,  /* window */
    WINCTRL_WINDOW_48 = 0x48,  /* window */
    WINCTRL_UI_FIRST = 0x4C,   /* 12 UI objects, 0x4C..0x78 */
    WINCTRL_UI_LAST = 0x78,
    WINCTRL_WIN_FIRST = 0x7C,  /* 3 windows, 0x7C..0x84 */
    WINCTRL_WIN_LAST = 0x84,
    WINCTRL_WIN2_FIRST = 0x88, /* 4 windows, 0x88..0x94 */
    WINCTRL_WIN2_LAST = 0x94,
};

/** 80156B9C PSO3_TWindowCtrl_Dtor (106 instructions). Closes owned windows/objects, clears the global self pointer, destroys the base object and optionally frees. */
void port_TWindowCtrl_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[30] = self; ctx->gpr[31] = arg4;
    if (self != 0) {
        g_w32(ctx, self + WINCTRL_VTABLE, VTABLE_TWindowCtrl);                      /* lis -0x7fba; addi -0x50ac */
        /* close every owned window / mark every owned UI object for delete, clearing the slots */
        for (u32 off = WINCTRL_WIN2_LAST; ; off -= 4) {                         /* 4 slots 0x94..0x88 */
            const u32 w = g_u32(ctx, self + off);
            if (w != 0) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + off, 0); }
            if (off == WINCTRL_WIN2_FIRST) break;
        }
        u32 w = g_u32(ctx, self + WINCTRL_WINDOW_48);
        if (w != 0) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + WINCTRL_WINDOW_48, 0); }
        w = g_u32(ctx, self + WINCTRL_WINDOW_38);
        if (w != 0) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + WINCTRL_WINDOW_38, 0); }
        w = g_u32(ctx, self + WINCTRL_WINDOW_30);
        if (w != 0) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + WINCTRL_WINDOW_30, 0); }
        w = g_u32(ctx, self + WINCTRL_UI_44);
        if (w != 0) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, w); g_w32(ctx, self + WINCTRL_UI_44, 0); }
        w = g_u32(ctx, self + WINCTRL_UI_40);
        if (w != 0) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, w); g_w32(ctx, self + WINCTRL_UI_40, 0); }
        for (u32 off = WINCTRL_WIN_LAST; ; off -= 4) {                         /* 3 slots 0x84..0x7C */
            w = g_u32(ctx, self + off);
            if (w != 0) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + off, 0); }
            if (off == WINCTRL_WIN_FIRST) break;
        }
        for (u32 off = WINCTRL_UI_LAST; ; off -= 4) {                         /* 12 slots 0x78..0x4C */
            w = g_u32(ctx, self + off);
            if (w != 0) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, w); g_w32(ctx, self + off, 0); }
            if (off == WINCTRL_UI_FIRST) break;
        }
        w = g_u32(ctx, self + WINCTRL_UI_3C);
        if (w != 0) { guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, w); g_w32(ctx, self + WINCTRL_UI_3C, 0); }
        w = g_u32(ctx, self + WINCTRL_WINDOW_2C);
        if (w != 0) { guest_call(ctx, PSO3_Window_Close, w); g_w32(ctx, self + WINCTRL_WINDOW_2C, 0); }
        /* drop the global self pointer, destroy the base object, free when called as a deleting dtor */
        if (g_u32(ctx, G_WINCTRL_INSTANCE) == self) g_w32(ctx, G_WINCTRL_INSTANCE, 0);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)arg4 > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80171EA4 PSO3_TWindowOptionCtrl_CreateMainMenu (77 instructions). Creates the option main menu window with seven text items (five on the PC); returns the window. */
void port_TWindowOptionCtrl_CreateMainMenu(CPUState* ctx) {
    static const u8 q73_g4_text[7] = { 0, 1, 3, 4, 5, 6, 7 };
    static const u8 q73_g4_code[7] = { 3, 7, 9, 0xB, 0x10, 0x19, 0x1B };
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    const u32 layout_pos = guest_call(ctx, PSO3_TWindowOptionCtrl_GetLayoutPos, 0xDD);
    const u32 window = guest_call(ctx, PSO3_TWindowMenu_Create4, layout_pos, 9);
    ctx->gpr[31] = window;
    /* the seven items: text id q73_g4_text[i], command code q73_g4_code[i] */
    for (int i = 0; i < 7; i++) {
        const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 7, q73_g4_text[i]);
        /* PC: "Network Option" (16) and "Snapshot" (11) are left out, as pc_prompts.c does at the original's call site */
        if (pc_prompts_options_item_hidden(q73_g4_code[i]) || pso_canonical_options_item_hidden(q73_g4_code[i])) continue;
        guest_call(ctx, PSO3_TWindow_AddItem, window, text, 6, q73_g4_code[i]);
    }
    set_fpr(ctx, 1, g_f32(ctx, OPTMENU_SCROLL_Y));
    guest_call(ctx, PSO3_TWindow_SetScrollTop, window);
    guest_call(ctx, PSO3_TWindow_LayoutEntriesScroll, window);
    ctx->gpr[3] = window;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80186480 PSO3_CharVisual_CopyFromIdentity_Thunk (9 instructions). Calls CharVisual_CopyFromIdentity with the incoming registers, returns 1. */
void port_CharVisual_CopyFromIdentity_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_CharVisual_CopyFromIdentity, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
    ctx->gpr[3] = 1;
    port_frame_leave(ctx, 0x10);
}

/** 80189A9C PSO3_CharCreate_SetCameraZoom_Thunk (13 instructions). Set the camera view params of the char-create camera, then zoom with the constant. */
void port_CharCreate_SetCameraZoom_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TCameraCtrl_SetViewParamsViaThunk, G_CAMERA_VIEW_PARAMS_DEFAULT); /* lis -0x7fba; addi 0x5140; addi 0x48 : 0x80460000 + 0x5140 + 0x48 */
    set_fpr(ctx, 1, g_f32(ctx, CHARCREATE_ZOOM));
    guest_call(ctx, PSO3_CharCreate_SetCameraZoom);
    port_frame_leave(ctx, 0x10);
}

/** helper: one spring axis step (the two identical 4-way ladders of 80189AD0). `diff` is the signed difference, `p` the
 *  address of the rate float; limits come from the r2 pool: upper/lower per ladder position. */

/* Char-create camera object fields. */
enum {
    CHRCAM_ROT_Y = 0x70,    /* s16 angle stepped toward arg4 */
    CHRCAM_ROT_X = 0x74,    /* s16 angle stepped toward arg5 */
    CHRCAM_POS_A = 0x6C,    /* f32 value 1 (spring toward f1) */
    CHRCAM_RATE_A = 0x88,   /* f32 rate of value 1 */
    CHRCAM_POS_B = 0x4C,    /* f32 value 2 (spring toward f2) */
    CHRCAM_RATE_B = 0x8C,   /* f32 rate of value 2 */
    CHRCAM_ANGLE_STEP = 0xC0, /* angle units per call */
};

/** 80189AD0 PSO3_ChrCreate_UpdateCameraSpring (125 instructions). Two spring/rate updates (+0x6c/+0x88 and +0x4c/+0x8c)
 *  toward targets f1/f2, then step two s16 angles (+0x74, +0x70) toward r5 / r4 by 0xC0. */
void port_ChrCreate_UpdateCameraSpring(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const double target_a = ctx->fpr[1], target_b = ctx->fpr[2];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    q73_g5_stmw(ctx, sp + 8, 30);
    ctx->gpr[30] = self; ctx->gpr[31] = arg4;
    /* value 1: spring rate toward target_a, then advance it */
    double diff = (float)(target_a - g_f32(ctx, self + CHRCAM_POS_A));
    q73_g5_spring_axis(ctx, self + CHRCAM_RATE_A, diff, 0);
    write_f32(ctx, self + CHRCAM_POS_A, (float)(g_f32(ctx, self + CHRCAM_POS_A) + g_f32(ctx, self + CHRCAM_RATE_A)));
    /* value 2: the same toward target_b */
    diff = (float)(target_b - g_f32(ctx, self + CHRCAM_POS_B));
    q73_g5_spring_axis(ctx, self + CHRCAM_RATE_B, diff, 1);
    set_fpr(ctx, 1, g_f32(ctx, self + CHRCAM_POS_B));
    write_f32(ctx, self + CHRCAM_POS_B, (float)(g_f32(ctx, self + CHRCAM_POS_B) + g_f32(ctx, self + CHRCAM_RATE_B)));
    /* step the two angles toward the requested ones */
    ctx->gpr[3] = guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, self + CHRCAM_ROT_X), arg5, CHRCAM_ANGLE_STEP);
    g_w32(ctx, self + CHRCAM_ROT_X, ctx->gpr[3]);
    ctx->gpr[3] = guest_call(ctx, PSO3_S16_StepToward, g_u32(ctx, self + CHRCAM_ROT_Y), arg4, CHRCAM_ANGLE_STEP);
    g_w32(ctx, self + CHRCAM_ROT_Y, ctx->gpr[3]);
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8018A0CC PSO3_ChrCreate_UpdateCameraSpringTick_Thunk (8 instructions). Tail forward to ChrCreate_UpdateCameraSpringTick with the incoming registers. */
void port_ChrCreate_UpdateCameraSpringTick_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_ChrCreate_UpdateCameraSpringTick, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5], ctx->gpr[6]);
    port_frame_leave(ctx, 0x10);
}

/** 8018A980 PSO3_TChCrCharSelect_Create_Thunk (11 instructions). Reset two small-data selection words to -1, then create the char-select object. */
void port_TChCrCharSelect_Create_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_CHRSEL_GROUP, 0xFFFFFFFFu);
    g_w32(ctx, G_CHRSEL_SELECTION, 0xFFFFFFFFu);
    guest_call(ctx, PSO3_TChCrCharSelect_Create);
    port_frame_leave(ctx, 0x10);
}

/* Costume menu (hair menu / assign menu) object fields. */
enum {
    CMMENU_ACTIVE = 0x20,      /* hair menu: s32 set after the first frame */
    CMMENU_ROW = 0x24,         /* s32 selected row */
    CMMENU_FADE_HAIR = 0x34,   /* hair menu: f32 fade 0..1 */
    CMMENU_OPEN_HAIR = 0x30,   /* hair menu: s32 0 = closing */
    CMMENU_TICKS = 0x2C,       /* hair menu: s32 frame counter */
    CMMENU_CHAR = 0x1C,        /* u32 -> character data being edited */
    CMMENU_HAIR_COUNT = 0x28,  /* hair menu: s32 number of hair styles */
    CHAR_HAIR_STYLE = 0x40,    /* s16 hair style of the character data */
    CHAR_COLORS = 0x38,        /* s16[] colour values, indexed by row (+ 4) * 2 */
};

/** 8018C7CC PSO3_TObjCMHairMenu_Update (176 instructions). Per-frame hair menu: fade in/out, row cycling, value adjust. */
void port_TObjCMHairMenu_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    g_w32(ctx, sp + 0x14, saved_r29);                /* stmw r29 */
    g_w32(ctx, sp + 0x18, saved_r30);
    g_w32(ctx, sp + 0x1C, saved_r31);
    ctx->gpr[31] = self;
    g_w32(ctx, self + CMMENU_TICKS, g_u32(ctx, self + CMMENU_TICKS) + 1);
    /* first frame: only mark the menu active */
    if ((s32)g_u32(ctx, self + CMMENU_ACTIVE) == 0) {
        g_w32(ctx, self + CMMENU_ACTIVE, 1);
        goto done;
    }
    /* closing: fade out, delete the object when fully faded */
    if ((s32)g_u32(ctx, self + CMMENU_OPEN_HAIR) == 0) {
        set_fpr(ctx, 2, g_f32(ctx, self + CMMENU_FADE_HAIR));
        set_fpr(ctx, 1, g_f32(ctx, MENU_FADE_OUT_STEP));
        set_fpr(ctx, 0, g_f32(ctx, MENU_FADE_MIN));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
        write_f32(ctx, self + CMMENU_FADE_HAIR, ctx->fpr[1]);
        if (ctx->fpr[1] <= ctx->fpr[0]) {        /* fcmpo; cror eq=lt|eq; bne */
            write_f32(ctx, self + CMMENU_FADE_HAIR, ctx->fpr[0]);
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);  /* MarkForDelete */
        }
        goto done;
    }
    /* open: fade in up to 1.0 */
    set_fpr(ctx, 2, g_f32(ctx, self + CMMENU_FADE_HAIR));
    set_fpr(ctx, 1, g_f32(ctx, MENU_FADE_IN_STEP));
    set_fpr(ctx, 0, g_f32(ctx, MENU_FADE_MAX));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
    write_f32(ctx, self + CMMENU_FADE_HAIR, ctx->fpr[1]);
    if (ctx->fpr[1] > ctx->fpr[0]) write_f32(ctx, self + CMMENU_FADE_HAIR, ctx->fpr[0]);   /* ble skips */

    /* up / down (0x20 / 0x10) change the row, with wrap and a cursor sound */
    if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x20)) {
        s32 v = (s32)g_u32(ctx, self + CMMENU_ROW) + 1;
        g_w32(ctx, self + CMMENU_ROW, (u32)v);
        if (v >= 4) g_w32(ctx, self + CMMENU_ROW, 0);
        q73_g3_se(ctx, 0x00051433u /* lis 5; addi 0x1433 */);
    } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x10)) {
        s32 v = (s32)g_u32(ctx, self + CMMENU_ROW) - 1;
        g_w32(ctx, self + CMMENU_ROW, (u32)v);
        if (v < 0) g_w32(ctx, self + CMMENU_ROW, 3);
        q73_g3_se(ctx, 0x00051433u /* lis 5; addi 0x1433 */);
    }

    {
        const s32 row = (s32)g_u32(ctx, self + CMMENU_ROW);
        /* row 0 cycles the hair style (left / right = 0x80 / 0x40); other rows adjust a colour value 0..255 */
        if (row == 0) {
            const u32 obj = g_u32(ctx, self + CMMENU_CHAR);
            ctx->gpr[30] = obj;
            if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x80)) {
                s32 nv = (s32)g_s16(ctx, obj + CHAR_HAIR_STYLE) + 1;
                g_w16(ctx, obj + CHAR_HAIR_STYLE, (u16)nv);
                if ((s32)(s16)nv >= (s32)g_u32(ctx, self + CMMENU_HAIR_COUNT)) g_w16(ctx, obj + CHAR_HAIR_STYLE, 0);
                q73_g3_se(ctx, 0x00051433u /* lis 5; addi 0x1433 */);
            } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x40)) {
                s32 nv = (s32)g_s16(ctx, obj + CHAR_HAIR_STYLE) - 1;
                g_w16(ctx, obj + CHAR_HAIR_STYLE, (u16)nv);
                if ((s16)nv < 0) {
                    g_w16(ctx, obj + CHAR_HAIR_STYLE, (u16)((s32)g_u32(ctx, self + CMMENU_HAIR_COUNT) - 1));
                }
                q73_g3_se(ctx, 0x00051433u /* lis 5; addi 0x1433 */);
            }
        } else {
            const u32 obj = g_u32(ctx, self + CMMENU_CHAR);
            const u32 idx = (u32)(row + 4) * 2 + CHAR_COLORS;
            ctx->gpr[30] = obj;
            ctx->gpr[29] = idx;
            if (guest_call(ctx, PSO3_Global_TestFlags804d4c48, 0x80)) {
                g_w16(ctx, obj + idx, (u16)((s32)g_s16(ctx, obj + idx) + 1));
            } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c48, 0x40)) {
                g_w16(ctx, obj + idx, (u16)((s32)g_s16(ctx, obj + idx) - 1));
            } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c44, 0x80)) {
                g_w16(ctx, obj + idx, (u16)((s32)g_s16(ctx, obj + idx) + 5));
            } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c44, 0x40)) {
                g_w16(ctx, obj + idx, (u16)((s32)g_s16(ctx, obj + idx) - 5));
            }
            const s32 cur = (s32)g_s16(ctx, obj + idx);
            if (cur > 0xFF) g_w16(ctx, obj + idx, 0xFF);
            else if (cur < 0) g_w16(ctx, obj + idx, 0);
        }
    }
    /* confirm / cancel (flags 6): play the sound and start closing */
    if (guest_call(ctx, PSO3_Global_TestFlags804d4c48, 6)) {
        q73_g3_se(ctx, 0x00051430u /* lis 5; addi 0x1430 */);
        guest_call(ctx, PSO3_TObjCMName_ClearGlobal4E7C);
        g_w32(ctx, self + CMMENU_OPEN_HAIR, 0);
    }
done:
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* TObjCMAssignMenu fields. */
enum {
    ASSIGN_CHAR = 0x1C,        /* u32 -> character data being edited */
    ASSIGN_ACTIVE = 0x20,      /* s32 set after the first frame */
    ASSIGN_ROW = 0x24,         /* s32 selected row (index into the character's s16 values at +0x38) */
    ASSIGN_VALUE = 0x28,       /* s32 current value of the row */
    ASSIGN_COUNT = 0x2C,       /* s32 number of choices of the row */
    ASSIGN_PAGES = 0x30,       /* s32 number of pages */
    ASSIGN_PAGE_MASK = 0x34,   /* u32 bit mask of the pages */
    ASSIGN_TICKS = 0x38,       /* s32 frame counter */
    ASSIGN_OPEN = 0x3C,        /* s32 0 = closing */
    ASSIGN_FADE = 0x40,        /* f32 fade 0..1 */
    ASSIGN_PAGE_STRIDE = 0x44, /* s32 choices per page */
    ASSIGN_PAGE_COUNT = 0x48,  /* s32 pages shown */
    ASSIGN_ROWS = 0x4C,        /* s32 number of page rows */
    ASSIGN_SCROLL = 0x58,      /* f32 scroll offset (page units) */
    ASSIGN_VTABLE = 0x18,
    CHARDATA_VALUES = 0x38,    /* s16[] per row values of the character data */
    STK_ASSIGN_CVT = 0x08,     /* f64 int-to-double scratch */
};

/** 8018D3E4 PSO3_TObjCMAssignMenu_Update (198 instructions). Per-frame update of the assign menu: fade value at +0x40, cursor input (up/down/left/right) moving the page cursor with wrap, scroll offset at +0x58 easing toward the page, close/confirm via flags. */
void port_TObjCMAssignMenu_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    double f0, f1, f2;
    s32 step;
    ctx->gpr[30] = self;
    g_w32(ctx, self + ASSIGN_TICKS, g_u32(ctx, self + ASSIGN_TICKS) + 1);
    /* closing: fade out, delete the object when fully faded */
    if (g_u32(ctx, self + ASSIGN_OPEN) == 0) {
        f2 = g_f32(ctx, self + ASSIGN_FADE);
        f1 = g_f32(ctx, MENU_FADE_OUT_STEP);
        f0 = g_f32(ctx, MENU_FADE_MIN);
        f1 = (float)(f2 + f1);
        set_fpr(ctx, 2, f2); set_fpr(ctx, 1, f1); set_fpr(ctx, 0, f0);
        write_f32(ctx, self + ASSIGN_FADE, f1);
        if (f1 <= f0) {                       /* cror eq,lt,eq ; bne -> exit */
            write_f32(ctx, self + ASSIGN_FADE, f0);
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        }
        goto done;
    }
    f2 = g_f32(ctx, self + ASSIGN_FADE);
    f1 = g_f32(ctx, MENU_FADE_IN_STEP);
    f0 = g_f32(ctx, MENU_FADE_MAX);
    f1 = (float)(f2 + f1);
    set_fpr(ctx, 2, f2); set_fpr(ctx, 1, f1); set_fpr(ctx, 0, f0);
    write_f32(ctx, self + ASSIGN_FADE, f1);
    if (f1 > f0) write_f32(ctx, self + ASSIGN_FADE, f0);

    /* input: up / down (0x80 / 0x40) = +-1 choice, left / right (0x20 / 0x10) = +-one page */
    step = 0;
    ctx->gpr[28] = 0;
    if (g_u32(ctx, self + ASSIGN_ACTIVE) != 0) {
        if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x80) != 0) {
            step = 1;
        } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x40) != 0) {
            step = -1;
        }
        if ((s32)g_u32(ctx, self + ASSIGN_ROWS) > 1) {
            if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x20) != 0) {
                step = (s32)g_u32(ctx, self + ASSIGN_PAGE_STRIDE);
            } else if (guest_call(ctx, PSO3_Global_TestFlags804d4c4c, 0x10) != 0) {
                step = -(s32)g_u32(ctx, self + ASSIGN_PAGE_STRIDE);
            }
        }
    }
    ctx->gpr[28] = (u32)step;
    if (step != 0) {
        const u32 pages = g_u32(ctx, self + ASSIGN_CHAR);                 /* r29 */
        const u32 idx = (g_u32(ctx, self + ASSIGN_ROW) << 1) + CHARDATA_VALUES;      /* r31 */
        const s32 oldv = g_s16(ctx, pages + idx);                   /* r6 */
        s32 newv;
        ctx->gpr[29] = pages; ctx->gpr[31] = idx;
        g_w16(ctx, pages + idx, (u16)(oldv + step));
        if (step == 1 || step == -1) {
            newv = g_s16(ctx, pages + idx);
            const s32 limit = (s32)g_u32(ctx, self + ASSIGN_COUNT);
            if (newv >= limit) g_w16(ctx, pages + idx, 0);
            else if (newv < 0) g_w16(ctx, pages + idx, (u16)(limit - 1));
        } else {
            const s32 stride = (s32)g_u32(ctx, self + ASSIGN_PAGE_STRIDE);        /* r4 */
            const s32 cur = g_s16(ctx, pages + idx);                /* r3 */
            const s32 lim = (s32)g_u32(ctx, self + ASSIGN_PAGES);           /* r5 */
            const s32 q = port_div(oldv, stride);
            const s32 rem = (s16)(u16)(oldv - (s32)((u32)q * (u32)stride)); /* CHECK: divw by 0 follows port_div (0/-1) */
            if (cur >= lim) {
                g_w16(ctx, pages + idx, (u16)rem);
            } else if (cur < 0) {
                u32 t = (u32)rem;
                while ((s32)(t + (u32)stride) < lim) t += (u32)stride;
                g_w16(ctx, pages + idx, (u16)t);
            }
        }
        newv = g_s16(ctx, pages + idx);
        if (newv != oldv) guest_call(ctx, PSO3_SE_Play_80130608, 0x00051433u /* lis 5; addi 0x1433 */, 0, 0, 0);
        g_w32(ctx, self + ASSIGN_VALUE, (u32)(s32)g_s16(ctx, pages + idx));
    }

    /* ease the scroll offset toward the current page, 1/3 page per frame, without overshoot */
    guest_call(ctx, PSO3_TObjCMAssignMenu_SetupPaging, self);
    {
        const u32 hi = 0x43300000u;                                 /* lis 0x4330 */
        u32 w = g_u32(ctx, self + ASSIGN_PAGE_COUNT);
        g_w32(ctx, sp + STK_ASSIGN_CVT, hi);
        w ^= 0x80000000u;
        ctx->fpr[2] = read_f64(ctx, BIAS_MENU);
        g_w32(ctx, sp + STK_ASSIGN_CVT + 4, w);
        f1 = g_f32(ctx, self + ASSIGN_SCROLL);
        set_fpr(ctx, 1, f1);
        f0 = (float)(read_f64(ctx, sp + STK_ASSIGN_CVT) - ctx->fpr[2]);
        set_fpr(ctx, 0, f0);
        if (f1 < f0) {
            f0 = g_f32(ctx, MENU_SCROLL_EASE);
            g_w32(ctx, sp + STK_ASSIGN_CVT, hi);
            f0 = (float)(f1 + f0);
            set_fpr(ctx, 0, f0);
            write_f32(ctx, self + ASSIGN_SCROLL, f0);
            w = g_u32(ctx, self + ASSIGN_PAGE_COUNT);
            f1 = g_f32(ctx, self + ASSIGN_SCROLL);
            set_fpr(ctx, 1, f1);
            w ^= 0x80000000u;
            g_w32(ctx, sp + STK_ASSIGN_CVT + 4, w);
            f0 = (float)(read_f64(ctx, sp + STK_ASSIGN_CVT) - ctx->fpr[2]);
            set_fpr(ctx, 0, f0);
            if (f1 > f0) {
                g_w32(ctx, sp + STK_ASSIGN_CVT + 4, w);
                g_w32(ctx, sp + STK_ASSIGN_CVT, hi);
                f0 = (float)(read_f64(ctx, sp + STK_ASSIGN_CVT) - ctx->fpr[2]);
                set_fpr(ctx, 0, f0);
                write_f32(ctx, self + ASSIGN_SCROLL, f0);
            }
        } else {
            g_w32(ctx, sp + STK_ASSIGN_CVT + 4, w);
            g_w32(ctx, sp + STK_ASSIGN_CVT, hi);
            f0 = (float)(read_f64(ctx, sp + STK_ASSIGN_CVT) - ctx->fpr[2]);
            set_fpr(ctx, 0, f0);
            if (f1 > f0) {
                f0 = g_f32(ctx, MENU_SCROLL_EASE);
                g_w32(ctx, sp + STK_ASSIGN_CVT, hi);
                f0 = (float)(f1 - f0);
                set_fpr(ctx, 0, f0);
                write_f32(ctx, self + ASSIGN_SCROLL, f0);
                w = g_u32(ctx, self + ASSIGN_PAGE_COUNT);
                f1 = g_f32(ctx, self + ASSIGN_SCROLL);
                set_fpr(ctx, 1, f1);
                w ^= 0x80000000u;
                g_w32(ctx, sp + STK_ASSIGN_CVT + 4, w);
                f0 = (float)(read_f64(ctx, sp + STK_ASSIGN_CVT) - ctx->fpr[2]);
                set_fpr(ctx, 0, f0);
                if (f1 < f0) {
                    g_w32(ctx, sp + STK_ASSIGN_CVT + 4, w);
                    g_w32(ctx, sp + STK_ASSIGN_CVT, hi);
                    f0 = (float)(read_f64(ctx, sp + STK_ASSIGN_CVT) - ctx->fpr[2]);
                    set_fpr(ctx, 0, f0);
                    write_f32(ctx, self + ASSIGN_SCROLL, f0);
                }
            }
        }
        ctx->gpr[3] = hi;                                           /* r3 still 0x43300000 when the tests below are skipped */
    }
    /* confirm / cancel (flags 6) starts closing; the very first frame only marks the menu active */
    if (g_u32(ctx, self + ASSIGN_ACTIVE) != 0 && guest_call(ctx, PSO3_Global_TestFlags804d4c48, 6) != 0) {
        guest_call(ctx, PSO3_SE_Play_80130608, 0x00051430u /* lis 5; addi 0x1430 */, 0, 0, 0);
        guest_call(ctx, PSO3_TObjCMName_ClearGlobal4E7C);
        g_w32(ctx, self + ASSIGN_OPEN, 0);
    } else if (g_u32(ctx, self + ASSIGN_ACTIVE) == 0) {
        g_w32(ctx, self + ASSIGN_ACTIVE, 1);
    }
done:
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/* CharData fields (named in readability round 3). */
enum {
    CHARDATA_FLAGS = 0x34,   /* u32 flags of the character data (bit 0x10 picks the row-1 variant) */
};

/** 8018D7A4 PSO3_TObjCMAssignMenu_Ctor (101 instructions). Constructs the assign menu: vtable 0x80465700, identity, page counts from the costume table, bitmask of pages, paging setup, scroll offset, sets the CharCreate global by menu mode; returns self. */
void port_TObjCMAssignMenu_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], mode = ctx->gpr[5];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    u32 r5, r6;
    double f1;
    ctx->gpr[31] = self;
    ctx->gpr[30] = mode;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, ctx->gpr[4], mode, ctx->gpr[6], ctx->gpr[7], ctx->gpr[8], ctx->gpr[9], ctx->gpr[10]);
    g_w32(ctx, self + ASSIGN_VTABLE, VTABLE_TObjCMAssignMenu);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TOBJCMASSIGNMENU));
    g_w32(ctx, self + ASSIGN_CHAR, g_u32(ctx, G_CHCR_OBJECT_STATE_8057D038));
    g_w32(ctx, self + ASSIGN_ACTIVE, 0);
    g_w32(ctx, self + ASSIGN_ROW, mode);
    {
        const u32 costume = guest_call(ctx, PSO3_CharVisual_GetEffectiveCostume, g_u32(ctx, self + ASSIGN_CHAR));
        const u32 base = G_CHR_TABLE /* lis -0x7fba; addi 0x2950 */ + costume * 0x2C;
        g_w32(ctx, self + ASSIGN_COUNT, (u32)(s32)g_s16(ctx, base + (g_u32(ctx, self + ASSIGN_ROW) << 1)));
    }
    g_w32(ctx, self + ASSIGN_VALUE, (u32)(s32)g_s16(ctx, g_u32(ctx, self + ASSIGN_CHAR) + (g_u32(ctx, self + ASSIGN_ROW) << 1) + CHARDATA_VALUES));
    g_w32(ctx, self + ASSIGN_PAGES, 0);
    g_w32(ctx, self + ASSIGN_PAGE_MASK, 0);
    /* page count = choices of the row; page mask = one bit per page */
    r5 = 1; r6 = 0;
    while ((s32)r6 < (s32)g_u32(ctx, self + ASSIGN_COUNT)) {
        g_w32(ctx, self + ASSIGN_PAGES, g_u32(ctx, self + ASSIGN_PAGES) + 1);
        r6++;
        g_w32(ctx, self + ASSIGN_PAGE_MASK, g_u32(ctx, self + ASSIGN_PAGE_MASK) | r5);
        r5 <<= 1;
    }
    guest_call(ctx, PSO3_TObjCMAssignMenu_SetupPaging, self);
    {
        u32 w = g_u32(ctx, self + ASSIGN_PAGE_COUNT);
        g_w32(ctx, sp + STK_ASSIGN_CVT, 0x43300000u);
        w ^= 0x80000000u;
        ctx->fpr[2] = read_f64(ctx, BIAS_MENU);
        g_w32(ctx, sp + STK_ASSIGN_CVT + 4, w);
        set_fpr(ctx, 0, g_f32(ctx, MENU_FADE_MIN));
        f1 = (float)(read_f64(ctx, sp + STK_ASSIGN_CVT) - ctx->fpr[2]);
        set_fpr(ctx, 1, f1);
        write_f32(ctx, self + ASSIGN_SCROLL, f1);
        g_w32(ctx, self + ASSIGN_OPEN, 1);
        write_f32(ctx, self + ASSIGN_FADE, ctx->fpr[0]);
    }
    /* the row selects which char-create screen state is shown */
    switch ((s32)g_u32(ctx, self + ASSIGN_ROW)) {
        case 0: guest_call(ctx, PSO3_ChCr_SetGlobal745C, 6); break;
        case 1:
            if (g_u32(ctx, g_u32(ctx, self + ASSIGN_CHAR) + CHARDATA_FLAGS) & 0x10) guest_call(ctx, PSO3_ChCr_SetGlobal745C, 8);
            else guest_call(ctx, PSO3_ChCr_SetGlobal745C, 7);
            break;
        case 2: guest_call(ctx, PSO3_ChCr_SetGlobal745C, 4); break;
        case 3: guest_call(ctx, PSO3_ChCr_SetGlobal745C, 3); break;
        default: break;
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 8018F844 PSO3_TObjCMMainMenu_ReadStickInput_Thunk (9 instructions). ReadStickInput then Input_UpdateEdgeState; r3/args pass through untouched. */
void port_TObjCMMainMenu_ReadStickInput_Thunk(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_TObjCMMainMenu_ReadStickInput);                                  /* CHECK: original passes entry r3..r10 through unchanged; relies on guest_call keeping ctx regs */
    guest_call(ctx, PSO3_Input_UpdateEdgeState);                                  /* CHECK: r3 = result of the first call, other args unchanged */
    port_frame_leave(ctx, 0x10);
}

/* ChrCreate fields (named in readability round 3). */
enum {
    CCSTAT_CLASS_ID = 0x3A1,   /* u8 character class id (first argument of InitStats) */
};

/** 8019CF6C PSO3_ChrCreate_InitStats_Thunk (11 instructions). InitStats(byte at +0x3A1, self, 0). */
void port_ChrCreate_InitStats_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_ChrCreate_InitStats, g_u8(ctx, self + CCSTAT_CLASS_ID), self, 0);
    port_frame_leave(ctx, 0x10);
}

/** 8019D154 PSO3_CharSave_InitNewSlotFromIdentity (11 instructions). CharSave_InitNewSlot(GetCurrentIdentity(0xFFFF)). */
void port_CharSave_InitNewSlotFromIdentity(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 ident = guest_call(ctx, PSO3_GetCurrentIdentity_8011B56C, 0x0000FFFFu /* lis 1; addi -1 */);
    guest_call(ctx, PSO3_CharSave_InitNewSlot, ident);
    port_frame_leave(ctx, 0x10);
}

/* TAdFadeGC fields. */
enum {
    ADFADE_TICKS = 0x1C,       /* s32 frame counter */
    ADFADE_VALUE = 0x20,       /* f32 state 0 value */
    ADFADE_STATE = 0x28,       /* s32: 0 rise, 1 fade in, 2 fade out */
    ADFADE_PROGRESS = 0x2C,    /* f32 progress 0..1 */
    ADFADE_COLOR = 0x30,       /* u32 alpha colour (0xAARRGGBB-like) written by states 1 and 2 */
    ADFADE_SPEED = 0x34,       /* f32 progress change per frame */
    STK_ADFADE_CTIWZ = 0x08,
};

/** 801A0484 PSO3_TAdFadeGC_Update (79 instructions). Tick the fade object: state 0 fades the +0x20 value up to a cap,
 *  states 1/2 advance +0x2c by +0x34 and write an alpha colour at +0x30, deleting the object at the limit. */
void port_TAdFadeGC_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_TObject_IsAliveChain_8013453C) == 0) {
        /* r3 stays 0 */
    } else {
        const u32 ticks = g_u32(ctx, self + ADFADE_TICKS);
        g_w32(ctx, self + ADFADE_TICKS, ticks + 1);
        ctx->gpr[3] = ticks; /* lwz r3,0x1c : the last r3 write on the paths without a further call */
        const s32 state = g_s32(ctx, self + ADFADE_STATE);
        /* state 0: rise to the cap; state 1: fade in (white, alpha = progress * 255); state 2: fade out (black) */
        if (state == 0) {
            const double f1 = g_f32(ctx, self + ADFADE_VALUE);
            const double f0 = (float)(f1 + g_f32(ctx, ADFADE_RISE));
            const double cap = g_f32(ctx, ADFADE_RISE_CAP);
            write_f32(ctx, self + ADFADE_VALUE, f0);
            const double reloaded = g_f32(ctx, self + ADFADE_VALUE);
            write_f32(ctx, self + ADFADE_VALUE, reloaded > cap ? cap : reloaded);
            set_fpr(ctx, 1, f1);
        } else if (state == 1) {
            const double sum = (float)(g_f32(ctx, self + ADFADE_PROGRESS) + g_f32(ctx, self + ADFADE_SPEED));
            const double limit = g_f32(ctx, ADFADE_ONE);
            write_f32(ctx, self + ADFADE_PROGRESS, sum);
            const double f1 = g_f32(ctx, self + ADFADE_PROGRESS);
            set_fpr(ctx, 1, f1);
            if (f1 > limit) {
                write_f32(ctx, self + ADFADE_PROGRESS, limit);
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
            } else {
                const double scaled = (float)(g_f32(ctx, ADFADE_ALPHA_MAX) * f1);
                const u32 low = q73_g5_fctiwz_store(ctx, sp + STK_ADFADE_CTIWZ, scaled);
                g_w32(ctx, self + ADFADE_COLOR, (low << 24) | 0x00FF0000u | 0xFFFFu);
            }
        } else if (state == 2) {
            const double sum = (float)(g_f32(ctx, self + ADFADE_PROGRESS) + g_f32(ctx, self + ADFADE_SPEED));
            const double limit = g_f32(ctx, ADFADE_ZERO);
            write_f32(ctx, self + ADFADE_PROGRESS, sum);
            const double f1 = g_f32(ctx, self + ADFADE_PROGRESS);
            set_fpr(ctx, 1, f1);
            if (f1 < limit) {
                write_f32(ctx, self + ADFADE_PROGRESS, limit);
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
            } else {
                const double scaled = (float)(g_f32(ctx, ADFADE_ALPHA_MAX) * f1);
                const u32 low = q73_g5_fctiwz_store(ctx, sp + STK_ADFADE_CTIWZ, scaled);
                g_w32(ctx, self + ADFADE_COLOR, low << 24);
            }
        }
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 801A5654 PSO3_SysInit_Slots16x24_Term (8 instructions). Forward to Slots16x24_Reset. */
void port_SysInit_Slots16x24_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    guest_call(ctx, PSO3_Slots16x24_Reset);
    port_frame_leave(ctx, 0x10);
}

/** 801A5674 PSO3_SysInit_Slots16x24_Init (8 instructions). Calls Slots16x24_Reset. */
void port_SysInit_Slots16x24_Init(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Slots16x24_Reset, arg3, arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 801BAE60 PSO3_UIObject_MarkForDeleteAndSetVisible (12 instructions). MarkForDelete(self); if global at -0x4B50(r13) set, SetFlag0x10 on it. */
void port_UIObject_MarkForDeleteAndSetVisible(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    ctx->gpr[3] = g_u32(ctx, G_TITLE_INSTANCE);
    if (ctx->gpr[3]) guest_call(ctx, PSO3_UIObject_SetFlag0x10ViaThunk, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 801BAE90 PSO3_UIObject_MarkForDeleteAndClearBit1 (12 instructions). MarkForDelete(self); if the global at -0x4B50(r13) is set, Flags4_ClearBit1_Thunk(it). */
void port_UIObject_MarkForDeleteAndClearBit1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
    ctx->gpr[3] = g_u32(ctx, G_TITLE_INSTANCE);
    if (ctx->gpr[3] != 0) guest_call(ctx, PSO3_Flags4_ClearBit1_Thunk, ctx->gpr[3]);
    port_frame_leave(ctx, 0x10);
}

/** 801BAFF0 PSO3_Window_CopyLayoutSlotR (10 instructions). Set the layout-slot selector word to 2, then copy slot O. */
void port_Window_CopyLayoutSlotR(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    g_w32(ctx, G_TITLE_LAYOUT_SLOT_SELECTOR, 2);
    guest_call(ctx, PSO3_Window_CopyLayoutSlotO);
    port_frame_leave(ctx, 0x10);
}

/** 80296E08 PSO3_GlobalFlag_Assign (12 instructions). Sets the global flag if arg4 is non-zero, clears it otherwise. */
void port_GlobalFlag_Assign(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if ((s32)arg4 != 0) guest_call(ctx, PSO3_GlobalFlag_Set, arg3, arg4, arg5);
    else guest_call(ctx, PSO3_GlobalFlag_Clear, arg3, arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

/** 802CB428 PSO3_GlobalFlag_Assign_Thunk5 (14 instructions). If 0 <= index < 0xB4 call GlobalFlag_Assign(index + 0x17D4). */
void port_GlobalFlag_Assign_Thunk5(CPUState* ctx) {
    const s32 index = (s32)ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    if (index >= 0 && index < 0xB4) guest_call(ctx, PSO3_GlobalFlag_Assign, (u32)index + 0x17D4u);
    port_frame_leave(ctx, 0x10);
}

/** 802E5AA0 PSO3_Object_ProcessTime (11 instructions). Frees the global pool if the global pointer is set. */
void port_Object_ProcessTime(CPUState* ctx) {
    const u32 arg3 = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (g_u32(ctx, G_BLOCK_FILE_HANDLE) != 0) guest_call(ctx, PSO3_MemPool_FreeGlobal, arg3, arg4, arg5);
    port_frame_leave(ctx, 0x10);
}

/* TCCAeOptionBack fields. */
enum {
    AEBACK_PACKAGE = 0x1C,     /* u32 -> AePackage */
    AEBACK_FADE = 0x20,        /* u32 -> fade object */
    AEBACK_FADE_TIME = 0x24,   /* s32 fade duration (frames), 0 = no fade object */
    AEBACK_MODE = 0x28,        /* u32 mode passed to the AePackage */
    AEBACK_CREATED = 0x2C,     /* s32 set once the layers exist */
    AEBACK_FLAGS = 0x30,       /* u32: 1 = option layers, 4 = extra layer */
    AEBACK_LAYER_TABLE = G_CTRADE_GLOBAL_WORD_0, /* two TAeLayer pointers (+0, +4) */
};

enum { AELAYER_EMBEDDED = 0x1C /* TAeLayer: the embedded layout element */ };
/** 802F83DC PSO3_TCCAeOptionBack_TryCreateLayers (87 instructions). Lazily allocates the AePackage (+0x1c) and fade object (+0x20), then creates the AE layers (ids 8, 0x10/0x12 with globals at 0x804F6AF8, 6) according to the flags at +0x30. */
void port_TCCAeOptionBack_TryCreateLayers(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (g_u32(ctx, self + AEBACK_PACKAGE) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x5C);
        if (obj != 0) {
            const u32 r5 = g_u32(ctx, GUEST_R2 - 0x2FD8);
            const u32 r6 = g_u32(ctx, self + AEBACK_MODE);
            obj = guest_call(ctx, PSO3_AePackage_Ctor, obj, self, r5, r6);
        }
        g_w32(ctx, self + AEBACK_PACKAGE, obj);
    }
    /* with mode 0 the layers are only created when the bit-1 check passes */
    if (g_u32(ctx, self + AEBACK_MODE) == 0) {
        if (guest_call(ctx, PSO3_Field28_Bit1_Thunk5, self) == 0) goto done;
    }
    if ((s32)g_u32(ctx, self + AEBACK_FADE_TIME) > 0 && g_u32(ctx, self + AEBACK_FADE) == 0) {
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x4C);
        if (obj != 0) obj = guest_call(ctx, PSO3_TObj8047f230_Ctor, obj, self);
        g_w32(ctx, self + AEBACK_FADE, obj);
        guest_call(ctx, PSO3_UiFade_Start, g_u32(ctx, self + AEBACK_FADE), 1, g_u32(ctx, self + AEBACK_FADE_TIME));
    }
    /* background layer, then the optional layers by flag */
    guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + AEBACK_PACKAGE), 8, 1);
    g_w32(ctx, self + AEBACK_CREATED, 1);
    if (g_u32(ctx, self + AEBACK_FLAGS) & 1) {
        const u32 tbl = AEBACK_LAYER_TABLE;
        u32 layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + AEBACK_PACKAGE), 0x10, 1);
        g_w32(ctx, tbl, layer);
        layer = guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + AEBACK_PACKAGE), 0x12, 1);
        const u32 flag = g_u32(ctx, G_GAME_FONT_SINGLE_BYTE_OK);
        g_w32(ctx, tbl + 4, layer);
        if (flag == 0) guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, layer + AELAYER_EMBEDDED);
        else guest_call(ctx, PSO3_CardObjFlags_Set20_8024F244, g_u32(ctx, tbl) + AELAYER_EMBEDDED);
    }
    if (g_u32(ctx, self + AEBACK_FLAGS) & 4) guest_call(ctx, PSO3_TAeLayer_Create, g_u32(ctx, self + AEBACK_PACKAGE), 6, 0x10);
done:
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* TObjFlyCom: two scroll values and the stack scratch. */
enum {
    FLYCOM_SCROLL_A = 0xAC,    /* f32 scroll of motion 0 */
    FLYCOM_SCROLL_B = 0xB0,    /* f32 scroll of motion 1 */
    STK_FLYCOM_CVT = 0x08,     /* f64 int-to-double scratch */
};

/* NjObject fields (named in readability round 3). */
enum {
    NJOBJ_CHILD = 0x2C,   /* first child object */
    NJOBJ_SIBLING = 0x30,   /* next sibling object */
};

/** 80311610 PSO3_TObjFlyCom_Update (83 instructions). Re-shifts the UI vertices when the stored value changed, then advances the two
 * scroll values at +0xAC / +0xB0 and wraps them by the motion lengths. */
void port_TObjFlyCom_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    g_w32(ctx, sp + 0x1C, saved_r31);
    ctx->gpr[31] = self;
    /* when the figure tick changed, shift the UI vertices of the two models */
    if (guest_call(ctx, PSO3_TObjFlyCom_IsField84Zero, self) != 0) {
        const s32 last = g_s32(ctx, G_FLYCOM_LAST_FIGURE_TICK);
        const u32 now = g_u32(ctx, G_GAME_FIGURE_TICK);
        if (last != (s32)now) {
            g_w32(ctx, G_FLYCOM_LAST_FIGURE_TICK, now);
            u32 r3 = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_FLYCOM_BINMODEL), 0);
            r3 = g_u32(ctx, r3 + NJOBJ_CHILD);
            r3 = g_u32(ctx, r3 + NJOBJ_SIBLING);
            r3 = g_u32(ctx, r3 + 4);
            guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, r3, 0xFFFFFFFFu, 1, 3, 1);
            r3 = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_FLYCOM_BINMODEL), 0);
            r3 = g_u32(ctx, r3 + NJOBJ_CHILD);
            r3 = g_u32(ctx, r3 + NJOBJ_SIBLING);
            r3 = g_u32(ctx, r3 + NJOBJ_SIBLING);
            r3 = g_u32(ctx, r3 + 4);
            guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, r3, 1, 1, 3, 1);
        }
    }
    /* advance both scroll values by one step and wrap them by the length of their motion */
    for (unsigned k = 0; k < 2; k++) {
        const u32 off = k ? FLYCOM_SCROLL_B : FLYCOM_SCROLL_A;
        const u32 motion = guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, G_FLYCOM_BINMODEL), k);
        const u32 len = g_u32(ctx, motion + 4);
        double f1 = g_f32(ctx, self + off);
        double f0 = (float)(f1 + (double)g_f32(ctx, FLYCOM_SCROLL_STEP));
        const double bias = read_f64(ctx, BIAS_FLYCOM);
        g_w32(ctx, sp + STK_FLYCOM_CVT + 4, len);
        g_w32(ctx, sp + STK_FLYCOM_CVT, 0x43300000u);
        f1 = read_f64(ctx, sp + STK_FLYCOM_CVT);
        write_f32(ctx, self + off, f0);
        f1 = (float)(f1 - bias);
        set_fpr(ctx, 1, f1);
        f0 = g_f32(ctx, self + off);
        if (f0 >= f1) {
            f0 = (float)(f0 - f1);
            write_f32(ctx, self + off, f0);
        }
        ctx->gpr[3] = 0x80430000u; /* lis -0x7fbd */
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}
