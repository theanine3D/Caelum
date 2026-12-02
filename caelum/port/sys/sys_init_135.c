/* Hot-function batch135 (2026-11-28 recordings audit): next 50 functions of the list (earlier-audit leftovers first, by calls) (pso_ep3_ports_batch135.md). */
#include "port.h"

static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* TObject base layout. */
enum { OBJ_VTABLE = 0x18 };      /* u32 -> the vtable */

/* TTecZondeEff / TTecGiZondeEff (the Zonde lightning effect): a line of points from a start along a direction. */
enum {
    ZONDE_START = 0x1C,          /* vec3: the line start (y at +4, z at +8) */
    ZONDE_DIR = 0x28,            /* vec3: the line direction (y at +4, z at +8) */
    ZONDE_LENGTH = 0x34,         /* f32: line length (TTecZondeEff) */
    ZONDE_POINT_COUNT = 0x38,    /* s32: number of points (13 for TTecZondeEff) */
    ZONDE_BASE_POINTS = 0x3C,         /* vec3[count], 0xC bytes each (TTecZondeEff) */
    ZONDE_GI_PARTICLE_ID = 0x3C, /* u32: the particle id (TTecGiZondeEff only) */
    ZONDE_OFFSET_DIRS = 0x174,   /* vec3[count]: the random unit vectors JitterPoints makes */
    ZONDE_POINT_SCALES = 0x210,        /* f32[count]: random widths, both ends pinned to 0 */
    ZONDE_SCREEN_SCALE = 0x244,  /* f32: the f2 argument of the ctor (factor on the projected point scale) */
    ZONDE_AGE = 0x248,           /* s32: frames since the effect started */
    ZONDE_COLOUR_TIMER = 0x24C,  /* u32: colour of the strip; also the fade timer */
    ZONDE_TABLE_INDEX = 0x250,   /* u32: row of the render-info table */
    ZONDE_TIMER_STEP = 0x254,    /* u32: amount subtracted from the timer each frame */
    ZONDE_FADE_START_AGE = 0x258, /* s32: age after which the timer runs down */
    ZONDE_VISIBLE = 0x25E        /* s16: non-zero when the effect is drawn */
};
#define ZONDE_VTABLE_GI G_ZONDE_VTABLE_GI   /* the vtable the TTecGiZondeEff ctor / TTimerDeleteC dtor store */
#define ZONDE_WIDTH_SCALE_OFFSET 0x62FCu    /* CONST_POOL_BELOW: f32 8.0, scale of the random widths */
#define ZONDE_WIDTH_END_OFFSET 0x6310u      /* CONST_POOL_BELOW: f32 0.0, the width pinned at both ends */
#define ZONDE_PARTICLE_ID 0x1F0             /* particle created at each point */
#define ZONDE_POINTS_DEFAULT 0xD            /* 13 points */

/* Int-to-float conversion through the "magic double": hi word 0x43300000 + the int with its sign bit flipped,
 * minus the double 0x4330000080000000. */
#define INT2FLOAT_HI 0x43300000u
#define INT2FLOAT_SIGN 0x80000000u
#define INT2FLOAT_BIAS_A G_INT2FLOAT_BIAS_A    /* f64 0x4330000080000000 (2^52 + 2^31) */
#define INT2FLOAT_BIAS_B G_INT2FLOAT_BIAS_B    /* the same constant, a second copy */

/* Window / menu objects. */
#define VTABLE_VALUE_ANIMATOR G_VTABLE_VALUE_ANIMATOR   /* TValueAnimator / Vt8045b2b8 vtable */
#define WINDOW_MESETA_BASE_ARG G_WINDOW_MESETA_BASE_ARG  /* base-ctor argument of TWindowMeseta (f32 314.0 there) */
enum {
    VANIM_VALUE = 0x24,          /* s32: the value converted to floats */
    VANIM_FLOAT_B = 0x28, VANIM_FLOAT_A = 0x2C, VANIM_CONST = 0x30
};
enum {
    MESETA_ARG5 = 0x68,          /* the ctor's r5 */
    MESETA_AMOUNT = 0x6C,        /* the Meseta amount */
    MESETA_SIZE_OFFSET = 0x4C,   /* f32 read for the clamp */
    MESETA_CLAMPED = 0x64        /* f32 result of Float_Clamp */
};
#define MESETA_CLAMP_SUB_OFFSET 0x5BE4u     /* CONST_POOL_BELOW: f32 16.0 */
#define MESETA_WINDOW_SIZE 0x70             /* object size */
#define MESETA_TEXT_GROUP 0x1AC
#define MESETA_WIDGET_POS 0x28

enum {
    GAMEEND_STATE = 0x1C, GAMEEND_PARENT = 0x20, GAMEEND_POPUP = 0x28
};
#define GAMEEND_POPUP_WIDGET_POS 0x17
#define GAMEEND_STATE_FINAL_CONFIRM 6
#define GAMEEND_POPUP_FLOAT_OFFSET 0x59C0u  /* CONST_POOL_BELOW: f32 469.0, passed in f1 to Popup_CreateYesNo0 */

/* Serial-number entry (TAdEnterSerialAccessGC). */
#define SERIAL_BUFFER G_SERIAL_BUFFER       /* char[11] serial number */
#define SERIAL_LENGTH 0xB
#define ACCESS_KEY_BUFFER G_ACCESS_KEY_BUFFER   /* char[13] access key */
#define ACCESS_KEY_LENGTH 0xD
#define SAVE_IMAGE_SERIAL_OFFSET 0x6C10u  /* below SaveImage base + 0x20000: the serial string (key at +0x10) */
enum {
    SERIAL_CHILD_A = 0x58, SERIAL_CHILD_B = 0x5C, SERIAL_CHILD_C = 0x60,
    SERIAL_SELECT_CUR = 0x58
};
#define CARD_TRADE_RESULT_SIZE 0x34       /* size of the CardTrade_SaveResult block */
#define SELECT_CUR_SIZE 0x708             /* size of TAdSelectCurGC */
#define SELECT_CUR_ARG_A G_SELECT_CUR_ARG_A      /* the f32 pair (155.0, 231.0) */
#define SELECT_CUR_ARG_B G_SELECT_CUR_ARG_B      /* the f32 pair (330.0, 20.0) */

/* Memory card slot screens (TAdChrSelASlotGC / TAdChrSelBSlotGC) and the multi-save screen. */
enum { CHRSEL_A_STATE = 0x24, CHRSEL_B_STATE = 0x1C, CHRSEL_SLOT_ENTRY = 0x4E8 };
#define MEMCARD_STATUS_NOCARD_A 0xFF81u   /* status + 0x10000: the last status is -127 */
#define MEMCARD_STATUS_NOCARD_B 0xFF83u   /* status + 0x10000: the last status is -125 */

/* TAdDialingGC (the dial-up connection screen). */
enum {
    DIAL_MODE = 0x1C, DIAL_MODEB_STATE = 0x20, DIAL_FRAME = 0x24, DIAL_SIGNAL = 0x30, DIAL_SIGNAL_PREV = 0x68,
    DIAL_STATUS = 0x9C, DIAL_MSG_WINDOW = 0xA8, DIAL_REDRAW = 0xAC, DIAL_TEXT = 0xB0
};
#define DIAL_INSTANCE G_DIAL_INSTANCE   /* u32 -> the one live TAdDialingGC (0 = none) */
#define DIAL_SIZE 0x2B0                     /* object size */



/** 8014899C PSO3_TTimerDeleteC_Dtor (22 instructions). Destructor: sets the vtable, runs TObject_Dtor(self, 0) and frees self when flags (s16) > 0. Returns self. */
void port_TTimerDeleteC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, ZONDE_VTABLE_GI /* lis -0x7fba; addi -0x6360 */);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801489F4 PSO3_TTecGiZondeEff_Ctor (32 instructions). Constructs the Zonde effect object: base TObject ctor (parent in r6), vtable 0x80459CA0, copies two Vec3 (start at +0x1C from arg r4, direction at +0x28 from arg r5), stores the particle id (r7) at +0x3C, clears the point count at +0x38 and creates a particle at +0x1C. Returns self. */
void port_TTecGiZondeEff_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6], arg7 = ctx->gpr[7];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    /* Base ctor, vtable, then the start and direction vectors and the particle id. */
    ctx->gpr[29] = arg4;
    ctx->gpr[28] = self;
    ctx->gpr[30] = arg5;
    ctx->gpr[31] = arg7;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg6);                   /* PSO3_TObject_Ctor(self, parent) */
    g_w32(ctx, self + OBJ_VTABLE, ZONDE_VTABLE_GI /* lis -0x7fba; addi -0x6360 */);   /* vtable */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ZONDE_START, arg4);            /* Vec3_Copy: start */
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ZONDE_DIR, arg5);            /* Vec3_Copy: direction */
    g_w32(ctx, self + ZONDE_GI_PARTICLE_ID, arg7);
    g_w32(ctx, self + ZONDE_POINT_COUNT, 0);                                 /* point count */
    guest_call(ctx, PSO3_Particle_CreateWithArg, self + ZONDE_START, g_u32(ctx, self + ZONDE_GI_PARTICLE_ID), 0x40);   /* Particle_CreateWithArg */
    ctx->gpr[3] = self;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80148FAC PSO3_fabsf_ThunkA (39 instructions). Looks at |x|, |y|, |z| of the vector at self+0x28 and returns
 *  the index (0, 1 or 2) of the largest component (ties and the smallest case give 2). Argument: r3 = object. */
void port_fabsf_ThunkA(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const double old30f = ctx->fpr[30], old30p = ctx->ps1[30];
    const double old31f = ctx->fpr[31], old31p = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    port_save_fpr(ctx, sp + 0x20, 31);
    port_save_fpr(ctx, sp + 0x10, 30);
    g_w32(ctx, sp + 0x0C, ctx->gpr[31]);
    ctx->gpr[31] = self;
    set_fpr(ctx, 1, g_f32(ctx, self + ZONDE_DIR));
    guest_call(ctx, PSO3_fabsf_80013FE8);
    set_fpr(ctx, 30, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + ZONDE_DIR + 4));
    guest_call(ctx, PSO3_fabsf_80013FE8);
    set_fpr(ctx, 31, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + ZONDE_DIR + 8));
    guest_call(ctx, PSO3_fabsf_80013FE8);
    const double ax = ctx->fpr[30], ay = ctx->fpr[31], az = ctx->fpr[1];
    if (ax > ay) ctx->gpr[3] = (ax > az) ? 0 : 2;       /* fcmpo + ble: "not greater" is also true for NaN */
    else         ctx->gpr[3] = (ay > az) ? 1 : 2;
    /* psq_l / lfd restore of f30/f31: ps0 from the double, ps1 from the single saved by psq_st */
    ctx->fpr[31] = old31f; ctx->ps1[31] = (double)(float)old31p;
    ctx->fpr[30] = old30f; ctx->ps1[30] = (double)(float)old30p;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80149048 PSO3_TTecZondeEff_JitterPoints (48 instructions). Fills the effect's 0x174 point array (n = [self+0x38] entries of
 *  3 floats) with random unit vectors scaled around the effect's axis (Nj_RandUnitVectorSigned, axis class from
 *  fabsf_ThunkA), then fills the float table at self+0x210 with random values times a constant and pins both ends
 *  of it to a second constant. Arg: r3 = effect. */
void port_TTecZondeEff_JitterPoints(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const double oldF31 = ctx->fpr[31], oldP31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    ctx->gpr[28] = self;
    /* Step 1: one random unit vector per point, built around the dominant axis. */
    const u32 axis = guest_call(ctx, PSO3_fabsf_ThunkA, self);          /* PSO3_fabsf_ThunkA: dominant axis of the vector at +0x28 */
    ctx->gpr[31] = axis;
    ctx->gpr[30] = self + ZONDE_OFFSET_DIRS;
    ctx->gpr[29] = 0;
    while ((s32)ctx->gpr[29] < g_s32(ctx, self + ZONDE_POINT_COUNT)) {
        guest_call(ctx, PSO3_Nj_RandUnitVectorSigned, self, axis, ctx->gpr[30]);  /* PSO3_Nj_RandUnitVectorSigned(self, axis, &points[i]) */
        ctx->gpr[29]++;
        ctx->gpr[30] += 0xC;
    }
    /* Step 2: widths for the inner points (random * 8.0); the two end widths are set to 0.0 below. */
    set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - ZONDE_WIDTH_SCALE_OFFSET));
    ctx->gpr[30] = 1;
    ctx->gpr[31] = 4;
    while (1) {
        ctx->gpr[3] = g_u32(ctx, self + ZONDE_POINT_COUNT);
        if (!((s32)ctx->gpr[30] < (s32)(ctx->gpr[3] - 1))) break;
        guest_call(ctx, PSO3_Rand_SignedRange);
        set_fpr(ctx, 0, (float)(ctx->fpr[31] * ctx->fpr[1]));
        write_f32(ctx, self + ctx->gpr[31] + ZONDE_POINT_SCALES, ctx->fpr[0]);
        ctx->gpr[30]++;
        ctx->gpr[31] += 4;
    }
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - ZONDE_WIDTH_END_OFFSET));
    write_f32(ctx, self + ZONDE_POINT_SCALES, ctx->fpr[0]);
    const u32 count = g_u32(ctx, self + ZONDE_POINT_COUNT);
    ctx->gpr[3] = self + (count << 2);
    write_f32(ctx, ctx->gpr[3] + ZONDE_POINT_SCALES - 4, ctx->fpr[0]);
    ctx->fpr[31] = oldF31; ctx->ps1[31] = oldP31;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 80149108 PSO3_TTecZondeEff_InitLinePoints (82 instructions). Fills the effect's point array (12 bytes per point from +0x3C, count at +0x38)
 *  with points evenly spaced from start (+0x1C) along direction (+0x28) scaled by length (+0x34): p[i] = start + dir * (len * i / (count - 1)),
 *  and (unless split screen is active) creates a particle (id 0x1F0) at each point. */
void port_TTecZondeEff_InitLinePoints(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    double oldf[32], oldp[32];
    for (unsigned r = 25; r <= 31; r++) { oldf[r] = ctx->fpr[r]; oldp[r] = ctx->ps1[r]; }
    const u32 sp = port_frame_enter(ctx, 0xA0);
    /* f30,f29,f28 = start x,y,z; f27,f26,f25 = direction x,y,z; f31 = int-to-float bias double */
    set_fpr(ctx, 30, g_f32(ctx, self + ZONDE_START));
    set_fpr(ctx, 29, g_f32(ctx, self + ZONDE_START + 4));
    ctx->gpr[27] = self;
    set_fpr(ctx, 28, g_f32(ctx, self + ZONDE_START + 8));
    ctx->gpr[28] = 0;
    set_fpr(ctx, 27, g_f32(ctx, self + ZONDE_DIR));
    ctx->gpr[31] = 0;
    set_fpr(ctx, 26, g_f32(ctx, self + ZONDE_DIR + 4));
    ctx->gpr[30] = INT2FLOAT_HI;
    set_fpr(ctx, 25, g_f32(ctx, self + ZONDE_DIR + 8));
    ctx->fpr[31] = ctx->ps1[31] = read_f64(ctx, INT2FLOAT_BIAS_A /* lis -0x7fc1; lfd 0x2308 */);
    const double bias = ctx->fpr[31];
    /* One point per iteration: p = start + dir * (length * i / (count - 1)); then a particle at it. */
    u32 index = 0, offset = 0;
    u32 count = 0;
    for (;;) {
        count = g_u32(ctx, self + ZONDE_POINT_COUNT);
        ctx->gpr[4] = count;
        if (!((s32)index < (s32)count)) break;
        const u32 point = self + offset;
        ctx->gpr[29] = point;
        ctx->gpr[28] = index;
        ctx->gpr[31] = offset;
        const u32 w0 = index ^ INT2FLOAT_SIGN, w1 = (count - 1) ^ INT2FLOAT_SIGN;
        ctx->gpr[3] = w0;
        ctx->gpr[0] = w1;
        g_w32(ctx, sp + 0xC, w0);
        g_w32(ctx, sp + 8, INT2FLOAT_HI);
        set_fpr(ctx, 2, g_f32(ctx, self + ZONDE_LENGTH));
        g_w32(ctx, sp + 0x14, w1);
        g_w32(ctx, sp + 0x10, INT2FLOAT_HI);
        float fi = (float)(read_f64(ctx, sp + 8) - bias);          /* (float)index */
        set_fpr(ctx, 1, fi);
        float fl = (float)(ctx->fpr[2] * ctx->fpr[1]);           /* length * index */
        set_fpr(ctx, 1, fl);
        float fc = (float)(read_f64(ctx, sp + 0x10) - bias);       /* (float)(count - 1) */
        set_fpr(ctx, 0, fc);
        set_fpr(ctx, 0, (float)(ctx->fpr[1] / ctx->fpr[0]));      /* t */
        fmadds_to_fpr(ctx, 2, 27, 0, 30);
        fmadds_to_fpr(ctx, 1, 26, 0, 29);
        fmadds_to_fpr(ctx, 0, 25, 0, 28);
        write_f32(ctx, point + ZONDE_BASE_POINTS, ctx->fpr[2]);
        write_f32(ctx, point + ZONDE_BASE_POINTS + 4, ctx->fpr[1]);
        write_f32(ctx, point + ZONDE_BASE_POINTS + 8, ctx->fpr[0]);
        if (guest_call(ctx, PSO3_SplitScreen_IsActive_800C64F0) == 0) {
            guest_call(ctx, PSO3_Particle_Create_800348C4, point + ZONDE_BASE_POINTS, ZONDE_PARTICLE_ID);
        }
        index++;
        offset += 0xC /* sizeof(vec3) */;
    }
    for (unsigned r = 25; r <= 31; r++) { ctx->fpr[r] = oldf[r]; ctx->ps1[r] = (double)(float)oldp[r]; }
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0xA0);
    (void)sp;
}

/** 801494D0 PSO3_TTecZondeEff_Dtor (22 instructions). Destructor: if self is not null, sets the vtable 0x80459CB8, runs the TObject dtor (flag 0) and frees the object when the delete flag (r4, signed 16 bit) is positive. Returns self. */
void port_TTecZondeEff_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TTecZondeEff);
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);                  /* PSO3_TObject_Dtor(self, 0) */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80149528 PSO3_TTecZondeEff_Ctor (51 instructions). Constructs the Zonde (Tec) effect: base TObject ctor, vtable, copies two
 *  vectors (r5 -> +0x1C, r6 -> +0x28), stores f1 at +0x34, f2 at +0x244, r7/r8 at +0x254/+0x258, sets 13 points, builds and jitters
 *  the line points. Args: r3 = self, r4 = parent, r5/r6 = vectors, r7/r8 = values, f1/f2 = floats. Returns self. */
void port_TTecZondeEff_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], parent = ctx->gpr[4], vecA = ctx->gpr[5], vecB = ctx->gpr[6], v7 = ctx->gpr[7], v8 = ctx->gpr[8];
    const double f1 = ctx->fpr[1], f2 = ctx->fpr[2];
    const u32 old27 = ctx->gpr[27], old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const double oldF30 = ctx->fpr[30], oldF31 = ctx->fpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    (void)sp;
    ctx->fpr[31] = f2;
    ctx->fpr[30] = f1;
    ctx->gpr[27] = self; ctx->gpr[28] = vecA; ctx->gpr[29] = vecB; ctx->gpr[30] = v7; ctx->gpr[31] = v8;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, parent);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TTecZondeEff);
    g_w32(ctx, self, g_u32(ctx, G_TTECZONDEEFF_CLASS_NAME_PTR));
    write_f32(ctx, self + ZONDE_SCREEN_SCALE, f2);
    g_w32(ctx, self + ZONDE_TIMER_STEP, v7);
    g_w32(ctx, self + ZONDE_FADE_START_AGE, v8);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ZONDE_START, vecA);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + ZONDE_DIR, vecB);
    write_f32(ctx, self + ZONDE_LENGTH, f1);
    g_w32(ctx, self + ZONDE_TABLE_INDEX, 0);
    g_w16(ctx, self + 0x25C, 0);
    g_w32(ctx, self + ZONDE_POINT_COUNT, ZONDE_POINTS_DEFAULT);
    guest_call(ctx, PSO3_TTecZondeEff_InitLinePoints, self);
    guest_call(ctx, PSO3_TTecZondeEff_JitterPoints, self);
    g_w32(ctx, self + ZONDE_AGE, 0);
    g_w32(ctx, self + ZONDE_COLOUR_TIMER, 0xFF000000u);
    g_w16(ctx, self + ZONDE_VISIBLE, 0);
    ctx->gpr[3] = self;
    ctx->gpr[27] = old27; ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    ctx->fpr[30] = oldF30; ctx->fpr[31] = oldF31;
    port_frame_leave(ctx, 0x30);
}

/** 8014A66C PSO3_Copy77E0To77DC_A (12 instructions). Calls Copy77E0To77DC (copies the small-data word -0x77E0 to -0x77DC),
 *  then sets -0x77E0 = 12 and -0x4FF0 = 1. Returns 12. */
void port_Copy77E0To77DC_A(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Copy77E0To77DC);
    ctx->gpr[3] = 0xC;
    g_w32(ctx, G_SESSION_MODE, 0xC);
    g_w32(ctx, G_SESSION_STATE, 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014B088 PSO3_Copy77E0To77DC_E (12 instructions). Copies the global at -0x77E0(r13) to -0x77DC(r13), then
 *  sets -0x77E0(r13) = 0x1F and -0x4FF0(r13) = 1. Returns 0x1F in r3. */
void port_Copy77E0To77DC_E(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Copy77E0To77DC);
    ctx->gpr[3] = 0x1F;
    ctx->gpr[0] = 1;
    g_w32(ctx, G_SESSION_MODE, 0x1F);
    g_w32(ctx, G_SESSION_STATE, 1);
    port_frame_leave(ctx, 0x10);
}

/** 8014D9C4 PSO3_SysInit_14d98c_Term (8 instructions). Term hook: calls PSO3_EnvSound_Reset. */
void port_SysInit_14d98c_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_EnvSound_Reset);
    port_frame_leave(ctx, 0x10);
}

/** 80156FB8 PSO3_SysInit_ShortCut_Term (15 instructions). Term hook: marks the shortcut UI object ([r13-0x4FC8]) for deletion
 *  and clears the pointer, then terminates the window sub-heap and runs the no-op stub. */
void port_SysInit_ShortCut_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* Delete the shortcut UI object, if there is one, and clear its slot. */
    const u32 object = g_u32(ctx, G_WINCTRL_INSTANCE);
    ctx->gpr[3] = object;
    if (object) {
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, object);
        g_w32(ctx, G_WINCTRL_INSTANCE, 0);
    }
    guest_call(ctx, PSO3_SysInit_WinSubHeap_Term);                                   /* PSO3_SysInit_WinSubHeap_Term (r3 passes through) */
    guest_call(ctx, PSO3_Stub_Nop_BE);
    port_frame_leave(ctx, 0x10);
}

/** 801611F0 PSO3_TValueAnimator_Dtor (22 instructions). r3 = object, r4 = delete flag. Sets the vtable
 *  (0x8045B2B8 (lis/addi)), runs the TNumberWidget destructor, frees the object when the
 *  flag is positive as an s16. Returns the object. */
void port_TValueAnimator_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + 8 /* vtable (not at +0x18 here) */, VTABLE_VALUE_ANIMATOR);              /* lis -0x7fba; addi -0x4d48 */
        guest_call(ctx, PSO3_TNumberWidget_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 80161248 PSO3_Vt8045b2b8_Ctor (34 instructions). Runs the base ctor (Vt8045b2a0), sets the vtable 0x8045B2B8 and converts the
 *  signed int at +0x24 to float into +0x2C and +0x28 (through the 0x43300000 magic double), +0x30 = constant. Returns self. */
void port_Vt8045b2b8_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Vt8045b2a0_Ctor, self);
    g_w32(ctx, sp + 8, INT2FLOAT_HI);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x5E30));
    g_w32(ctx, self + 8 /* vtable (not at +0x18 here) */, VTABLE_VALUE_ANIMATOR /* lis -0x7fba; addi -0x4d48 */);
    set_fpr(ctx, 2, read_f64(ctx, INT2FLOAT_BIAS_B /* lis -0x7fc1; lfd 0x3038 */));
    ctx->gpr[3] = self;
    ctx->gpr[4] = g_u32(ctx, self + VANIM_VALUE) ^ INT2FLOAT_SIGN;
    g_w32(ctx, sp + 0x10, INT2FLOAT_HI);
    g_w32(ctx, sp + 0xC, ctx->gpr[4]);
    set_fpr(ctx, 1, (float)(read_f64(ctx, sp + 8) - ctx->fpr[2]));
    write_f32(ctx, self + VANIM_FLOAT_A, ctx->fpr[1]);
    ctx->gpr[0] = g_u32(ctx, self + VANIM_VALUE) ^ INT2FLOAT_SIGN;
    g_w32(ctx, sp + 0x14, ctx->gpr[0]);
    set_fpr(ctx, 1, (float)(read_f64(ctx, sp + 0x10) - ctx->fpr[2]));
    write_f32(ctx, self + VANIM_FLOAT_B, ctx->fpr[1]);
    write_f32(ctx, self + VANIM_CONST, ctx->fpr[0]);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8016F720 PSO3_TWindowMeseta_Dtor (22 instructions). If self is non-null: sets the Meseta window vtable, runs the
 *  TWindowEntryBase dtor (not freeing), and frees self when (s16)r4 > 0. Returns self. */
void port_TWindowMeseta_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowMeseta);
        guest_call(ctx, PSO3_TWindowEntryBase_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8016F778 PSO3_TWindowMeseta_Ctor (61 instructions). Builds the Meseta window: base ctor, vtable and
 *  field setup, then sets the texts and the Meseta amount on its three entries. Returns self. */
void port_TWindowMeseta_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4], arg5 = ctx->gpr[5], arg6 = ctx->gpr[6];
    const u32 old28 = ctx->gpr[28], old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[30] = arg5;
    ctx->gpr[29] = arg6;
    ctx->gpr[28] = self;
    /* r4 = 0x8045BCA4 (lis -0x7fba; addi -0x435c), r5 = extsh(arg5), r6 = original r4 */
    guest_call(ctx, PSO3_TWindowEntryBase_Ctor, self, WINDOW_MESETA_BASE_ARG, (u32)(s32)(s16)arg5, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TWindowMeseta);
    g_w32(ctx, self, g_u32(ctx, G_TWINDOWMESETA_CLASS_NAME_PTR));
    g_w32(ctx, self + MESETA_ARG5, arg5);
    const u32 meseta = guest_call(ctx, PSO3_TWindowMeseta_CallHelper316324, self);
    g_w32(ctx, self + MESETA_AMOUNT, meseta);
    const u32 entry0 = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 0);
    ctx->gpr[31] = entry0;
    const u32 entry1 = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 1);
    ctx->gpr[30] = entry1;
    const u32 entry2 = guest_call(ctx, PSO3_TWindowBase_GetEntry, self, 2);
    ctx->gpr[31] = entry2;
    guest_call(ctx, PSO3_WEntry_SetText, entry0, arg6, 0);
    guest_call(ctx, PSO3_Object_SetFloatsFromInt, entry1, g_u32(ctx, self + MESETA_AMOUNT));
    const u32 quest = guest_call(ctx, PSO3_QuestList_GetEntry, 0);
    guest_call(ctx, PSO3_WEntry_SetText, entry2, quest, 0);
    set_fpr(ctx, 1, (float)((double)g_f32(ctx, self + MESETA_SIZE_OFFSET) - (double)g_f32(ctx, GUEST_R2 - MESETA_CLAMP_SUB_OFFSET)));
    guest_call(ctx, PSO3_Float_Clamp);
    write_f32(ctx, self + MESETA_CLAMPED, ctx->fpr[1]);
    ctx->gpr[3] = self;
    ctx->gpr[28] = old28; ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 8016F86C PSO3_TWindowMeseta_Create (26 instructions). Allocates 0x70 bytes; when that worked builds the Meseta window with
 *  text group 0x1AC and widget position 0x28. Arg r3 = value for the ctor (r5). Returns the window or 0. */
void port_TWindowMeseta_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 old29 = ctx->gpr[29], old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    ctx->gpr[29] = arg;
    u32 window = guest_call(ctx, PSO3_Heap_Alloc_80134514, MESETA_WINDOW_SIZE);
    ctx->gpr[30] = window;
    if (window) {
        const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, MESETA_TEXT_GROUP);
        ctx->gpr[31] = text;
        const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, MESETA_WIDGET_POS);
        window = guest_call(ctx, PSO3_TWindowMeseta_Ctor, window, pos, arg, text);
        ctx->gpr[30] = window;
    }
    ctx->gpr[3] = window;
    ctx->gpr[29] = old29; ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x20);
}

/** 80179040 PSO3_TWindowSubGameEnd_DoQuitGame (25 instructions). Quit: in the battle scene 0xE (flag
 *  -0x440C(r13) == 1) reload identity/cards and request scene 7; otherwise write all saves, set the exit
 *  reason (0x1A from scene 0xF, else 9) and request scene 0x12. */
void port_TWindowSubGameEnd_DoQuitGame(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* Battle scene: back to the card setup (scene 7) after reloading the identity and cards. */
    if (guest_call(ctx, PSO3_Battle_IsScene0EAnd440CIs1) != 0) {
        guest_call(ctx, PSO3_SaveSystem_LoadCurrentIdentityAndCards);
        guest_call(ctx, PSO3_Scene_Request_8000EA98, 7);
    } else {
        /* Normal quit: write every save, pick the exit reason, request scene 0x12. */
        guest_call(ctx, PSO3_Save_WriteAll);
        if (guest_call(ctx, PSO3_Scene_GetCurrent_8000E9C8) == 0xF) guest_call(ctx, PSO3_ExitReason_Set, 0x1A);
        else guest_call(ctx, PSO3_ExitReason_Set, 9);
        guest_call(ctx, PSO3_Scene_Request_8000EA98, 0x12);
    }
    port_frame_leave(ctx, 0x10);
}

/** 801790A4 PSO3_TWindowSubGameEnd_ShowFinalConfirmPopup (46 instructions). Builds the final yes/no confirmation popup (text 0x70 when the mode word is 4, else 0x6F), replacing an existing one at +0x28, and sets state +0x1C = 6. */
void port_TWindowSubGameEnd_ShowFinalConfirmPopup(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, g_u32(ctx, G_STORY_MODE_WORD_EZ) == 4 ? 0x70 : 0x6F);
    ctx->gpr[31] = text;
    const u32 oldPopup = g_u32(ctx, self + GAMEEND_POPUP);
    if (oldPopup) {
        guest_call(ctx, PSO3_UIObject_DeleteWrap, oldPopup);
        g_w32(ctx, self + GAMEEND_POPUP, 0);
    }
    g_w32(ctx, self + GAMEEND_POPUP, guest_call(ctx, PSO3_TWindowMessageYesNo_Create, self, g_u32(ctx, self + GAMEEND_PARENT)));
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, GAMEEND_POPUP_WIDGET_POS);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - GAMEEND_POPUP_FLOAT_OFFSET));
    guest_call(ctx, PSO3_Popup_CreateYesNo0, g_u32(ctx, self + GAMEEND_POPUP), text, pos);
    guest_call(ctx, PSO3_TWindowSub_SetMenuCursor, g_u32(ctx, self + GAMEEND_POPUP), 1);
    g_w32(ctx, self + GAMEEND_STATE, GAMEEND_STATE_FINAL_CONFIRM);
    guest_call(ctx, PSO3_WindowRef_SetFlag10, g_u32(ctx, self + GAMEEND_POPUP));
    guest_call(ctx, PSO3_TWindowSub_SetBothFlag19, g_u32(ctx, self + GAMEEND_POPUP));
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 8017DD9C PSO3_TWindowSubSymbolChat_CreateFaceMenu (24 instructions). Creates the symbol-chat face menu window (text 0xCC, widget 0x81, 6 rows), flags it and fills it. Returns the menu. */
void port_TWindowSubSymbolChat_CreateFaceMenu(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    const u32 text = guest_call(ctx, PSO3_Text_GetGroup2, 0xCC);
    ctx->gpr[31] = text;
    const u32 pos = guest_call(ctx, PSO3_UiLayout_GetWidgetPos, 0x81);
    const u32 menu = guest_call(ctx, PSO3_TWindowMenu_CreateWithScroll_Thunk, pos, 6, text);
    ctx->gpr[31] = menu;
    guest_call(ctx, PSO3_TWindow_SetFlag30Bit19, menu);
    guest_call(ctx, PSO3_TWindowSubSymbolChat_FillFaceMenu, self, menu);
    ctx->gpr[3] = menu;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801903E4 PSO3_SysInit_Nop7_Term (8 instructions). Calls the empty PSO3_SysInit_Nop7_Init. */
void port_SysInit_Nop7_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_SysInit_Nop7_Init);
    port_frame_leave(ctx, 0x10);
}

/** 80195A54 PSO3_PlyMotionData_FreeDir (13 instructions). Deletes the global motion-data directory block (r13-0x4DFC) if set and clears the pointer. */
void port_PlyMotionData_FreeDir(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 dir = g_u32(ctx, G_PLYMOTIONDATA_DIR_BUF);
    ctx->gpr[3] = dir;
    if (dir) {
        guest_call(ctx, PSO3_OperatorDelete_800A546C, dir);
        g_w32(ctx, G_PLYMOTIONDATA_DIR_BUF, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8019A878 PSO3_Texture_ReleaseAndFree6 (15 instructions). If the texture pointer at -0x4DB0(r13) is set,
 *  release it, free it and clear the pointer. */
void port_Texture_ReleaseAndFree6(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 tex = g_u32(ctx, SMALL_DATA(-0x4DB0));
    ctx->gpr[3] = tex;
    if (tex != 0) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, tex);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, SMALL_DATA(-0x4DB0)));
        g_w32(ctx, SMALL_DATA(-0x4DB0), 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 8019D878 PSO3_SysInit_PadAssign_Term (8 instructions). Just calls PSO3_CardBattle_InitObjects. */
void port_SysInit_PadAssign_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_CardBattle_InitObjects);
    port_frame_leave(ctx, 0x10);
}

/** 8019EC54 PSO3_TableScale_DivMod4 (23 instructions). r3 = argument passed through unchanged to
 *  PSO3_Table80466b38_GetClamped, r4/r5 = out pointers. With c = GetClamped(r3): *r4 = sign bit of
 *  ((c^3)>>1) - ((c^3)&c) (the original's bit trick, kept as is), *r5 = c > 3 ? c - 4 : c. Returns the new c. */
void port_TableScale_DivMod4(CPUState* ctx) {
    const u32 out1 = ctx->gpr[4], out2 = ctx->gpr[5];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = out1;
    ctx->gpr[31] = out2;
    u32 value = guest_call(ctx, PSO3_Table80466b38_GetClamped);           /* r3 passes through unchanged */
    const u32 x = value ^ 3u;                            /* li r0,3; xor */
    const u32 half = (u32)((s32)x >> 1);                 /* srawi r4,r0,1 */
    const u32 diff = half - (x & value);                 /* and r0,r0,r3; subf r0,r0,r4 */
    ctx->gpr[4] = half;
    ctx->gpr[0] = diff >> 31;
    g_w32(ctx, out1, diff >> 31);
    if ((s32)value > 3) value -= 4;
    ctx->gpr[3] = value;
    g_w32(ctx, out2, value);
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801A1C0C PSO3_SysInit_Slots2x1f0_Term (8 instructions). Term hook: calls PSO3_Slots2x1f0_Reset. */
void port_SysInit_Slots2x1f0_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Slots2x1f0_Reset);
    port_frame_leave(ctx, 0x10);
}

/** 801A57AC PSO3_TAdChrSel_GetSlotEntryViaThunk (12 instructions). Stores GetSlotEntry(self) at self+0x4E8. */
void port_TAdChrSel_GetSlotEntryViaThunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    const u32 entry = guest_call(ctx, PSO3_TAdChrSel_GetSlotEntry, self);
    g_w32(ctx, self + CHRSEL_SLOT_ENTRY, entry);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801A97D4 PSO3_TAdMultiSaveGC_CreatePromptWindow (24 instructions). Creates a scaled message window (sizes at 0x80412478 / 0x80412480) and adds one line with text id 0x18 (language 2) in mode 1. Returns the window. */
void port_TAdMultiSaveGC_CreatePromptWindow(CPUState* ctx) {
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 window = guest_call(ctx, PSO3_TWindowMessage_NewScaledSize, G_SAVE_PROMPT_WINDOW_POS /* lis -0x7fbf; addi 0x2478 */, G_SAVE_PROMPT_WINDOW_SIZE /* lis -0x7fbf; addi 0x2480 */);
    ctx->gpr[31] = window;
    const u32 text = guest_call(ctx, PSO3_Text_GetString_8008DBDC, 0x18, 2);
    guest_call(ctx, PSO3_TWindow_AddLine, window, text, 1);
    ctx->gpr[3] = window;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801A9BD8 PSO3_TAdMultiSaveGC_Dtor (53 instructions). Destructor: sets the vtable, marks the child objects at +0x20, +0x24, +0x2C, +0x28, +0x30 for deletion (clearing each slot), runs TObject_Dtor(self, 0), frees self when flags (s16) > 0. Returns self. */
void port_TAdMultiSaveGC_Dtor(CPUState* ctx) {
    static const u32 slots[5] = { 0x20, 0x24, 0x2C, 0x28, 0x30 };
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdMultiSaveGC);
        for (int i = 0; i < 5; i++) {
            const u32 child = g_u32(ctx, self + slots[i]);
            ctx->gpr[3] = child;
            if (child) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, child);
                g_w32(ctx, self + slots[i], 0);
            }
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801A9CAC PSO3_TAdMultiSaveGC_Ctor (33 instructions). Object ctor, vtable, six zeroed fields; allocates a
 *  0x34-byte block and, if it succeeded, calls PSO3_CardTrade_SaveResult(block, self, 0, 5); then flushes
 *  the slots to the file. Returns self. */
void port_TAdMultiSaveGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdMultiSaveGC);
    g_w32(ctx, self, g_u32(ctx, G_CLASSNAME_TADMULTISAVEGC));
    for (u32 off = 0x1C; off <= 0x30; off += 4) g_w32(ctx, self + off, 0);
    const u32 block = guest_call(ctx, PSO3_Heap_Alloc_80134514, CARD_TRADE_RESULT_SIZE);
    if (block != 0) guest_call(ctx, PSO3_CardTrade_SaveResult, block, self, 0, 5);
    guest_call(ctx, PSO3_FlushSlotsToFile);
    ctx->gpr[3] = self;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AA500 PSO3_SysInit_MultiRestore_Term (9 instructions). Sets the global at -0x55C4(r13) to 0 (PSO3_Global_Set55c4(0)). */
void port_SysInit_MultiRestore_Term(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Global_Set55c4, 0);
    port_frame_leave(ctx, 0x10);
}

/** 801AD21C PSO3_TAdChrSelASlotGC_WaitWriteResult (23 instructions). When the memory-card operation has finished
 *  (GetOpState == 0) sets the slot state at +0x24 to 0x13 if the last card status is -127, else 0x14. */
void port_TAdChrSelASlotGC_WaitWriteResult(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {
        const u32 status = guest_call(ctx, PSO3_MemCard_GetLastStatus, 0);         /* PSO3_MemCard_GetLastStatus(0) */
        ctx->gpr[0] = status + 0x10000;
        ctx->gpr[0] = ctx->gpr[0] == MEMCARD_STATUS_NOCARD_A ? 0x13 : 0x14;
        g_w32(ctx, self + CHRSEL_A_STATE, ctx->gpr[0]);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AD278 PSO3_TAdChrSelASlotGC_SaveAndWrite1 (14 instructions). Encrypts the save and creates the entry, starts writing the
 *  character file to the memory card, and sets the slot state at +0x24 to 0x12. Host effect: memory-card write. */
void port_TAdChrSelASlotGC_SaveAndWrite1(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Save_EncryptAndCreateEntry, self);                             /* PSO3_Save_EncryptAndCreateEntry (r3 passes through) */
    guest_call(ctx, PSO3_MemCard_WriteCharacterFile);                                   /* PSO3_MemCard_WriteCharacterFile (r3 = previous result) */
    g_w32(ctx, self + CHRSEL_A_STATE, 0x12);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AD2B0 PSO3_TAdChrSelASlotGC_WaitWriteDoneIdle (15 instructions). When the memory-card operation state is 0 (idle), sets self+0x24 = 1. */
void port_TAdChrSelASlotGC_WaitWriteDoneIdle(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {
        ctx->gpr[0] = 1;
        g_w32(ctx, self + CHRSEL_A_STATE, 1);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AE9FC PSO3_TAdChrSelBSlotGC_WaitWriteDone2 (15 instructions). r3 = object. When the memory card has no
 *  operation pending (PSO3_MemCard_GetOpState == 0) sets object+0x1C = 0x1D (next state). */
void port_TAdChrSelBSlotGC_WaitWriteDone2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {
        ctx->gpr[0] = 0x1D;
        g_w32(ctx, self + CHRSEL_B_STATE, 0x1D);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AEA38 PSO3_TAdChrSelBSlotGC_SaveAndWrite2 (14 instructions). Encrypts+creates the save file, quick-writes
 *  the character file, and sets state self+0x1C = 0x1C. */
void port_TAdChrSelBSlotGC_SaveAndWrite2(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SaveFile_EncryptAndCreate);
    guest_call(ctx, PSO3_MemCard_WriteCharacterFileQuick);
    g_w32(ctx, self + CHRSEL_B_STATE, 0x1C);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AEAFC PSO3_TAdChrSelBSlotGC_WaitWriteResult (23 instructions). Once the memory-card operation state is 0,
 *  state self+0x1C = 0x18 if the last card status is -125 (0xFFFFFF83), else 0x19. */
void port_TAdChrSelBSlotGC_WaitWriteResult(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    if (guest_call(ctx, PSO3_MemCard_GetOpState) == 0) {
        const u32 status = guest_call(ctx, PSO3_MemCard_GetLastStatus, 1);
        /* addis r0,r3,1 ; cmplwi r0,0xff83 */
        if (status + 0x10000u == MEMCARD_STATUS_NOCARD_B) g_w32(ctx, self + CHRSEL_B_STATE, 0x18);
        else g_w32(ctx, self + CHRSEL_B_STATE, 0x19);
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801AEB90 PSO3_TAdChrSelBSlotGC_SaveAndWrite0 (14 instructions). Encrypts and creates the save file, starts the quick character-file write, then sets the menu state (+0x1C) to 0x17. */
void port_TAdChrSelBSlotGC_SaveAndWrite0(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_SaveFile_EncryptAndCreate);                               /* PSO3_SaveFile_EncryptAndCreate (no arguments used) */
    guest_call(ctx, PSO3_MemCard_WriteCharacterFileQuick);                               /* PSO3_MemCard_WriteCharacterFileQuick (no arguments used) */
    ctx->gpr[0] = 0x17;
    g_w32(ctx, self + CHRSEL_B_STATE, 0x17);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B14C0 PSO3_TAdEnterSerialAccessGC_ResetInputs (9 instructions). Formats the serial-number decimal string, then stores it with SetSerial (passing the formatter's returned buffer). */
void port_TAdEnterSerialAccessGC_ResetInputs(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    const u32 buf = guest_call(ctx, PSO3_TAdEnterBaseGC_FormatSerialDecimal);
    guest_call(ctx, PSO3_TAdEnterSerialAccessGC_SetSerial, buf);
    port_frame_leave(ctx, 0x10);
}

/** 801B14E4 PSO3_TAdEnterSerialAccessGC_SetAccessKey (20 instructions). Clears the 13-byte access key buffer at
 *  0x80468B9C and copies up to 13 bytes of the string `key` into it. */
void port_TAdEnterSerialAccessGC_SetAccessKey(CPUState* ctx) {
    const u32 key = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = key;
    guest_call(ctx, SDK_memset, ACCESS_KEY_BUFFER /* lis -0x7fb9; addi -0x7464 */, 0, ACCESS_KEY_LENGTH);
    guest_call(ctx, SDK_strncpy, ACCESS_KEY_BUFFER /* lis -0x7fb9; addi -0x7464 */, key, ACCESS_KEY_LENGTH);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B1534 PSO3_TAdEnterSerialAccessGC_SetSerial (20 instructions). Clears the 11-byte serial buffer at 0x80468B90 and copies up to 11 characters of the string in r3 into it. */
void port_TAdEnterSerialAccessGC_SetSerial(CPUState* ctx) {
    const u32 str = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = str;
    guest_call(ctx, SDK_memset, SERIAL_BUFFER /* lis -0x7fb9; addi -0x7470 */, 0, SERIAL_LENGTH);
    guest_call(ctx, SDK_strncpy, SERIAL_BUFFER /* lis -0x7fb9; addi -0x7470 */, str, SERIAL_LENGTH);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B1DD4 PSO3_TAdEnterSerialAccessGC_Dtor (41 instructions). Destructor: if self is not null, sets vtable 0x80468BAC, marks the UI objects at +0x5C, +0x60, +0x58 for deletion (clearing each pointer), runs the TAdEnterBaseGC dtor (flag 0) and frees self when the flag (r4, signed 16 bit) is positive. Returns self. */
void port_TAdEnterSerialAccessGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdEnterSerialAccessGC);
        static const u32 fields[3] = { SERIAL_CHILD_B, SERIAL_CHILD_C, SERIAL_CHILD_A };
        for (int i = 0; i < 3; i++) {
            const u32 obj = g_u32(ctx, self + fields[i]);
            if (obj) {
                guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, obj);
                ctx->gpr[0] = 0;
                g_w32(ctx, self + fields[i], 0);
            }
        }
        guest_call(ctx, PSO3_TAdEnterBaseGC_Dtor, self, 0);                  /* PSO3_TAdEnterBaseGC_Dtor(self, 0) */
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30; ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/* TAdEnterSerialAccessGC fields (named in readability round 3). */
enum {
    SERIALACC_WAIT_FRAMES = 0x48,   /* u32 frame counter of the wait state (5) */
    SERIALACC_NEXT_STATE = 0x44,   /* u32 state entered when the wait ends */
    SERIALACC_INPUT_LENGTH = 0x4C,   /* u32 strlen of the typed text last frame */
    SERIALACC_INPUT_VALID = 0x64,   /* u32 flag: typed text validates */
    SERIALACC_PREV_INPUT_VALID = 0x68,   /* u32 flag: previous frame's INPUT_VALID */
    SERIALACC_TITLE_OBJ = 0x54,   /* ptr TCCAeTitle object (0x30 bytes) */
    SERIALACC_BUTTON_MENU = 0x58,   /* ptr button/select menu object (OK button) */
    SERIALACC_PROMPT_WINDOW = 0x5C,   /* ptr prompt message window */
    SERIALACC_INPUT_FRAME = 0x60,   /* ptr input frame window */
};

/** 801B1E78 PSO3_TAdEnterSerialAccessGC_Ctor (88 instructions). r3 = object. Constructs the "enter serial
 *  access" window: base constructor, vtable (0x80468BAC (lis/addi)), clears fields. If the
 *  save image already holds a serial/key (byte at SaveImage+0x20000-0x6C10) it loads them, copies the layout slot
 *  and marks the object for deletion; otherwise reads them from the character file, then creates the card-trade
 *  result object (0x34 bytes) and the TAdSelectCurGC child (0x708 bytes, stored at +0x58). Returns the object. */
void port_TAdEnterSerialAccessGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* Base ctor, vtable and zeroed fields. */
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TAdEnterBaseGC_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdEnterSerialAccessGC);               /* lis -0x7fb9; addi -0x7454 */
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TADENTERSERIALACCESSGC));
    g_w32(ctx, self + SERIALACC_WAIT_FRAMES, 0);
    g_w32(ctx, SMALL_DATA(-0x4BE4), 0);
    g_w32(ctx, self + SERIALACC_NEXT_STATE, 0);
    g_w32(ctx, self + SERIALACC_INPUT_LENGTH, 0);
    g_w32(ctx, self + SERIALACC_INPUT_VALID, 0);
    g_w32(ctx, self + SERIALACC_PREV_INPUT_VALID, 0);
    g_w32(ctx, self + 0x50, 0);
    g_w32(ctx, self + SERIALACC_TITLE_OBJ, 0);
    g_w32(ctx, self + SERIALACC_BUTTON_MENU, 0);
    g_w32(ctx, self + SERIALACC_PROMPT_WINDOW, 0);
    g_w32(ctx, self + SERIALACC_INPUT_FRAME, 0);
    g_w32(ctx, SMALL_DATA(-0x4BE8), 0);
    u32 base = guest_call(ctx, PSO3_SaveImage_GetBase) + 0x20000u; /* PSO3_SaveImage_GetBase; addis r3,r3,2 */
    ctx->gpr[3] = base;
    /* A serial already in the save image: use it and the key after it, then close this window again. */
    if ((s8)g_u8(ctx, base - SAVE_IMAGE_SERIAL_OFFSET) != 0) {
        guest_call(ctx, PSO3_TAdEnterSerialAccessGC_ResetInputs, base - SAVE_IMAGE_SERIAL_OFFSET);   /* ResetInputs */
        base = guest_call(ctx, PSO3_SaveImage_GetBase) + 0x20000u;
        guest_call(ctx, PSO3_TAdEnterSerialAccessGC_SetAccessKey, base - 0x6C00u);   /* SetAccessKey */
        guest_call(ctx, PSO3_Window_CopyLayoutSlotF);
        guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, self);
        ctx->gpr[3] = self;
    } else {
        /* Otherwise try the character file on the memory card (serial at sp+0x18, key at sp+8). */
        ctx->gpr[0] = 0;
        g_w8(ctx, sp + 0x18, 0);
        if (guest_call(ctx, PSO3_MemCard_ReadCharFile, sp + 0x18, sp + 8) != 0 && (s8)g_u8(ctx, sp + 0x18) != 0) {
            guest_call(ctx, PSO3_TAdEnterSerialAccessGC_ResetInputs, sp + 0x18);    /* ResetInputs */
            guest_call(ctx, PSO3_TAdEnterSerialAccessGC_SetAccessKey, sp + 8);       /* SetAccessKey */
            u32 entry = guest_call(ctx, PSO3_GetGlobal5404_Field118);
            guest_call(ctx, PSO3_TAdEnterSerialAccessGC_SetEntryResult, entry, 0);     /* SetEntryResult */
            entry = guest_call(ctx, PSO3_GetGlobal5404_Field118);
            guest_call(ctx, PSO3_TAdEnterSerialAccessGC_SetEntryResult, entry, 1);
        }
        u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, CARD_TRADE_RESULT_SIZE);
        if (obj) guest_call(ctx, PSO3_CardTrade_SaveResult, obj, self, 0, 5);
        obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, SELECT_CUR_SIZE);
        ctx->gpr[0] = obj;
        if (obj) {
            /* lis -0x7fbf = 0x80410000: r5 = 0x804127A8, r6 = 0x804127B8 */
            ctx->gpr[0] = guest_call(ctx, PSO3_TAdSelectCurGC_Ctor, obj, g_u32(ctx, G_PARTICLE_PARENT_ALT), SELECT_CUR_ARG_A, SELECT_CUR_ARG_B);
        }
        g_w32(ctx, self + SERIAL_SELECT_CUR, ctx->gpr[0]);
        ctx->gpr[3] = self;
    }
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x30);
}

/** 801B43EC PSO3_TAdDialingGC_OnConnectionStatus (39 instructions). Records the connection status (arg r3) in the dialing screen object (global r13-0x4BD0) at +0x9C, sets its +0x20 = 2 and (re)creates the title and progress box in state 0, or in states 1-2 for statuses other than 0, 0x10, 0x11. */
void port_TAdDialingGC_OnConnectionStatus(CPUState* ctx) {
    const u32 status = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    u32 obj = g_u32(ctx, DIAL_INSTANCE);
    ctx->gpr[4] = obj;
    if (obj) {
        g_w32(ctx, obj + DIAL_STATUS, status);
        ctx->gpr[0] = 2;
        obj = g_u32(ctx, DIAL_INSTANCE);
        g_w32(ctx, obj + DIAL_MODEB_STATE, 2);
        obj = g_u32(ctx, DIAL_INSTANCE);
        ctx->gpr[4] = obj;
        const s32 state = g_s32(ctx, obj + DIAL_MODE);
        ctx->gpr[0] = (u32)state;
        bool create = false;
        if (state == 0) {
            create = true;
        } else if (state > 0 && state < 3) {
            const s32 st = (s32)status;
            if (st < 0x10) create = (st != 0);
            else create = (st >= 0x12);
        }
        if (create) {
            guest_call(ctx, PSO3_TAdDialingGC_CreateTitle, obj);
            guest_call(ctx, PSO3_TAdDialingGC_CreateProgressBox, g_u32(ctx, DIAL_INSTANCE));
        }
    }
    port_frame_leave(ctx, 0x10);
}

/** 801B4AFC PSO3_TAdDialingGC_Dtor (31 instructions). r3 = object, r4 = delete flag. Sets the vtable
 *  (0x80469430 (lis/addi)), clears the global instance pointer (-0x4BD0(r13)), closes the
 *  window at +0xA8, runs the TObject destructor and frees the object when the flag is positive as an s16. */
void port_TAdDialingGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30], old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flag;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdDialingGC);           /* lis -0x7fb9; addi -0x6bd0 */
        g_w32(ctx, DIAL_INSTANCE, 0);
        const u32 window = g_u32(ctx, self + DIAL_MSG_WINDOW);
        ctx->gpr[3] = window;
        if (window) {
            guest_call(ctx, PSO3_Window_Close, window);
            g_w32(ctx, self + DIAL_MSG_WINDOW, 0);
        }
        guest_call(ctx, PSO3_TObject_Dtor, self, 0);
        if ((s16)flag > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B4B78 PSO3_TAdDialingGC_Ctor (43 instructions). Object ctor, vtable, registers self at -0x4BD0(r13),
 *  mode self+0x1C = 1 if a device is present, 2 if the EXI device kind is 1, else 0; clears the other
 *  fields. Returns self. */
void port_TAdDialingGC_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_TObject_Ctor_80134A60, self, arg4);
    g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdDialingGC);
    g_w32(ctx, self, g_u32(ctx, G_CLASSDESC_TADDIALINGGC));
    g_w32(ctx, DIAL_INSTANCE, self);
    if (guest_call(ctx, PSO3_CheckDevicePresent) != 0) {
        g_w32(ctx, self + DIAL_MODE, 1);
    } else if (guest_call(ctx, PSO3_Exi_IsDeviceKind) == 1) {
        g_w32(ctx, self + DIAL_MODE, 2);
    } else {
        g_w32(ctx, self + DIAL_MODE, 0);
    }
    ctx->gpr[0] = 0;
    ctx->gpr[3] = self;
    g_w32(ctx, self + DIAL_MODEB_STATE, 0);
    g_w32(ctx, self + DIAL_FRAME, 0);
    g_w32(ctx, self + 0x28, 0);
    g_w16(ctx, self + DIAL_SIGNAL, 0);
    g_w16(ctx, self + DIAL_SIGNAL_PREV, 0);
    g_w32(ctx, self + 0xA0, 0);
    g_w32(ctx, self + 0xA4, 0);
    g_w32(ctx, self + DIAL_MSG_WINDOW, 0);
    g_w32(ctx, self + DIAL_REDRAW, 0);
    g_w8(ctx, self + DIAL_TEXT, 0);
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}

/** 801B4C24 PSO3_TAdDialingGC_Create (16 instructions). If no instance exists (-0x4BD0(r13) == 0) allocates 0x2B0
 *  bytes and constructs a TAdDialingGC with the parent pointer from -0x5044(r13). */
void port_TAdDialingGC_Create(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[0] = g_u32(ctx, DIAL_INSTANCE);
    if (ctx->gpr[0] == 0) {
        const u32 obj = guest_call(ctx, PSO3_Heap_Alloc_80134514, DIAL_SIZE);
        if (obj) guest_call(ctx, PSO3_TAdDialingGC_Ctor, obj, g_u32(ctx, G_OBJ_LAYER_UI_MAIN));
    }
    port_frame_leave(ctx, 0x10);
}

/** 801B5B84 PSO3_TAdLicAgreementGC_OnAccept (8 instructions). Calls PSO3_Copy77E0To77DC_E. */
void port_TAdLicAgreementGC_OnAccept(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    guest_call(ctx, PSO3_Copy77E0To77DC_E);
    port_frame_leave(ctx, 0x10);
}

/** 801B5C10 PSO3_TAdLicAgreementGC_Dtor (22 instructions). Destructor: sets the vtable, runs TAdAgreementBaseGC_Dtor(self, 0) and frees self when flags (s16) > 0. Returns self. */
void port_TAdLicAgreementGC_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 old30 = ctx->gpr[30];
    const u32 old31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, VTABLE_TAdLicAgreementGC);
        guest_call(ctx, PSO3_TAdAgreementBaseGC_Dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_Heap_Free, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = old30;
    ctx->gpr[31] = old31;
    port_frame_leave(ctx, 0x10);
}
