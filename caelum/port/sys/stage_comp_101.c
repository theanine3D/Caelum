/* Batch101: methods of battle-stage components (props, ambient sound emitters, displays) of the stages that draw
 * their scenery through stage components: Unguis Lapis, Molae Venti, Morgue, Tower of Caelum, Simulator, stages 12/13,
 * Dolor Odor, Ravum Aedes Sacra, Via Tubus, Morgue 2 (pso_ep3_ports_stagecomp_list.md, pso_ep3_ports_batch101.md). */
#include "port.h"

/* ---- field offsets and constants (names only; the values are the game's) ---- */
enum {
    OBJ_VTABLE = 0x0C,              /* every game object: vtable pointer at +0x0C */
    STAGECOMP_PROPS = 0x430,        /* stage component root: table of the stage's models/node trees (16-byte rows) */

    /* UnguisLapisProp (Unguis Lapis swarm prop) */
    UNGUIS_FRAME = 0x10,            /* s32 frame counter, +5 per update */
    UNGUIS_EMITTERS = 0x14,         /* 5 sub-objects (TWaveEmitter), UNGUIS_EMITTER_STRIDE bytes each */
    UNGUIS_EMITTER_STRIDE = 0x1C,
    UNGUIS_VECS = 0xA0,             /* array of UNGUIS_VEC_STRIDE-byte entries, one per placed plant/pole */
    UNGUIS_VEC_STRIDE = 0x38,
    UNGUIS_SWARM = 0xA4,            /* the particle swarm object (0x64 bytes) */
    UNGUIS_LAST_LEN = 0xA8,         /* f32 last sound vector length */
    UNGUIS_VEC_COUNT = 0xAC,        /* s32 number of entries in UNGUIS_VECS (the last one is a spare) */
    UNGUIS_RAND_TABLE = 0xB0,       /* 20 u32 random values 0..19 */

    /* UnguisLapisProp stack slots */
    STK_UL_SEPOS = 8,               /* Update: Vec3 sound position */
    STK_UL_DELTA = 0x14,            /* Update: Vec3 swarm centre delta (y at +4, z at +8) */
    STK_UL_EMITTERS = 0x20,         /* Update: 5 pointers to the emitters, passed to the swarm update */
    STK_UL_YAW = 8,                 /* plant/pole: s32 yaw out of Object_Get28And24 */
    STK_UL_PITCH = 0xC,             /* plant/pole: f32 pitch scale out of Object_Get28And24 */

    /* UnguisLapisProp constant pool (GUEST_R2 - x), f32 values */
    UL_CP_ZERO = 0x4110,            /* 0.0 */
    UL_CP_MIN_LEN = 0x410C,         /* 0.1: vector length needed for the keyed sound */
    UL_CP_MAX_STORED_LEN = 0x4108,  /* 0.3: stored length must be <= this */
    UL_CP_SOUND_LEN = 0x4104,       /* 0.2: length needed for the positional sound */
    UL_CP_SOUND_SCALE = 0x4100,     /* 500.0: position scale of the positional sound */
    UL_CP_SHADOW_RANGE = 0x40FC,    /* 8000.0 */
    UL_CP_UNITS_PER_DEG = 0x40F8,   /* 182.04444: angle units (65536/360) per degree */
    UL_CP_ONE = 0x40F4,             /* 1.0 */
    UL_CP_NINETEEN = 0x40F0,        /* 19.0 */
    UL_CP_RAND_SCALE = 0x40EC,      /* 200.0 */
    UL_CP_RAND_NORM = 0x40E8,       /* 3.0517578125e-05 (2^-15) */

    /* AmbientSE (Molae Venti ambient sound prop) */
    AMBSE_FLARE = 0x10,             /* the lens flare object */
    AMBSE_ARG = 0x14,               /* constructor argument (sound key owner) */
    AMBSE_TIMERS = 0x28,            /* 3 random ambient-sound countdowns */

    /* FlashLight (Unguis Lapis) */
    FLASH_INDEX = 4,     /* gx light number minus 1 */
    FLASHLIGHT_SLOT = 0x48,         /* light slot cleared by ClearSlot */

    /* Prop_80256ae8 */
    PROP3_ATTACHED = 0x10,          /* 3 attached objects */
    ATTACHED_VTABLE = 0x24,         /* attached object: its vtable pointer (note: not OBJ_VTABLE) */

    CYBERDISP_CHILD = 0x10,         /* CyberDisp: the TCMap child object */

    /* battle grid (G_GAME_STATE) */
    GRID_ROWS = 8,                  /* s8 */
    GRID_COLS = 9,                  /* s8 */
    GRID_CELLS_OBJ = 0x1C68,        /* embedded object read by Object_GetByteAt(obj, row, col) */
    GRID_CELL_TYPE_MASK = 0xF0,     /* high nibble of a cell byte = cell type */
    GRID_CELL_TYPE_PROP = 0x50,     /* cell type that carries a stage prop */
    GLOBAL_VT_CELL_POS = 0x2C,      /* battle global vtable slot: cell coordinates -> world position */

    /* grid render stack slots */
    STK_GRID_POS = 8,               /* Vec3 world position out */
    STK_GRID_CELL = 0x14            /* Vec3 cell coordinates in (x, y = 0, z) */
};

/* ---- pass 2 names ---- */
enum {
    /* STAGECOMP_PROPS rows: the prop's object is at +8 of each 16-byte row (row n at 0x10 * n + 8) */
    SEPROP_ROW0_OBJ = 0x08,
    SEPROP_ROW0_TEXLIST = 0x0C,     /* row 0 +0xC: texture list passed to Nj_SetTexList */
    SEPROP_ROW2_TEXLIST = 0x2C,     /* row 2 +0xC */
    SEPROP_ROW1_OBJ = 0x18,         /* also holds the 2D quad list (Morgue 2) */
    SEPROP_ROW2_OBJ = 0x28,
    SEPROP_ROW3_OBJ = 0x38,
    SEPROP_ROW4_OBJ = 0x48,
    SEPROP_ROW5_OBJ = 0x58,
    SEPROP_ROW6_OBJ = 0x68,
    SEPROP_ROW7_OBJ = 0x78,
    SEPROP_ROW8_OBJ = 0x88,
    SEPROP_ROW9_OBJ = 0x98,
    /* Ninja object (NJS_OBJECT) node fields */
    NJOBJ_MODEL = 0x04,
    NJOBJ_POSITION = 0x08,
    NJOBJ_ANGLES = 0x14,
    NJOBJ_CHILD = 0x2C,             /* first child (Morgue 2: first 2D quad); the model at +4 holds its vertices */
    NJOBJ_SIBLING = 0x30,           /* next sibling (Morgue 2: next 2D quad) */
    STK_UL_FCTIW_A = 0x28,          /* plant: float->int conversion slot (value in the low word, +4) */
    STK_UL_FCTIW_B = 0x30,
    /* AmbientSE: globals at r13 + x (set up by Model_LoadPvmAndBin) */
    AMBSE_G_PVM_NAME_A = -0x6CF4,   /* first PVM file argument */
    AMBSE_G_PVM_NAME_B = -0x6CF0,   /* second PVM file argument */
    AMBSE_G_PHASE_STEP = -0x6CEC,   /* f32 added to the scroll phase every update */
    AMBSE_G_SCROLL = -0x6CE0,       /* s32 UI scroll phase, wraps at 0x200, reset to -8 on load */
    AMBSE_G_PHASE = -0x4368,        /* f32 accumulating scroll phase (fractional part kept) */
    AMBSE_G_PHASE_INIT = -0x4364,   /* s8 flag: phase has been initialised */
    AMBSE_G_TEXLIST_A = -0x43B0,    /* texture list of the first PVM (shadow/prop textures) */
    AMBSE_G_TEXLIST_B = -0x43AC,    /* texture list of the second PVM */
    AMBSE_G_LEAF_NODE = -0x43A8,    /* first node of the entry-0 chain without a child */
    AMBSE_G_ENTRY_0 = -0x43A4,      /* BIN model entry 0 (node chain) */
    AMBSE_G_ENTRY_1 = -0x43A0,      /* BIN model entry 1 (scrolling UI set 1) */
    AMBSE_G_ENTRY_2 = -0x439C,
    AMBSE_G_ENTRY_3 = -0x4398,      /* scrolling UI set 2 */
    AMBSE_G_ENTRY_4 = -0x4394,      /* scrolling UI set 3 (reached through its +0x2C child) */
    AMBSE_G_ENTRY_5 = -0x4390,
    AMBSE_G_BIN_MODEL = -0x438C,    /* the loaded stage BIN model */

    /* AmbientSE constant pool (GUEST_R2 - x), f32 */
    AMBSE_CP_ZERO = 0x40C0,         /* 0.0 */
    AMBSE_CP_RAND_NORM = 0x40B8,    /* 2^-15: normalises a rand() result */
    AMBSE_CP_FRAMES = 0x40BC,       /* 30.0: frames per second, turns a delay in seconds into a countdown */

    /* AmbientSE stack slots */
    AMBSE_STK_FCTIW = 8,            /* Update: stfd target of the float->int conversion (value in the low word) */
    AMBSE_STK_FCTIW_LO = 0x0C,
    AMBSE_STK_BIAS = 0x10,          /* Update: int->float conversion pair, high word 0x43300000 */
    AMBSE_STK_BIAS_LO = 0x14,       /* low word = value ^ 0x80000000 */
    AMBSE_CTOR_STK_BIAS = 0x48,     /* Ctor: same conversion pairs */
    AMBSE_CTOR_STK_BIAS_LO = 0x4C,
    AMBSE_CTOR_STK_FCTIW = 0x50,
    AMBSE_CTOR_STK_FCTIW_LO = 0x54,
    AMBSE_CTOR_STK_FLARE = 8,       /* Ctor: 60-byte lens flare description (15 words) */
    AMBSE_CTOR_STK_FLARE_POS = 0x14,/* three floats copied from AMBSE_TPL_FLARE_POS */

    /* AmbientSE sound table: 3 rows of AMBSE_SND_STRIDE bytes */
    AMBSE_SND_STRIDE = 0x10,
    AMBSE_SND_MIN = 8,              /* f32 shortest delay in seconds */
    AMBSE_SND_MAX = 0x0C,           /* f32 longest delay in seconds */

    /* FlashLight constant pool (GUEST_R2 - x), f32 */
    FLASH_CP_300 = 0x3EF8,          /* 300.0 */
    FLASH_CP_RAND_NORM = 0x3F18,    /* 2^-15 */
    FLASH_CP_120 = 0x3F08,          /* 120.0 */
    FLASH_CP_HALF = 0x3F1C,         /* 0.5 */
    FLASH_CP_0_3 = 0x3F20,          /* 0.3 */
    FLASH_CP_10 = 0x3EFC,           /* 10.0 */
    FLASH_CP_6_5 = 0x3F00,          /* 6.5 */

    /* FlashLight fields */
    FLASH_OFF_X = 0x1C,         /* rand-derived float */
    FLASHLIGHT_F_20 = 0x20,         /* 300.0 */
    FLASH_OFF_Z = 0x24,             /* f32 z offset (same fields as in card_draw.c) */
    FLASH_REF_BRIGHT = 0x14,        /* f32 reference brightness */
    FLASH_REF_BRIGHT_GOAL = 0x18,   /* f32 brightness the light is easing towards */
    FLASH_COLOR = 0x28,             /* Vec3 light colour record */
    FLASH_DRIFT = 0x34,             /* f32 drift speed */
    FLASH_DRIFT_GOAL = 0x38,        /* f32 drift speed the light is easing towards */
    FLASH_TIMER = 0x10,             /* u32 animation counter */
    FLASH_STATE = 0x3C,             /* u32 0 = out of range, 1 = in range */
    FLASH_SPOT_CUTOFF = 0x40,       /* f32 spot cut-off angle */
    FLASH_SPOT_CUTOFF_GOAL = 0x44,  /* f32 cut-off angle the light is easing towards */
    CAMERA_YAW = 0x194,             /* camera object: yaw angle */
    SEPROP_FLOAT = 0x10,            /* SEProp: f32 value copied from the constant pool */

    /* Prop_80256ae8 constant pool and vtable slots of the attached objects */
    P3_CP_0_4 = 0x3EE0,             /* 0.4: mode 1 */
    P3_CP_0_7 = 0x3EDC,             /* 0.7: mode 2 */
    P3_CP_ONE = 0x3ED8,             /* 1.0: other modes, also an SetVec_0C argument */
    P3_CP_HALF = 0x3ED0,            /* 0.5 */
    P3_CP_TWO = 0x3ED4,             /* 2.0 */
    P3_G_MODE = -0x4340,            /* s32 light mode */
    ATTACHED_VT_DELETE = 8,         /* attached object vtable slot: destructor */
    ATTACHED_VT_SLOT_10 = 0x10,
    ATTACHED_VT_SLOT_18 = 0x18,     /* takes a float in f1 */
    ATTACHED_VT_SLOT_1C = 0x1C,

    /* TowerProp */
    TOWER_ANGLE = 0x10,             /* s32 angle, advanced by the scaled speed */
    TOWER_SPEED_SCALED = 0x14,      /* f32 accumulated value */
    TOWER_SPEED = 0x18,             /* f32 current speed */
    TOWER_TICK = 0x1C,              /* s32 update counter */
    TOWER_CP_UNITS_PER_DEG = 0x3C34,/* 182.04444: angle units (65536/360) per degree */
    TOWER_G_SPEED = -0x6B4C,        /* f32 speed source */
    TOWER_G_RATE = -0x6B50,         /* f32 rate multiplier */

    /* MotionProp */
    MOTION_FRAME = 0x10,            /* f32 animation frame */
    MOTION_CP_SE_FRAME = 0x3054,    /* 300.0: frame at which the extra sound plays */
    MOTION_CP_STEP = 0x3050,        /* 1.0: frame step */
    MOTION_CP_WRAP = 0x304C,        /* 120.0: frame wrap */

    /* Prop_80315fbc (Morgue 2) */
    MORGUE2_FIELD_10 = 0x10,        /* cleared before each node tree draw */
    MORGUE2_G_STAGE = -0x39A8,      /* stage component root */
    MORGUE2_G_TEXLIST_A = -0x39A4,
    MORGUE2_G_TEXLIST_B = -0x39A0,
    MORGUE2_CP_ONE = 0x2AE0,        /* 1.0 */
    MORGUE2_CP_FAR = 0x2ADC,        /* 8000.0 */
    MORGUE2_CP_0_75 = 0x2AD8,       /* 0.75 */
    MORGUE2_CP_EFFECT_A = 0x2AF8,   /* int 0x17: effect id */
    MORGUE2_CP_EFFECT_B = 0x2AF4,   /* int 0x27: effect id */

    /* Nj_DrawModelAtTransform thunk */
    DRAWMODEL_G_STAGE = -0x3970,
    DRAWMODEL_G_TEXLIST = -0x396C,
    DRAWMODEL_CP_ALT = 0x2AC8,      /* 0.0 */
    DRAWMODEL_CP_ONE = 0x2AB8,      /* 1.0 */
    DRAWMODEL_CP_FAR = 0x2AB4       /* 8000.0 */
};

#define AMBSE_BIAS_F64 G_CLOCK_BIAS_DOUBLE          /* f64 2^52 + 2^31: int->float conversion bias */
#define AMBSE_SOUND_TABLE G_AMBSE_SOUND_TABLE       /* 3 rows: s32 sound id, s32 -64, f32 min delay, f32 max delay */
#define AMBSE_SE_PARAMS G_AMBSE_SE_PARAMS         /* params of the looping keyed sound (zeros, 50.0, 300.0) */
#define AMBSE_ZERO_VEC G_AMBSE_ZERO_VEC          /* Vec3 (0, 0, 0) */
#define AMBSE_SPINNER_VEC G_AMBSE_SPINNER_VEC       /* Vec3 (0, 15.97, 264.6) */
#define AMBSE_TPL_FLARE_POS G_AMBSE_TPL_FLARE_POS     /* Vec3 (-25, 1300, 10000): lens flare position */


static void set_fpr(CPUState* c,unsigned r,double v) { c->fpr[r]=c->ps1[r]=v; }
static void write_f32(CPUState* c,u32 a,double v) { union {float f;u32 u;} x={(float)v};g_w32(c,a,x.u); }
static double read_f64(CPUState* c,u32 a) { union {u64 u;double d;} x={((u64)g_u32(c,a)<<32)|g_u32(c,a+4)};return x.d; }
static void fmadds_to_fpr(CPUState* c,unsigned dest,unsigned a,unsigned b,unsigned add) {
    double value; if(ppc_fma(c,c->fpr[a],c->fpr[b],c->fpr[add],true,false,false,&value))set_fpr(c,dest,value); }

/* helper from draft 1 */
/* Batch101 group 1: Unguis Lapis stage props (UnguisLapisProp, FlashLight, Prop_80256ae8). */

/* ---- helpers (group 1) ---- */

/* fnmsubs: dest = -(a*b - sub) rounded to single */
static void a101g1_fnmsubs(CPUState* c, unsigned dest, unsigned a, unsigned b, unsigned sub) {
    double value;
    if (ppc_fma(c, c->fpr[a], c->fpr[b], c->fpr[sub], true, true, true, &value)) set_fpr(c, dest, value);
}

/* the int-to-float idiom: store the 0x43300000 magic word and the biased integer at sp+off, lfd it back and
 * fsubs the bias double at `bias_addr` (the result is rounded to single, the lfd value stays a double) */
static double a101g1_i2f(CPUState* c, u32 sp, u32 off, u32 value, u32 bias_addr) {
    g_w32(c, sp + off + 4, value ^ 0x80000000u);
    g_w32(c, sp + off, 0x43300000u);
    return (double)(float)(read_f64(c, sp + off) - read_f64(c, bias_addr));
}

/* fctiwz f0 then stfd f0 at `at` (the callers read the low word at at+4) */
static void a101g1_fctiwz_store(CPUState* c, double v, u32 at) {
    u64 bits;
    set_fpr(c, 0, v);
    if (ppc_fctiw(c, v, true, &bits)) { union { u64 u; double d; } x = { bits }; c->fpr[0] = x.d; }
    { union { double d; u64 u; } y = { c->fpr[0] }; g_w32(c, at, (u32)(y.u >> 32)); g_w32(c, at + 4, (u32)y.u); }
}

/* bctrl through obj's vtable: r12 = [[obj + vt_off] + slot], r3 = obj (+ r4 when with_r4) */
static u32 a101g1_vcall(CPUState* c, u32 obj, u32 vt_off, u32 slot) {
    const u32 method = g_u32(c, g_u32(c, obj + vt_off) + slot);
    c->gpr[12] = method; c->ctr = method;
    return guest_call(c, method, obj);
}
static u32 a101g1_vcall4(CPUState* c, u32 obj, u32 vt_off, u32 slot, u32 arg4) {
    const u32 method = g_u32(c, g_u32(c, obj + vt_off) + slot);
    c->gpr[12] = method; c->ctr = method;
    return guest_call(c, method, obj, arg4);
}

/* helper from draft 1 */
static void a101g1_plant(CPUState* ctx, u32 self, u32 sp, u32 node, u32 idx, u32 model_off,
                         u32 fct_off, u32 mag_off, int variant) {
    const u32 root = g_u32(ctx, g_u32(ctx, G_MAP_NS2_BML) + STAGECOMP_PROPS);
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                                              /* Nj_PushMatrix */
    guest_call(ctx, PSO3_Nj_Translate_80388288, node + NJOBJ_POSITION);                                    /* Nj_Translate */
    guest_call(ctx, PSO3_Nj_RotateXYZ_80388080, node + NJOBJ_ANGLES, 0);                              /* Nj_RotateXYZ */
    guest_call(ctx, PSO3_Object_Get28And24, g_u32(ctx, self + UNGUIS_VECS) + idx * UNGUIS_VEC_STRIDE, sp + STK_UL_YAW, sp + STK_UL_PITCH);  /* Object_Get28And24 */
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, sp + STK_UL_YAW));                       /* Nj_RotateY */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - UL_CP_UNITS_PER_DEG));                              /* angle scale */
    set_fpr(ctx, 0, (float)(ctx->fpr[0] * (double)g_f32(ctx, sp + STK_UL_PITCH)));
    a101g1_fctiwz_store(ctx, ctx->fpr[0], sp + fct_off);
    guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0, g_u32(ctx, sp + fct_off + 4));             /* Nj_RotateX */
    guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, (u32)(-g_s32(ctx, sp + STK_UL_YAW)));               /* Nj_RotateY */
    {
        const s32 i = (s32)idx;
        const u32 slot = UNGUIS_RAND_TABLE + 4 * (u32)(i - port_div(i, 20) * 20);
        const u32 rnd = g_u32(ctx, self + slot);
        guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, rnd * 0x370);                          /* Nj_RotateY */
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - UL_CP_ONE));
        set_fpr(ctx, 2, g_f32(ctx, SMALL_DATA(-0x6D04)));
        ctx->fpr[3] = ctx->fpr[1];
        set_fpr(ctx, 0, g_f32(ctx, SMALL_DATA(-0x6D00)));
        if (variant) set_fpr(ctx, 5, g_f32(ctx, SMALL_DATA(-0x6CFC)));
        set_fpr(ctx, 4, a101g1_i2f(ctx, sp, mag_off, rnd, G_STAGECOMP_101_I2F_BIAS_F64 /* lis -0x7fbe; addi -0x5dd8 */));
        set_fpr(ctx, 4, (float)(ctx->fpr[4] / (double)g_f32(ctx, GUEST_R2 - UL_CP_NINETEEN)));
        if (variant) {
            fmadds_to_fpr(ctx, 0, 4, 2, 0);
            set_fpr(ctx, 2, (float)(ctx->fpr[5] + ctx->fpr[0]));
        } else {
            fmadds_to_fpr(ctx, 2, 4, 2, 0);
        }
    }
    guest_call(ctx, PSO3_Nj_Scale_803871E0, 0);                                           /* Nj_Scale */
    guest_call(ctx, PSO3_Nj_DrawModel_80389BF0, g_u32(ctx, g_u32(ctx, root + model_off) + NJOBJ_MODEL));  /* Nj_DrawModel */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                              /* Nj_PopMatrix */
}

/* helper from draft 2 */
/* Batch101 group 2: Molae Venti ambient sound / animated model, Tower of Caelum prop, Simulator cyber display. */

/* fctiwz f0, v; stfd f0, addr: f0 = the 64-bit result bits and both words stored (nothing if the op raised). */
static void a101g2_fctiw_stfd(CPUState* c, double v, u32 addr) {
    u64 res;
    if (ppc_fctiw(c, v, true, &res)) {
        union { u64 u; double d; } x; x.u = res;
        c->fpr[0] = c->ps1[0] = x.d;
        g_w32(c, addr, (u32)(res >> 32));
        g_w32(c, addr + 4, (u32)res);
    }
}

/* helper from draft 3 */
/* Batch101 group 3: stage components (Dolor Odor, Ravum, Via Tubus, Morgue, Morgue 2, stage 12 props). */

/* Shared body of the five stage-prop destructors: set the class vtable, run the base destructor
 * (flags 0 = do not free), free the object if the delete flag (signed 16-bit) is positive. Frame 0x10. */
static void a101g3_prop_dtor(CPUState* ctx, u32 vtable, u32 base_dtor) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, vtable);
        guest_call(ctx, base_dtor, self, 0);
        if ((s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/* Shared body of the prop Create functions: allocate `size` bytes, construct with (obj, arg), return the object or 0. Frame 0x10. */
static void a101g3_prop_create(CPUState* ctx, u32 size, u32 ctor) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, size);
    if (obj) obj = guest_call(ctx, ctor, obj, arg);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801DB788 PSO3_StageComp_AnimModelB_Dtor (22 instructions). Sets the vtable, runs the AnimModel base dtor and frees the object when flags > 0. */
void port_StageComp_AnimModelB_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_STAGECOMP_ANIMMODELB_VTABLE /* lis -0x7fb9; addi -0x3480 */);
        guest_call(ctx, PSO3_StageComp_AnimModel_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 801DB7E0 PSO3_StageComp_AnimModelB_Ctor (15 instructions). Runs the AnimModel base ctor, then sets the AnimModelB vtable; returns self. */
void port_StageComp_AnimModelB_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_AnimModel_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, G_STAGECOMP_ANIMMODELB_VTABLE /* lis -0x7fb9; addi -0x3480 */);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A0C8 PSO3_StageComp_AmbientSE_Create (18 instructions). Allocates 0x38 bytes and runs the AmbientSE ctor with the argument; returns the object or 0. */
void port_StageComp_AmbientSE_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x38);
    if (obj) obj = guest_call(ctx, PSO3_StageComp_AmbientSE_Ctor, obj, arg);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A150 PSO3_StageComp_AnimModelB_Create (18 instructions). Allocates 0x182C bytes and runs the AnimModelB ctor with the argument; returns the object or 0. */
void port_StageComp_AnimModelB_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x182C);
    if (obj) obj = guest_call(ctx, PSO3_StageComp_AnimModelB_Ctor, obj, arg);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A1E0 PSO3_StageComp_Prop8031651c_Create (18 instructions). Allocates a 0x14-byte Morgue prop and constructs it (ctor 0x8031651C) with the caller's r3. */
void port_StageComp_Prop8031651c_Create(CPUState* ctx) {
    a101g3_prop_create(ctx, 0x14, PSO3_StageComp_Prop_8031651c_Ctor);
}

/** 8022A270 PSO3_StageComp_CyberDisp_Create (18 instructions). Allocates 0x18 bytes and runs the CyberDisp ctor with the argument; returns the object or 0. */
void port_StageComp_CyberDisp_Create(CPUState* ctx) {
    const u32 arg = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = arg;
    u32 obj = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x18);
    if (obj) obj = guest_call(ctx, PSO3_StageComp_CyberDisp_Ctor, obj, arg);
    ctx->gpr[3] = obj;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 8022A348 PSO3_StageComp_MotionProp_Create (18 instructions). Allocates a 0x14-byte Dolor Odor motion prop and constructs it (ctor 0x802F2D38). */
void port_StageComp_MotionProp_Create(CPUState* ctx) {
    a101g3_prop_create(ctx, 0x14, PSO3_StageComp_MotionProp_Ctor);
}

/** 8022A390 PSO3_StageComp_CreateRavumProp (18 instructions). Allocates a 0x10-byte Ravum prop and constructs it (ctor 0x802F5228). */
void port_StageComp_CreateRavumProp(CPUState* ctx) {
    a101g3_prop_create(ctx, 0x10, PSO3_StageComp_RavumProp_Ctor);
}

/** 8022A4B0 PSO3_StageComp_Prop80315fbc_Create (20 instructions). Allocates a 0x14-byte Morgue 2 prop and constructs it (ctor 0x80315FBC). */
void port_StageComp_Prop80315fbc_Create(CPUState* ctx) {
    a101g3_prop_create(ctx, 0x14, PSO3_StageComp_Prop_80315fbc_Ctor);
}

/** 80232FF4 PSO3_StageComp_UnguisLapisProp_Update (110 instructions). Ticks the 5 sub-objects (virtual slot 0xC),
 *  updates the rand unit vectors and the particle swarm, advances the frame counter by 5, plays the keyed sound
 *  and (when the vector length exceeds a threshold and the stored length is small enough) a positional sound. */
void port_StageComp_UnguisLapisProp_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x60);
    /* 1. tick the 5 emitters (vtable slot 0xC) and remember them for the swarm update */
    for (u32 i = 0; i < 5; i++) {
        const u32 sub = self + UNGUIS_EMITTERS + i * UNGUIS_EMITTER_STRIDE;
        a101g1_vcall(ctx, sub, 0, 0xC);
        g_w32(ctx, sp + STK_UL_EMITTERS + i * 4, sub);
    }
    /* 2. re-randomise the unit vector of every placed plant/pole, then advance the particle swarm */
    for (s32 j = 0; j < g_s32(ctx, self + UNGUIS_VEC_COUNT); j++)
        guest_call(ctx, PSO3_Nj_RandUnitVector, g_u32(ctx, self + UNGUIS_VECS) + (u32)j * UNGUIS_VEC_STRIDE, sp + STK_UL_EMITTERS, 5);   /* Nj_RandUnitVector */
    guest_call(ctx, PSO3_ParticleSwarm_Update, g_u32(ctx, self + UNGUIS_SWARM), sp + STK_UL_EMITTERS, 5);                       /* ParticleSwarm_Update */
    {
        const u32 r4 = g_u32(ctx, self + UNGUIS_FRAME);
        g_w32(ctx, self + UNGUIS_FRAME, r4 + 5);
        guest_call(ctx, PSO3_Vec3_Copy_ThunkAD, sp + STK_UL_EMITTERS, 5, 0x8047AA4Cu /* lis -0x7fb8; addi -0x55b4 */, sp + STK_UL_DELTA);  /* Vec3_Copy_ThunkAD */
    }
    /* 3. delta.y = 0.0, then the keyed ambient sound */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - UL_CP_ZERO));
    write_f32(ctx, sp + STK_UL_DELTA + 4, ctx->fpr[0]);
    {
        const u32 w = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);                                        /* Obj_GetWord0 */
        guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0x41405, w, 0, 0, 0);                                       /* SE_PlayKeyed (0x40000+0x1405) */
    }
    /* 4. length of the delta vector decides whether the positional sound plays (needs > 0.1 and stored length <= 0.3) */
    guest_call(ctx, PSO3_Nj_Vec3_Length_8038725C, sp + STK_UL_DELTA);                                                     /* Nj_Vec3_Length */
    {
        const double len = ctx->fpr[1];                                                          /* f31 */
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - UL_CP_MIN_LEN));
        if (len > ctx->fpr[0]) {
            set_fpr(ctx, 1, g_f32(ctx, self + UNGUIS_LAST_LEN));
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - UL_CP_MAX_STORED_LEN));
            if (ctx->fpr[1] < ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {        /* cror eq,lt,eq: ordered <= */
                set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - UL_CP_SOUND_LEN));
                if (len > ctx->fpr[0]) {
                    guest_call(ctx, PSO3_Nj_Vec3_Normalize, sp + STK_UL_DELTA);                                     /* Nj_Vec3_Normalize */
                    set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - UL_CP_SOUND_SCALE));
                    set_fpr(ctx, 2, g_f32(ctx, sp + STK_UL_DELTA));
                    set_fpr(ctx, 1, g_f32(ctx, sp + STK_UL_DELTA + 4));
                    set_fpr(ctx, 0, g_f32(ctx, sp + STK_UL_DELTA + 8));
                    set_fpr(ctx, 2, (float)(ctx->fpr[3] * ctx->fpr[2]));
                    set_fpr(ctx, 1, (float)(ctx->fpr[3] * ctx->fpr[1]));
                    set_fpr(ctx, 0, (float)(ctx->fpr[3] * ctx->fpr[0]));
                    write_f32(ctx, sp + STK_UL_SEPOS, ctx->fpr[2]);
                    write_f32(ctx, sp + STK_UL_SEPOS + 4, ctx->fpr[1]);
                    write_f32(ctx, sp + STK_UL_SEPOS + 8, ctx->fpr[0]);
                    guest_call(ctx, PSO3_SE_Play_80130608, 0x49401, sp + STK_UL_SEPOS, 0, 1);                         /* SE_Play (0x50000-0x6bff) */
                }
            }
            {
                const u32 w = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);                                /* Obj_GetWord0 */
                guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0x49404, w, 0, 0, 0);                               /* SE_PlayKeyed (0x50000-0x6bfc) */
            }
            write_f32(ctx, self + UNGUIS_LAST_LEN, len);
        }
    }
    port_frame_leave(ctx, 0x60);
}

/* one plant of the Render loops: push, translate, rotate by the stored angles and the random value, scale, draw, pop.
 * entry = list node (pos at +8, rot at +0x14), idx = running plant index, variant 0: f2 = fma, 1: f2 = f5 + fma. */

/** 802331AC PSO3_StageComp_UnguisLapisProp_Render (411 instructions). Draws the stage prop: spot shadow and fade tree,
 *  then five plant/pole lists (rotated and scaled per plant by the random table at +0xB0) and the particle swarm. */
void port_StageComp_UnguisLapisProp_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x90);
    guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, sp + 0x1C, G_UNGUISLAPIS_PROP_OFFSET_A /* lis -0x7fb8; addi -0x55cc */);   /* Vec3_Copy */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                                              /* Nj_PushMatrix */
    guest_call(ctx, PSO3_Nj_Translate_80388288, sp + 0x1C);                                   /* Nj_Translate */
    guest_call(ctx, PSO3_Shadow_BindTexture);                                              /* Shadow_BindTexture */
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_MAP_NS2_TEXLIST));                  /* Nj_SetTexList */
    guest_call(ctx, PSO3_Shadow_BindTexture);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_MAP_NS2_TEXLIST));
    const u32 root = g_u32(ctx, g_u32(ctx, G_MAP_NS2_BML) + STAGECOMP_PROPS);
    const u32 cam = g_u32(ctx, root + SEPROP_ROW5_OBJ);                                   /* r25 */
    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
    guest_call(ctx, PSO3_Nj_Translate_80388288, G_UNGUISLAPIS_PROP_OFFSET_B /* lis -0x7fb8; addi -0x55c0 */);
    ctx->gpr[3] = G_UNGUISLAPIS_PROP_OFFSET_B;
    {
        const u32 k = G_UNGUISLAPIS_PROP_OFFSET_B;
        set_fpr(ctx, 0, g_f32(ctx, k));
        set_fpr(ctx, 1, g_f32(ctx, sp + 0x1C));
        set_fpr(ctx, 3, g_f32(ctx, sp + 0x20));
        set_fpr(ctx, 4, (float)(ctx->fpr[1] + ctx->fpr[0]));
        set_fpr(ctx, 2, g_f32(ctx, k + 4));
        set_fpr(ctx, 1, g_f32(ctx, sp + 0x24));
        set_fpr(ctx, 0, g_f32(ctx, k + 8));
        set_fpr(ctx, 2, (float)(ctx->fpr[3] + ctx->fpr[2]));
        write_f32(ctx, sp + 0x10, ctx->fpr[4]);
        set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
        write_f32(ctx, sp + 0x14, ctx->fpr[2]);
        write_f32(ctx, sp + 0x18, ctx->fpr[0]);
    }
    guest_call(ctx, PSO3_Render_CullBackOn_8009EC04);                                              /* Render_CullBackOn */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - UL_CP_SHADOW_RANGE));
    guest_call(ctx, PSO3_Shadow_DrawSpotShadow, self, cam, sp + 0x10);                        /* Shadow_DrawSpotShadow */
    {
        const u32 r5 = g_u32(ctx, g_u32(ctx, G_MAP_NS2_BML) + STAGECOMP_PROPS);
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - UL_CP_SHADOW_RANGE));
        guest_call(ctx, PSO3_Nj_DrawTreeFade, self, g_u32(ctx, r5 + SEPROP_ROW7_OBJ), g_u32(ctx, r5 + SEPROP_ROW8_OBJ), 0);  /* Nj_DrawTreeFade */
    }
    guest_call(ctx, PSO3_Render_CullOff_8009EBBC);                                              /* Render_CullOff */
    guest_call(ctx, PSO3_Nj_DrawObject_80389B50, g_u32(ctx, root + SEPROP_ROW2_OBJ));                     /* Nj_DrawObject */

    {
        const u32 g38 = g_u32(ctx, root + SEPROP_ROW3_OBJ);
        const u32 g48 = g_u32(ctx, root + SEPROP_ROW4_OBJ);
        u32 idx = 0, node;
        u32 a, b;
        /* list 1 (group 0x38, first sub-list): model 0x68, fctiwz at 0x28, magic at 0x30 */
        a = g_u32(ctx, g38 + NJOBJ_CHILD);
        for (node = g_u32(ctx, a + NJOBJ_CHILD); node; node = g_u32(ctx, node + NJOBJ_SIBLING), idx++)
            a101g1_plant(ctx, self, sp, node, idx, SEPROP_ROW6_OBJ, STK_UL_FCTIW_A, STK_UL_FCTIW_B, 0);
        /* list 2 (group 0x38, second sub-list): model 0x98 */
        b = g_u32(ctx, a + NJOBJ_SIBLING);
        for (node = g_u32(ctx, b + NJOBJ_CHILD); node; node = g_u32(ctx, node + NJOBJ_SIBLING), idx++)
            a101g1_plant(ctx, self, sp, node, idx, SEPROP_ROW9_OBJ, STK_UL_FCTIW_B, STK_UL_FCTIW_A, 1);
        /* list 3 (group 0x48, first sub-list): model 0x68 */
        a = g_u32(ctx, g48 + NJOBJ_CHILD);
        for (node = g_u32(ctx, a + NJOBJ_CHILD); node; node = g_u32(ctx, node + NJOBJ_SIBLING), idx++)
            a101g1_plant(ctx, self, sp, node, idx, SEPROP_ROW6_OBJ, STK_UL_FCTIW_B, STK_UL_FCTIW_A, 1);
        /* list 4 (group 0x48, second sub-list): model 0x98, direct fma scale */
        b = g_u32(ctx, a + NJOBJ_SIBLING);
        for (node = g_u32(ctx, b + NJOBJ_CHILD); node; node = g_u32(ctx, node + NJOBJ_SIBLING), idx++)
            a101g1_plant(ctx, self, sp, node, idx, SEPROP_ROW9_OBJ, STK_UL_FCTIW_B, STK_UL_FCTIW_A, 0);
        /* list 5 (group 8): poles without scale, model 0x18 */
        {
            u32 off = idx * UNGUIS_VEC_STRIDE;
            const u32 g8 = g_u32(ctx, root + SEPROP_ROW0_OBJ);
            for (node = g_u32(ctx, g8 + NJOBJ_CHILD); node; node = g_u32(ctx, node + NJOBJ_SIBLING), off += UNGUIS_VEC_STRIDE) {
                guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);                                  /* Nj_PushMatrix */
                guest_call(ctx, PSO3_Nj_Translate_80388288, node + NJOBJ_POSITION);                        /* Nj_Translate */
                guest_call(ctx, PSO3_Nj_RotateXYZ_80388080, node + NJOBJ_ANGLES, 0);                  /* Nj_RotateXYZ */
                guest_call(ctx, PSO3_Object_Get28And24, g_u32(ctx, self + UNGUIS_VECS) + off, sp + STK_UL_YAW, sp + STK_UL_PITCH);  /* Object_Get28And24 */
                guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, g_u32(ctx, sp + STK_UL_YAW));           /* Nj_RotateY */
                set_fpr(ctx, 0, (float)((double)g_f32(ctx, GUEST_R2 - UL_CP_UNITS_PER_DEG) * (double)g_f32(ctx, sp + STK_UL_PITCH)));
                a101g1_fctiwz_store(ctx, ctx->fpr[0], sp + STK_UL_FCTIW_B);
                guest_call(ctx, PSO3_Nj_RotateX_80387D2C, 0, g_u32(ctx, sp + STK_UL_FCTIW_B + 4));        /* Nj_RotateX */
                guest_call(ctx, PSO3_Nj_RotateY_80387898, 0, (u32)(-g_s32(ctx, sp + STK_UL_YAW)));   /* Nj_RotateY */
                guest_call(ctx, PSO3_Nj_DrawModel_80389BF0, g_u32(ctx, g_u32(ctx, root + SEPROP_ROW1_OBJ) + NJOBJ_MODEL));  /* Nj_DrawModel */
                guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                  /* Nj_PopMatrix */
            }
        }
    }
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);                                              /* Nj_PopMatrix */
    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_EF_BONE_TEXLIST));                  /* Nj_SetTexList */
    guest_call(ctx, PSO3_Nj_SetTextureNum_80388E3C, 0);                                           /* Nj_SetTextureNum */
    guest_call(ctx, PSO3_BoardCursor_DrawPulse, g_u32(ctx, self + UNGUIS_SWARM));                     /* BoardCursor_DrawPulse */
    port_frame_leave(ctx, 0x90);
}

/** 80233818 PSO3_StageComp_UnguisLapisProp_Dtor (36 instructions). Destroys the vector array, the particle swarm and
 *  the 5 sub-objects, then the Prop base; frees self when the delete flag (s16 r4) is positive. Returns self. */
void port_StageComp_UnguisLapisProp_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_UNGUISLAPIS_PROP_VTABLE /* lis -0x7fb8; addi -0x55a8 */);
        guest_call(ctx, SDK___destroy_new_array, g_u32(ctx, self + UNGUIS_VECS), PSO3_SysFree_Thunk24 /* lis -0x7fe2; addi 0x1690 */);
        guest_call(ctx, PSO3_Object_DeleteAndSysFree2, g_u32(ctx, self + UNGUIS_SWARM), 1);              /* Object_DeleteAndSysFree2 */
        guest_call(ctx, SDK___destroy_arr, self + UNGUIS_EMITTERS, PSO3_TWaveEmitter_Dtor /* lis -0x7fe2; addi 0x1f30 */, UNGUIS_EMITTER_STRIDE, 5);
        guest_call(ctx, PSO3_StageComp_Prop_Dtor, self, 0);                                 /* Prop_Dtor */
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);                 /* SysFree */
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/** 802338A8 PSO3_StageComp_UnguisLapisProp_Ctor (205 instructions). Builds the prop: 5 sub-objects, the particle swarm,
 *  20 random table entries (rand scaled, truncated, mod 20), then one 0x38-byte entry per placed object of the four
 *  stage lists (positions copied from the list nodes; the last list's entries get field 0x34 = 1). Returns self. */
void port_StageComp_UnguisLapisProp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x60);
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self, arg4);                                  /* Prop_Ctor */
    g_w32(ctx, self + OBJ_VTABLE, G_UNGUISLAPIS_PROP_VTABLE /* lis -0x7fb8; addi -0x55a8 */);
    guest_call(ctx, SDK___construct_array, self + UNGUIS_EMITTERS, PSO3_Obj_ApplyRandomYaw /* lis -0x7fe2; addi 0x1f88 */,
               PSO3_TWaveEmitter_Dtor /* lis -0x7fe2; addi 0x1f30 */, UNGUIS_EMITTER_STRIDE, 5);            /* __construct_array */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - UL_CP_ZERO));
    write_f32(ctx, self + UNGUIS_LAST_LEN, ctx->fpr[0]);
    {
        u32 swarm = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x64);                        /* SysAlloc */
        if (swarm) {
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - UL_CP_ONE));
            ctx->fpr[2] = ctx->fpr[1];
            swarm = guest_call(ctx, PSO3_ParticleSwarm_Init, swarm, 0x32);                 /* ParticleSwarm_Init */
        }
        g_w32(ctx, self + UNGUIS_SWARM, swarm);
    }
    for (u32 i = 0; i < 0x14; i++) {
        const u32 r = guest_call(ctx, SDK_rand);
        const double bias_sub = a101g1_i2f(ctx, sp, 8, r, G_STAGECOMP_101_I2F_BIAS_F64 /* lis -0x7fbe; addi -0x5dd8 */);
        const double f30 = g_f32(ctx, GUEST_R2 - UL_CP_RAND_NORM), f31 = g_f32(ctx, GUEST_R2 - UL_CP_RAND_SCALE);
        set_fpr(ctx, 0, (float)(f30 * bias_sub));
        set_fpr(ctx, 0, (float)(f31 * ctx->fpr[0]));
        a101g1_fctiwz_store(ctx, ctx->fpr[0], sp + 0x10);
        {
            const s32 v = g_s32(ctx, sp + 0x14);
            g_w32(ctx, self + UNGUIS_RAND_TABLE + i * 4, (u32)(v - port_div(v, 0x14) * 0x14));
        }
    }
    {
        const u32 root = g_u32(ctx, g_u32(ctx, G_MAP_NS2_BML) + STAGECOMP_PROPS);
        u32 count = 0, n;
        u32 a;
        const u32 g38 = g_u32(ctx, root + SEPROP_ROW3_OBJ), g48 = g_u32(ctx, root + SEPROP_ROW4_OBJ), g8 = g_u32(ctx, root + SEPROP_ROW0_OBJ);
        a = g_u32(ctx, g38 + NJOBJ_CHILD);
        for (n = g_u32(ctx, a + NJOBJ_CHILD); n; n = g_u32(ctx, n + NJOBJ_SIBLING)) count++;
        for (n = g_u32(ctx, g_u32(ctx, a + NJOBJ_SIBLING) + NJOBJ_CHILD); n; n = g_u32(ctx, n + NJOBJ_SIBLING)) count++;
        a = g_u32(ctx, g48 + NJOBJ_CHILD);
        for (n = g_u32(ctx, a + NJOBJ_CHILD); n; n = g_u32(ctx, n + NJOBJ_SIBLING)) count++;
        for (n = g_u32(ctx, g_u32(ctx, a + NJOBJ_SIBLING) + NJOBJ_CHILD); n; n = g_u32(ctx, n + NJOBJ_SIBLING)) count++;
        for (n = g_u32(ctx, g8 + NJOBJ_CHILD); n; n = g_u32(ctx, n + NJOBJ_SIBLING)) count++;
        {
            const u32 total = count + 1;
            u32 arr = guest_call(ctx, PSO3_OperatorNew_800A5494, total * UNGUIS_VEC_STRIDE + 0x10);
            arr = guest_call(ctx, SDK___construct_new_array, arr, PSO3_Rand_CallCRand /* lis -0x7fe2; addi 0x16cc */,
                             PSO3_SysFree_Thunk24 /* lis -0x7fe2; addi 0x1690 */, UNGUIS_VEC_STRIDE, total);   /* __construct_new_array */
            g_w32(ctx, self + UNGUIS_VECS, arr);
            g_w32(ctx, self + UNGUIS_VEC_COUNT, count);
        }
        {
            u32 idx = 0, p;
            const u32 r3root = g_u32(ctx, g_u32(ctx, G_MAP_NS2_BML) + STAGECOMP_PROPS);
            const u32 h38 = g_u32(ctx, g_u32(ctx, r3root + SEPROP_ROW3_OBJ) + NJOBJ_CHILD);
            for (p = g_u32(ctx, h38 + NJOBJ_CHILD); p; p = g_u32(ctx, p + NJOBJ_SIBLING), idx++)
                guest_call(ctx, PSO3_Vec3_Copy_ThunkM, g_u32(ctx, self + UNGUIS_VECS) + idx * UNGUIS_VEC_STRIDE, p + 8);   /* Vec3_Copy_ThunkM */
            for (p = g_u32(ctx, g_u32(ctx, h38 + NJOBJ_SIBLING) + NJOBJ_CHILD); p; p = g_u32(ctx, p + NJOBJ_SIBLING), idx++)
                guest_call(ctx, PSO3_Vec3_Copy_ThunkM, g_u32(ctx, self + UNGUIS_VECS) + idx * UNGUIS_VEC_STRIDE, p + 8);
            {
                const u32 r3b = g_u32(ctx, g_u32(ctx, G_MAP_NS2_BML) + STAGECOMP_PROPS);
                const u32 h48 = g_u32(ctx, g_u32(ctx, r3b + SEPROP_ROW4_OBJ) + NJOBJ_CHILD);
                for (p = g_u32(ctx, h48 + NJOBJ_CHILD); p; p = g_u32(ctx, p + NJOBJ_SIBLING), idx++)
                    guest_call(ctx, PSO3_Vec3_Copy_ThunkM, g_u32(ctx, self + UNGUIS_VECS) + idx * UNGUIS_VEC_STRIDE, p + 8);
                for (p = g_u32(ctx, g_u32(ctx, h48 + NJOBJ_SIBLING) + NJOBJ_CHILD); p; p = g_u32(ctx, p + NJOBJ_SIBLING), idx++)
                    guest_call(ctx, PSO3_Vec3_Copy_ThunkM, g_u32(ctx, self + UNGUIS_VECS) + idx * UNGUIS_VEC_STRIDE, p + 8);
            }
            {
                const u32 r3c = g_u32(ctx, g_u32(ctx, G_MAP_NS2_BML) + STAGECOMP_PROPS);
                u32 off = idx * UNGUIS_VEC_STRIDE;
                for (p = g_u32(ctx, g_u32(ctx, r3c + SEPROP_ROW0_OBJ) + NJOBJ_CHILD); p; p = g_u32(ctx, p + NJOBJ_SIBLING), off += UNGUIS_VEC_STRIDE) {
                    guest_call(ctx, PSO3_Vec3_Copy_ThunkM, g_u32(ctx, self + UNGUIS_VECS) + off, p + 8);
                    guest_call(ctx, PSO3_Object_Set34, g_u32(ctx, self + UNGUIS_VECS) + off, 1);           /* Object_Set34 */
                }
            }
        }
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x60);
}

/** 802345DC PSO3_StageComp_AmbientSE_Update (122 instructions). Updates wheel occlusion, scrolls the three UI vertex sets by an accumulating phase, plays the looping key sound, and counts down / re-randomizes the three random ambient sounds. */
void port_StageComp_AmbientSE_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const f64 saved_f31 = ctx->fpr[31], saved_ps1_31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x40);
    ctx->gpr[31] = self;
    /* wheel occlusion first */
    guest_call(ctx, PSO3_StageComp_AmbientSE_UpdateWheelOcclusion, self);
    /* first call: start the accumulating scroll phase at 0.0 */
    if ((s8)g_u8(ctx, SMALL_DATA(AMBSE_G_PHASE_INIT)) == 0) {
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - AMBSE_CP_ZERO));
        g_w8(ctx, SMALL_DATA(AMBSE_G_PHASE_INIT), 1);
        write_f32(ctx, SMALL_DATA(AMBSE_G_PHASE), ctx->fpr[0]);
    }
    /* phase += step; the whole part (r27) scrolls the vertices, the fraction stays in the phase */
    set_fpr(ctx, 1, g_f32(ctx, SMALL_DATA(AMBSE_G_PHASE)));
    set_fpr(ctx, 0, g_f32(ctx, SMALL_DATA(AMBSE_G_PHASE_STEP)));
    set_fpr(ctx, 1, (float)(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, SMALL_DATA(AMBSE_G_PHASE), ctx->fpr[1]);
    guest_call(ctx, 0x803846F8u);                               /* f1 -> f1 */
    a101g2_fctiw_stfd(ctx, ctx->fpr[1], sp + AMBSE_STK_FCTIW);
    g_w32(ctx, sp + AMBSE_STK_BIAS, 0x43300000u);
    ctx->fpr[1] = read_f64(ctx, AMBSE_BIAS_F64);
    set_fpr(ctx, 2, g_f32(ctx, SMALL_DATA(AMBSE_G_PHASE)));
    const u32 r27 = g_u32(ctx, sp + AMBSE_STK_FCTIW_LO);
    ctx->gpr[27] = r27;
    const u32 t3 = g_u32(ctx, SMALL_DATA(AMBSE_G_ENTRY_1));
    const u32 negShort = (u32)(s32)(s16)(u16)(0u - r27);       /* neg r0,r27; extsh r4,r0 */
    g_w32(ctx, sp + AMBSE_STK_BIAS_LO, r27 ^ 0x80000000u);
    ctx->fpr[0] = read_f64(ctx, sp + AMBSE_STK_BIAS);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] - ctx->fpr[0]));
    write_f32(ctx, SMALL_DATA(AMBSE_G_PHASE), ctx->fpr[0]);
    /* scroll the three UI vertex sets */
    guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, t3 + NJOBJ_MODEL), negShort, 0, 0x14, 1);
    guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, g_u32(ctx, SMALL_DATA(AMBSE_G_ENTRY_3)) + NJOBJ_MODEL), 0, 5, 0x15, 1);
    guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, g_u32(ctx, g_u32(ctx, SMALL_DATA(AMBSE_G_ENTRY_4)) + NJOBJ_CHILD) + NJOBJ_MODEL), 2, 0, 0x16, 1);
    /* integer scroll phase wraps at 0x200 */
    {
        u32 phase = g_u32(ctx, SMALL_DATA(AMBSE_G_SCROLL)) + r27;
        g_w32(ctx, SMALL_DATA(AMBSE_G_SCROLL), phase);
        if (!((s32)phase < 0x200)) g_w32(ctx, SMALL_DATA(AMBSE_G_SCROLL), phase - 0x200);
    }
    /* looping keyed sound owned by the constructor argument */
    guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0x00049400u /* lis 5; addi -0x6c00 */, g_u32(ctx, self + AMBSE_ARG),
               AMBSE_SE_PARAMS, 0, 1);       /* PSO3_SE_PlayKeyed */
    /* the three random ambient sounds: count down; at zero play it and draw a new random delay */
    ctx->gpr[26] = 0; ctx->gpr[30] = 0; ctx->gpr[29] = 0;
    for (u32 i = 0; i < 3; i++) {
        const u32 slot = AMBSE_TIMERS + 4 * i;
        ctx->gpr[26] = i; ctx->gpr[29] = 4 * i; ctx->gpr[30] = 0x10 * i; ctx->gpr[27] = slot;
        const u32 countdown = g_u32(ctx, self + slot);
        ctx->gpr[3] = countdown;                                      /* lwzx r3: left in r3 (the exit value when no timer expires) */
        const u32 count = countdown - 1;
        g_w32(ctx, self + slot, count);
        if ((s32)count >= 0) continue;
        const u32 ent = AMBSE_SOUND_TABLE + AMBSE_SND_STRIDE * i;
        ctx->gpr[28] = ent;
        guest_call(ctx, PSO3_SE_Play_80130608, g_u32(ctx, ent), 0, g_u32(ctx, ent + 4), 0);
        set_fpr(ctx, 31, g_f32(ctx, ent + AMBSE_SND_MIN));
        const u32 rnd = guest_call(ctx, SDK_rand);
        set_fpr(ctx, 0, g_f32(ctx, ent + AMBSE_SND_MAX));
        ctx->gpr[3] = rnd ^ 0x80000000u;                        /* xoris r3, r3, 0x8000 */
        g_w32(ctx, sp + AMBSE_STK_BIAS_LO, rnd ^ 0x80000000u);
        ctx->fpr[3] = read_f64(ctx, AMBSE_BIAS_F64);
        set_fpr(ctx, 1, (float)(ctx->fpr[0] - ctx->fpr[31]));
        g_w32(ctx, sp + AMBSE_STK_BIAS, 0x43300000u);
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - AMBSE_CP_RAND_NORM));
        ctx->fpr[0] = read_f64(ctx, sp + AMBSE_STK_BIAS);
        set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[3]));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - AMBSE_CP_FRAMES));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
        fmadds_to_fpr(ctx, 1, 1, 2, 31);
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
        a101g2_fctiw_stfd(ctx, ctx->fpr[0], sp + AMBSE_STK_FCTIW);
        g_w32(ctx, self + slot, g_u32(ctx, sp + AMBSE_STK_FCTIW_LO));
    }
    ctx->gpr[26] = 3;
    guest_call(ctx, SDK_PPCSync);
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_ps1_31;
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x40);
}

/** 80234EE8 PSO3_StageComp_AmbientSE_Render (40 instructions). Binds the shadow texture and texlist, disables fog, draws the blinking lights, node chain, shadowed prop, two spinners and the base model, re-enables fog. */
void port_StageComp_AmbientSE_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_Shadow_BindTexture);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, SMALL_DATA(AMBSE_G_TEXLIST_A)));
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    guest_call(ctx, PSO3_StageComp_AmbientSE_DrawBlinkingLights, self);                         /* DrawBlinkingLights */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x40C0));
    guest_call(ctx, PSO3_StageComp_AmbientSE_DrawNodeChain, self, g_u32(ctx, SMALL_DATA(AMBSE_G_ENTRY_0)),
               G_AMBSE_ZERO_VEC /* lis -0x7fbe; addi -0x59cc */, 0);  /* DrawNodeChain */
    guest_call(ctx, PSO3_StageComp_AmbientSE_DrawShadowedProp, self, G_AMBSE_ZERO_VEC /* lis -0x7fbe; addi -0x59cc */);   /* DrawShadowedProp */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x40C0));
    guest_call(ctx, PSO3_StageComp_AmbientSE_DrawSpinnerB, self, G_AMBSE_SPINNER_VEC /* lis -0x7fbe; addi -0x59b4 */);   /* DrawSpinnerB */
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x40C0));
    guest_call(ctx, PSO3_StageComp_AmbientSE_DrawSpinnerA, self, G_AMBSE_SPINNER_VEC /* lis -0x7fbe; addi -0x59b4 */);   /* DrawSpinnerA */
    guest_call(ctx, PSO3_StageComp_AmbientSE_DrawBaseModel, self);                         /* DrawBaseModel */
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80234F88 PSO3_StageComp_AmbientSE_Dtor (22 instructions). Sets the vtable, runs the Prop base dtor and frees the object when flags > 0. */
void port_StageComp_AmbientSE_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_STAGECOMP_AMBIENTSE_VTABLE /* lis -0x7fb8; addi -0x538c */);
        guest_call(ctx, PSO3_StageComp_Prop_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80234FE0 PSO3_StageComp_AmbientSE_Ctor (97 instructions). Prop ctor, vtable, stores arg at +0x14, three random sound countdowns at +0x28.., copies a 60-byte template to the stack and creates the lens flare into +0x10; returns self. */
void port_StageComp_AmbientSE_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg = ctx->gpr[4];
    const u32 saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    f64 saved_fpr[4] = { ctx->fpr[28], ctx->fpr[29], ctx->fpr[30], ctx->fpr[31] };
    f64 saved_ps1[4] = { ctx->ps1[28], ctx->ps1[29], ctx->ps1[30], ctx->ps1[31] };
    const u32 sp = port_frame_enter(ctx, 0xC0);
    ctx->gpr[31] = self;
    ctx->gpr[25] = arg;
    /* Prop base ctor, vtable, constructor argument */
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - AMBSE_CP_ZERO));
    g_w32(ctx, self + OBJ_VTABLE, G_STAGECOMP_AMBIENTSE_VTABLE /* lis -0x7fb8; addi -0x538c */);
    set_fpr(ctx, 30, g_f32(ctx, GUEST_R2 - AMBSE_CP_RAND_NORM));
    g_w32(ctx, self + AMBSE_ARG, arg);
    ctx->gpr[27] = AMBSE_SOUND_TABLE;
    a101g2_fctiw_stfd(ctx, ctx->fpr[1], sp + AMBSE_CTOR_STK_BIAS);
    ctx->gpr[25] = 0;
    ctx->fpr[29] = read_f64(ctx, AMBSE_BIAS_F64);
    ctx->gpr[30] = 0;
    write_f32(ctx, self + 0x1C, ctx->fpr[1]);
    ctx->gpr[29] = 0;
    const u32 r0 = g_u32(ctx, sp + AMBSE_CTOR_STK_BIAS_LO);
    ctx->gpr[28] = 0x43300000u;
    set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - AMBSE_CP_FRAMES));
    g_w32(ctx, self + 0x18, r0);
    write_f32(ctx, self + 0x34, ctx->fpr[1]);
    /* first countdown of each of the three random ambient sounds: (min + (max - min) * rand) * 30 frames */
    for (u32 i = 0; i < 3; i++) {
        const u32 ent = ctx->gpr[27] + ctx->gpr[29];
        ctx->gpr[26] = ent;
        set_fpr(ctx, 28, g_f32(ctx, ent + AMBSE_SND_MIN));
        const u32 rnd = guest_call(ctx, SDK_rand);
        set_fpr(ctx, 0, g_f32(ctx, ent + AMBSE_SND_MAX));
        g_w32(ctx, sp + AMBSE_CTOR_STK_BIAS_LO, rnd ^ 0x80000000u);
        ctx->gpr[25] = i + 1;
        const u32 slot = ctx->gpr[30] + AMBSE_TIMERS;
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[28]));
        g_w32(ctx, sp + AMBSE_CTOR_STK_BIAS, ctx->gpr[28]);
        ctx->gpr[30] += 4;
        ctx->gpr[29] += AMBSE_SND_STRIDE;
        ctx->fpr[1] = read_f64(ctx, sp + AMBSE_CTOR_STK_BIAS);
        set_fpr(ctx, 1, (float)(ctx->fpr[1] - ctx->fpr[29]));
        set_fpr(ctx, 1, (float)(ctx->fpr[30] * ctx->fpr[1]));
        fmadds_to_fpr(ctx, 0, 0, 1, 28);
        set_fpr(ctx, 0, (float)(ctx->fpr[31] * ctx->fpr[0]));
        a101g2_fctiw_stfd(ctx, ctx->fpr[0], sp + AMBSE_CTOR_STK_FCTIW);
        const u32 val = g_u32(ctx, sp + AMBSE_CTOR_STK_FCTIW_LO);
        ctx->gpr[3] = val;
        g_w32(ctx, self + slot, val);
    }
    /* build the lens flare description on the stack and create the flare */
    /* copy a 15-word template (0x8041A694.., lis -0x7fbe; addi -0x596c) to sp+8..sp+0x40 */
    for (u32 k = 0; k < 7; k++) {
        g_w32(ctx, sp + 8 + 8 * k, g_u32(ctx, G_AMBIENT_SE_CTOR_INIT_TEMPLATE + 8 * k));
        g_w32(ctx, sp + 0x0C + 8 * k, g_u32(ctx, 0x8041A698u + 8 * k));
    }
    g_w32(ctx, sp + 0x40, g_u32(ctx, 0x8041A6CCu));
    const u32 tmpl = AMBSE_TPL_FLARE_POS;
    const u32 t0 = g_u32(ctx, tmpl), t1 = g_u32(ctx, tmpl + 4), t2 = g_u32(ctx, tmpl + 8);
    g_w32(ctx, sp + AMBSE_CTOR_STK_FLARE_POS, t0);
    g_w32(ctx, sp + AMBSE_CTOR_STK_FLARE_POS + 4, t1);
    g_w32(ctx, sp + AMBSE_CTOR_STK_FLARE_POS + 8, t2);
    const u32 flare = guest_call(ctx, PSO3_TEF_LensFlare_Create, sp + AMBSE_CTOR_STK_FLARE, t1, t0, tmpl);
    g_w32(ctx, self + AMBSE_FLARE, flare);
    ctx->gpr[3] = self;
    for (int j = 0; j < 4; j++) { ctx->fpr[28 + j] = saved_fpr[j]; ctx->ps1[28 + j] = saved_ps1[j]; }
    ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0xC0);
}

/** 802351E4 PSO3_Model_LoadPvmAndBin (64 instructions). Loads two PVM texture files and the stage BIN model, stores their handles and the six model entries in small data, finds the first node without a child pointer, and resets the scroll phase to -8. */
void port_Model_LoadPvmAndBin(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    /* load the two PVM texture files */
    u32 r3 = guest_call(ctx, PSO3_LoadPvmFileTls, g_u32(ctx, SMALL_DATA(AMBSE_G_PVM_NAME_A)));
    g_w32(ctx, SMALL_DATA(AMBSE_G_TEXLIST_A), r3);
    r3 = guest_call(ctx, PSO3_LoadPvmFileTls, g_u32(ctx, SMALL_DATA(AMBSE_G_PVM_NAME_B)));
    g_w32(ctx, SMALL_DATA(AMBSE_G_TEXLIST_B), r3);
    guest_call(ctx, PSO3_Global_SetIfNull, r3);
    /* allocate and load the stage BIN model */
    u32 model = guest_call(ctx, PSO3_SysAlloc_8002C654, 0x444);
    if (model)
        model = guest_call(ctx, PSO3_TBinModel_LoadByName_8001C990, model, 1, G_PTR_STR_MAP_KU4_BML /* BIN file name */, 0, 0, 0, 0);
    g_w32(ctx, SMALL_DATA(AMBSE_G_BIN_MODEL), model);
    /* entry 0 and entries 1..5 */
    r3 = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, model, 0);
    g_w32(ctx, SMALL_DATA(AMBSE_G_ENTRY_0), r3);
    static const s16 slotOff[5] = { AMBSE_G_ENTRY_1, AMBSE_G_ENTRY_2, AMBSE_G_ENTRY_3, AMBSE_G_ENTRY_4, AMBSE_G_ENTRY_5 };
    for (u32 k = 1; k <= 5; k++) {
        r3 = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, SMALL_DATA(AMBSE_G_BIN_MODEL)), k);
        g_w32(ctx, SMALL_DATA(slotOff[k - 1]), r3);
    }
    /* walk the entry-0 chain, remember the last node without a child pointer */
    r3 = g_u32(ctx, g_u32(ctx, SMALL_DATA(AMBSE_G_ENTRY_0)) + NJOBJ_CHILD);
    while (r3 != 0) {
        if (g_u32(ctx, r3 + NJOBJ_MODEL) == 0) g_w32(ctx, SMALL_DATA(AMBSE_G_LEAF_NODE), r3);
        r3 = g_u32(ctx, r3 + NJOBJ_SIBLING);
    }
    /* reset the UI scroll phase */
    g_w32(ctx, SMALL_DATA(AMBSE_G_SCROLL), (u32)-8);
    ctx->gpr[3] = r3;
    port_frame_leave(ctx, 0x10);
}

/** 80256054 PSO3_StageComp_FlashLight_Dtor (31 instructions). Clears the light slot, sets the global flag to 2, turns
 *  the gx light (id [self+4]+1) off, runs the Root dtor and frees self when the s16 flag is positive. Returns self. */
void port_StageComp_FlashLight_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_STAGECOMP_FLASHLIGHT_VTABLE /* lis -0x7fb8; addi -0x2a60 */);
        guest_call(ctx, PSO3_StageComp_FlashLight_ClearSlot, g_u32(ctx, self + FLASHLIGHT_SLOT));                 /* FlashLight_ClearSlot */
        g_w32(ctx, G_NJ_ATTN_FN, 2);
        guest_call(ctx, 0x8038DAC0u, g_u32(ctx, self + FLASH_INDEX) + 1, 0);             /* (gjLight enable/disable) */
        guest_call(ctx, PSO3_StageComp_Root_Dtor, self, 0);                                 /* Root_Dtor */
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);                 /* SysFree */
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x10);
}

/** 802560D0 PSO3_StageComp_FlashLight_Ctor (126 instructions). Initialises the flashlight from 4 rand() draws
 *  (position/angle floats at +0x14..+0x44, a copied Vec3 at +0x28). Returns self. */
void port_StageComp_FlashLight_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], arg4 = ctx->gpr[4];
    const u32 BIAS = G_BIAS_8041AF50;      /* lis -0x7fbe; addi -0x50b0 */
    const u32 sp = port_frame_enter(ctx, 0x40);
    /* Root ctor, vtable, global attenuation mode 1, then four rand() draws set the light parameters */
    guest_call(ctx, PSO3_StageComp_Root_Ctor, self, arg4);                                  /* Root_Ctor */
    g_w32(ctx, self + OBJ_VTABLE, G_STAGECOMP_FLASHLIGHT_VTABLE /* lis -0x7fb8; addi -0x2a60 */);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - FLASH_CP_300));
    g_w32(ctx, G_NJ_ATTN_FN, 1);
    write_f32(ctx, self + FLASHLIGHT_F_20, ctx->fpr[0]);
    {   /* rand #1 -> +0x1C */
        const u32 r = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 0xC, r ^ 0x80000000u);
        g_w32(ctx, sp + 8, 0x43300000u);
        set_fpr(ctx, 3, read_f64(ctx, BIAS));
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - FLASH_CP_RAND_NORM));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - FLASH_CP_120));
        set_fpr(ctx, 3, (float)(read_f64(ctx, sp + 8) - ctx->fpr[3]));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - FLASH_CP_HALF));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
        set_fpr(ctx, 2, -ctx->fpr[2]);
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] * ctx->fpr[1]));
        write_f32(ctx, self + FLASH_OFF_X, ctx->fpr[0]);
    }
    {   /* rand #2 -> +0x24, +0x18, +0x14, Vec3_Copy(+0x28) */
        const u32 r = guest_call(ctx, SDK_rand);
        g_w32(ctx, sp + 0x14, r ^ 0x80000000u);
        g_w32(ctx, sp + 0x10, 0x43300000u);
        set_fpr(ctx, 1, read_f64(ctx, BIAS));
        set_fpr(ctx, 0, read_f64(ctx, sp + 0x10));
        set_fpr(ctx, 3, g_f32(ctx, GUEST_R2 - FLASH_CP_RAND_NORM));
        set_fpr(ctx, 4, (float)(ctx->fpr[0] - ctx->fpr[1]));
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - FLASH_CP_120));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - FLASH_CP_HALF));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - FLASH_CP_0_3));
        set_fpr(ctx, 3, (float)(ctx->fpr[3] * ctx->fpr[4]));
        set_fpr(ctx, 3, -ctx->fpr[3]);
        set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
        set_fpr(ctx, 1, (float)(ctx->fpr[1] * ctx->fpr[2]));
        write_f32(ctx, self + FLASH_OFF_Z, ctx->fpr[1]);
        write_f32(ctx, self + FLASH_REF_BRIGHT_GOAL, ctx->fpr[0]);
        write_f32(ctx, self + FLASH_REF_BRIGHT, ctx->fpr[0]);
        guest_call(ctx, PSO3_Vec3_Copy_8000EF4C, self + FLASH_COLOR, G_FLASH_RESET_VEC_B /* Vec3 (0.3, 0, 0.3) */);   /* Vec3_Copy */
    }
    {   /* rand #3 -> +0x38, +0x34, +0x10 = 0, +0x3C = 0 */
        const u32 r = guest_call(ctx, SDK_rand);
        const u32 n = g_u32(ctx, self + FLASH_INDEX) + 1;
        g_w32(ctx, sp + 0x1C, r ^ 0x80000000u);
        g_w32(ctx, sp + 0x18, 0x43300000u);
        set_fpr(ctx, 4, read_f64(ctx, BIAS));
        set_fpr(ctx, 0, read_f64(ctx, sp + 0x18));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - FLASH_CP_RAND_NORM));
        set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[4]));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - FLASH_CP_HALF));
        g_w32(ctx, sp + 0x24, n ^ 0x80000000u);
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - FLASH_CP_0_3));
        g_w32(ctx, sp + 0x20, 0x43300000u);
        a101g1_fnmsubs(ctx, 1, 1, 3, 0);
        set_fpr(ctx, 0, read_f64(ctx, sp + 0x20));
        set_fpr(ctx, 1, (float)(ctx->fpr[2] * ctx->fpr[1]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[4]));
        fmadds_to_fpr(ctx, 0, 2, 0, 1);
        write_f32(ctx, self + FLASH_DRIFT_GOAL, ctx->fpr[0]);
        write_f32(ctx, self + FLASH_DRIFT, ctx->fpr[0]);
        g_w32(ctx, self + FLASH_TIMER, 0);
        g_w32(ctx, self + FLASH_STATE, 0);
    }
    {   /* rand #4 -> +0x44, +0x40 */
        const u32 r = guest_call(ctx, SDK_rand);
        const u32 n = 5 - g_u32(ctx, self + FLASH_INDEX);                                /* subfic r0, r0, 5 */
        g_w32(ctx, sp + 0x2C, r ^ 0x80000000u);
        g_w32(ctx, sp + 0x28, 0x43300000u);
        set_fpr(ctx, 4, read_f64(ctx, BIAS));
        set_fpr(ctx, 0, read_f64(ctx, sp + 0x28));
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - FLASH_CP_RAND_NORM));
        set_fpr(ctx, 3, (float)(ctx->fpr[0] - ctx->fpr[4]));
        set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - FLASH_CP_HALF));
        g_w32(ctx, sp + 0x34, n ^ 0x80000000u);
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - FLASH_CP_10));
        g_w32(ctx, sp + 0x30, 0x43300000u);
        a101g1_fnmsubs(ctx, 3, 1, 3, 0);
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - FLASH_CP_6_5));
        set_fpr(ctx, 0, read_f64(ctx, sp + 0x30));
        set_fpr(ctx, 2, (float)(ctx->fpr[2] * ctx->fpr[3]));
        set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[4]));
        fmadds_to_fpr(ctx, 0, 1, 0, 2);
        write_f32(ctx, self + FLASH_SPOT_CUTOFF_GOAL, ctx->fpr[0]);
        write_f32(ctx, self + FLASH_SPOT_CUTOFF, ctx->fpr[0]);
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x40);
}

/** 802568A8 PSO3_StageComp_Prop_80256ae8_Update (103 instructions). For each of the 3 prop slots (table via GetPropByIndex)
 *  runs the attached object's vtable: slot 0x1C or 0x18 (with a mode-dependent float in f1, mode = [r13-0x4340]),
 *  then slot 0x10, copies the prop's floats 0/8 and sets the object's vector (0xC..0x14) from a counter-derived value. */
void port_StageComp_Prop_80256ae8_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    for (u32 i = 0; i < 3; i++) {
        const u32 prop = guest_call(ctx, PSO3_StageComp_Prop_80256ae8_GetPropByIndex, self, i);                /* GetPropByIndex */
        if (!prop) continue;
        const u32 obj = g_u32(ctx, self + PROP3_ATTACHED + i * 4);                       /* r28 */
        /* run the attached object slot 0x1C, or slot 0x18 with a mode-dependent float */
        if (guest_call(ctx, PSO3_StageComp_Prop_80256ae8_Get_3C, prop) != 0) {                         /* Get_3C */
            const s32 mode = g_s32(ctx, SMALL_DATA(P3_G_MODE));
            if (mode == 0) {
                a101g1_vcall(ctx, obj, ATTACHED_VTABLE, ATTACHED_VT_SLOT_1C);
            } else {
                u32 k;
                if (mode == 1) k = P3_CP_0_4;
                else if (mode == 2) k = P3_CP_0_7;
                else k = P3_CP_ONE;                                               /* 3, >= 4 and negative modes */
                set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - k));
                a101g1_vcall(ctx, obj, ATTACHED_VTABLE, ATTACHED_VT_SLOT_18);
            }
        } else {
            a101g1_vcall(ctx, obj, ATTACHED_VTABLE, ATTACHED_VT_SLOT_1C);
        }
        /* then slot 0x10, and copy the prop position floats to the object */
        a101g1_vcall(ctx, obj, ATTACHED_VTABLE, ATTACHED_VT_SLOT_10);
        {
            const u32 p = guest_call(ctx, PSO3_StageComp_Prop_80256ae8_GetPtr_1C, prop);                  /* GetPtr_1C */
            guest_call(ctx, PSO3_Object_CopyFloats0And8, obj, p);                              /* Object_CopyFloats0And8 */
        }
        /* set the object vector from a value derived from the prop counter */
        {
            const u32 v = guest_call(ctx, PSO3_StageComp_Prop_80256ae8_Get_04, prop);                  /* Get_04 */
            g_w32(ctx, sp + 0xC, v ^ 0x80000000u);
            g_w32(ctx, sp + 8, 0x43300000u);
            set_fpr(ctx, 3, read_f64(ctx, G_F64_INT2F_SIGNED_BIAS_AF70 /* f64 conversion bias */));
            set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - P3_CP_HALF));
            set_fpr(ctx, 2, read_f64(ctx, sp + 8));
            set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - P3_CP_TWO));
            set_fpr(ctx, 3, (float)(ctx->fpr[2] - ctx->fpr[3]));
            set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - P3_CP_ONE));
            a101g1_fnmsubs(ctx, 1, 1, 3, 0);
            ctx->fpr[3] = ctx->fpr[1];
            guest_call(ctx, PSO3_StageComp_Prop_80256ae8_SetVec_0C, obj);                                 /* SetVec_0C (f1,f2,f3) */
        }
    }
    port_frame_leave(ctx, 0x30);
}

/** 80256A44 PSO3_StageComp_Prop_80256ae8_Dtor (41 instructions). Deletes the 3 attached objects (vtable slot 8 with
 *  r4 = 1, field cleared), runs the Prop dtor and frees self when the s16 flag is positive. Returns self. */
void port_StageComp_Prop_80256ae8_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flag = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_VTABLE_STAGE_COMP_PROP2 /* lis -0x7fb8; addi -0x29e8 */);
        for (u32 i = 0; i < 3; i++) {
            const u32 obj = g_u32(ctx, self + PROP3_ATTACHED + i * 4);
            if (obj) {
                a101g1_vcall4(ctx, obj, ATTACHED_VTABLE, 8, 1);
                g_w32(ctx, self + PROP3_ATTACHED + i * 4, 0);
            }
        }
        guest_call(ctx, PSO3_StageComp_Prop_Dtor, self, 0);                                 /* Prop_Dtor */
        if ((s16)flag > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);                 /* SysFree */
    }
    ctx->gpr[3] = self;
    port_frame_leave(ctx, 0x20);
}

/* StageComp fields (named in readability round 3). */
enum {
    TOWER_TAB_UV_MESHES = 0x68,   /* part table: u32[5] meshes whose UV arrays scroll */
    TOWER_TAB_SE_PARAMS_A = 0xEC,   /* part table: 12-byte parameter block for SE_PlayKeyed */
    TOWER_TAB_SE_PARAMS_B = 0xF8,   /* part table: second 12-byte parameter block for SE_PlayKeyed */
};

/** 8027FC48 PSO3_StageComp_TowerProp_Update (90 instructions). Scrolls the UV arrays of five tower meshes, advances the phase counter / angle, and plays four sounds at the prop's position. */
void port_StageComp_TowerProp_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x30);
    const u32 base = G_TOWER_PART_TABLE;                               /* lis -0x7fb8; addi -0x13e8 */
    ctx->gpr[31] = base;
    ctx->gpr[30] = self;
    ctx->gpr[28] = base + TOWER_TAB_UV_MESHES;
    /* scroll the UV arrays of the five tower meshes: first three, then two with the second scroll pair */
    for (u32 i = 0; i < 3; i++) {
        ctx->gpr[27] = i; ctx->gpr[29] = 4 * i;
        guest_call(ctx, PSO3_Mesh_OffsetUVArrays_Thunk_801B37B8, g_u32(ctx, base + TOWER_TAB_UV_MESHES + 4 * i),
                   (u32)g_s16(ctx, G_TOWERPROP_UV_SCROLL_U_A), (u32)g_s16(ctx, G_TOWERPROP_UV_SCROLL_V_A));   /* PSO3_Mesh_OffsetUVArrays_Thunk */
    }
    for (u32 i = 3; i < 5; i++) {
        ctx->gpr[27] = i; ctx->gpr[29] = 4 * i;
        guest_call(ctx, PSO3_Mesh_OffsetUVArrays_Thunk_801B37B8, g_u32(ctx, base + TOWER_TAB_UV_MESHES + 4 * i),
                   (u32)g_s16(ctx, G_TOWERPROP_UV_SCROLL_U_B), (u32)g_s16(ctx, G_TOWERPROP_UV_SCROLL_V_B));
    }
    /* tick counter and speed; angle += speed * rate * (65536/360) */
    ctx->gpr[27] = 5; ctx->gpr[29] = 0x14;
    ctx->gpr[4] = g_u32(ctx, self + TOWER_TICK);
    g_w32(ctx, self + TOWER_TICK, ctx->gpr[4] + 1);
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - TOWER_CP_UNITS_PER_DEG));
    set_fpr(ctx, 0, g_f32(ctx, SMALL_DATA(TOWER_G_SPEED)));
    write_f32(ctx, self + TOWER_SPEED, ctx->fpr[0]);
    set_fpr(ctx, 1, g_f32(ctx, SMALL_DATA(TOWER_G_RATE)));
    set_fpr(ctx, 0, g_f32(ctx, self + TOWER_SPEED));
    const u32 angle = g_u32(ctx, self + TOWER_ANGLE);
    set_fpr(ctx, 0, (float)(ctx->fpr[1] * ctx->fpr[0]));
    set_fpr(ctx, 0, (float)(ctx->fpr[2] * ctx->fpr[0]));
    a101g2_fctiw_stfd(ctx, ctx->fpr[0], sp + AMBSE_STK_FCTIW);
    g_w32(ctx, self + TOWER_ANGLE, angle + g_u32(ctx, sp + AMBSE_STK_FCTIW_LO));
    set_fpr(ctx, 1, g_f32(ctx, self + TOWER_SPEED_SCALED));
    set_fpr(ctx, 0, g_f32(ctx, self + TOWER_SPEED));
    set_fpr(ctx, 0, (float)(ctx->fpr[1] + ctx->fpr[0]));
    write_f32(ctx, self + TOWER_SPEED_SCALED, ctx->fpr[0]);
    /* four sounds at the prop (keyed ids 0x40049400, 0x40049E02, and 0x40049E03 at two offsets) */
    u32 id = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);
    guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0x40049400u /* lis 0x4005; addi -0x6c00 */, id, 0, 0, 0);
    id = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);
    guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0x40049E02u /* lis 0x4005; addi -0x61fe */, id, 0, 0, 0);
    id = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);
    guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0x40049E03u /* lis 0x4005; addi -0x61fd */, id, base + TOWER_TAB_SE_PARAMS_A, 0, 0);
    id = guest_call(ctx, PSO3_Obj_GetWord0_801DEA04, self);
    guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0x40049E03u /* lis 0x4005; addi -0x61fd */, id, base + TOWER_TAB_SE_PARAMS_B, 0, 0);
    ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x30);
}

/** 80280620 PSO3_StageComp_TowerProp_Dtor (22 instructions). Sets the vtable, runs the Prop base dtor and frees the object when flags > 0. */
void port_StageComp_TowerProp_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_TOWERPROP_VTABLE /* lis -0x7fb8; addi -0x12e4 */);
        guest_call(ctx, PSO3_StageComp_Prop_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802807B0 PSO3_TwoBufferObj_ReleaseAndDtor3 (31 instructions). Destroys the five global two-buffer objects (clearing their slots) and releases the global bin model, clearing its slot. */
void port_TwoBufferObj_ReleaseAndDtor3(CPUState* ctx) {
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    (void)sp;
    const u32 table = G_MODEL_INDEXED_TABLE;                              /* lis -0x7fb8; addi -0x1380 */
    ctx->gpr[31] = 0; ctx->gpr[30] = 0; ctx->gpr[28] = 0; ctx->gpr[29] = table;
    for (u32 i = 0; i < 5; i++) {
        ctx->gpr[28] = i; ctx->gpr[31] = 4 * i;
        ctx->gpr[3] = g_u32(ctx, table + 4 * i);
        if (ctx->gpr[3] != 0) {
            guest_call(ctx, PSO3_TwoBufferObj_Dtor, ctx->gpr[3], 1);
            g_w32(ctx, table + 4 * i, 0);
        }
    }
    ctx->gpr[3] = g_u32(ctx, G_SD_INDEXED_MESH_MODEL);
    if (ctx->gpr[3] != 0) {
        guest_call(ctx, PSO3_TBinModel_Release, ctx->gpr[3], 1);
        g_w32(ctx, G_SD_INDEXED_MESH_MODEL, 0);
    }
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80297744 PSO3_StageComp_CyberDisp_Render (98 instructions). When the global flag has bit 0x20 and the battle global exists, draws the cyber display: for each grid cell whose byte & 0xF0 == 0x50, positions via the battle global's vtable method +0x2C and draws the model plus the unlit object. */
void port_StageComp_CyberDisp_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    u32 saved_r[7];
    for (u32 i = 0; i < 7; i++) saved_r[i] = ctx->gpr[25 + i];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[25] = self;
    const u32 flags = guest_call(ctx, PSO3_Obj_Get1C_8001E930, G_GAME_SPECIALCAM_OBJ /* lis -0x7fb5; addi -0x5d6c */);
    if ((flags & 0x20) != 0) {
        const u32 bg = guest_call(ctx, PSO3_Battle_GetGlobal4900, 0xFFFFFFFFu);
        ctx->gpr[26] = bg;
        if (bg != 0) {
            guest_call(ctx, PSO3_Render_CullBackOn_8009EC04);
            guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, G_CYBER_TEXLIST));
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            const u32 grid = G_GAME_STATE;                       /* lis -0x7fb1; addi -0x4098 */
            const s32 rows = (s8)g_u8(ctx, grid + GRID_ROWS), cols = (s8)g_u8(ctx, grid + GRID_COLS);
            const u32 obj = grid + GRID_CELLS_OBJ;
            ctx->gpr[28] = (u32)rows; ctx->gpr[27] = (u32)cols; ctx->gpr[30] = obj;
            for (s32 y = 0; y < rows; y++) {
                ctx->gpr[31] = (u32)y;
                for (s32 x = 0; x < cols; x++) {
                    ctx->gpr[29] = (u32)x;
                    const u32 cell = guest_call(ctx, PSO3_Object_GetByteAt, obj, (u32)y, (u32)x);
                    if ((cell & GRID_CELL_TYPE_MASK) != GRID_CELL_TYPE_PROP) continue;
                    g_w32(ctx, sp + 0x24, (u32)y ^ 0x80000000u);
                    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3AC0));
                    g_w32(ctx, sp + 0x20, 0x43300000u);
                    ctx->fpr[3] = read_f64(ctx, G_CYBER_DISP_INT_TO_DOUBLE_BIAS /* lis -0x7fbe; addi -0x18d8 */);
                    ctx->fpr[0] = read_f64(ctx, sp + 0x20);
                    g_w32(ctx, sp + 0x2C, (u32)x ^ 0x80000000u);
                    set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[3]));
                    g_w32(ctx, sp + 0x28, 0x43300000u);
                    ctx->fpr[0] = read_f64(ctx, sp + 0x28);
                    write_f32(ctx, sp + STK_GRID_CELL, ctx->fpr[2]);
                    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[3]));
                    write_f32(ctx, sp + STK_GRID_CELL + 4, ctx->fpr[1]);
                    write_f32(ctx, sp + STK_GRID_CELL + 8, ctx->fpr[0]);
                    {
                        const u32 method = g_u32(ctx, g_u32(ctx, bg + OBJ_VTABLE) + GLOBAL_VT_CELL_POS);
                        ctx->gpr[12] = method;
                        ctx->ctr = method;
                        guest_call(ctx, method, bg, sp + STK_GRID_POS, sp + STK_GRID_CELL, 0, 0);
                    }
                    guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
                    guest_call(ctx, PSO3_Nj_Translate_80388288, sp + STK_GRID_POS);
                    {
                        u32 o = g_u32(ctx, G_MAP_CYBER_BML_OBJ);
                        o = g_u32(ctx, o + STAGECOMP_PROPS);
                        o = g_u32(ctx, o + SEPROP_ROW5_OBJ);
                        guest_call(ctx, PSO3_Nj_DrawObject_80389B50, o);
                    }
                    {
                        u32 o = g_u32(ctx, G_MAP_CYBER_BML_OBJ);
                        o = g_u32(ctx, o + STAGECOMP_PROPS);
                        o = g_u32(ctx, o + SEPROP_ROW6_OBJ);
                        guest_call(ctx, PSO3_TCMap_CyberDisp_DrawObjectUnlit, self, o, (u32)y, (u32)x);
                    }
                    guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
                }
            }
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            guest_call(ctx, PSO3_Render_CullOff_8009EBBC);
        }
    }
    for (u32 i = 0; i < 7; i++) ctx->gpr[25 + i] = saved_r[i];
    port_frame_leave(ctx, 0x50);
}

/** 802978CC PSO3_StageComp_CyberDisp_Dtor (31 instructions). Sets the vtable, releases and clears the TCMap child (+0x10), runs the Prop base dtor and frees the object when flags > 0. */
void port_StageComp_CyberDisp_Dtor(CPUState* ctx) {
    const u32 self = ctx->gpr[3], flags = ctx->gpr[4];
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[30] = self;
    ctx->gpr[31] = flags;
    if (self) {
        g_w32(ctx, self + OBJ_VTABLE, G_STAGECOMP_CYBERDISP_VTABLE /* lis -0x7fb8; addi -0xcb8 */);
        if (g_u32(ctx, self + CYBERDISP_CHILD) != 0) {
            guest_call(ctx, PSO3_Object_Clear1c2, g_u32(ctx, self + CYBERDISP_CHILD));
            guest_call(ctx, PSO3_UIObject_MarkForDelete_80017B74, g_u32(ctx, self + CYBERDISP_CHILD));
            g_w32(ctx, self + CYBERDISP_CHILD, 0);
        }
        guest_call(ctx, PSO3_StageComp_Prop_Dtor, self, 0);
        if ((s32)(s16)flags > 0) guest_call(ctx, PSO3_SysFree_8002C634, self);
    }
    ctx->gpr[3] = self;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80297948 PSO3_StageComp_CyberDisp_Ctor (27 instructions). Prop ctor, vtable, clears +0x10/+0x14, then allocates and constructs the TCMap child (+0x10); returns self. */
void port_StageComp_CyberDisp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    (void)sp;
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, G_STAGECOMP_CYBERDISP_VTABLE /* lis -0x7fb8; addi -0xcb8 */);
    g_w32(ctx, self + CYBERDISP_CHILD, 0);
    g_w32(ctx, self + 0x14, 0);
    u32 child = guest_call(ctx, PSO3_Heap_Alloc_80134514, 0x20);
    if (child) child = guest_call(ctx, PSO3_TCMap_CyberDisp_Ctor, child, g_u32(ctx, G_WEIGHT_OWNER_PTR), self);
    g_w32(ctx, self + CYBERDISP_CHILD, child);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802BDF58 PSO3_Texture_ReleaseAndFree3 (15 instructions). If the texture pointer in r13-0x4110 is set: release it (Nj), free it, clear the pointer. */
void port_Texture_ReleaseAndFree3(CPUState* ctx) {
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[3] = g_u32(ctx, G_EF_BOSS_GVM_TEXTURE);
    if (ctx->gpr[3]) {
        guest_call(ctx, PSO3_Nj_ReleaseTexture_803887F4, ctx->gpr[3]);
        guest_call(ctx, PSO3_SysFreeIfNotNull_8002C674, g_u32(ctx, G_EF_BOSS_GVM_TEXTURE));
        ctx->gpr[0] = 0;
        g_w32(ctx, G_EF_BOSS_GVM_TEXTURE, 0);
    }
    port_frame_leave(ctx, 0x10);
}

/** 802E2984 PSO3_StageComp_SEProp_Render (125 instructions). Via Tubus sound-effect prop: draws a column of 10 glow nodes scrolling along Z
 * (direction depends on a bit of the battle record), then the two tree models (back-face culled, then fog off) with Nj_DrawTreeFade.
 * Host side effects: draws. Frame 0x70; f30/f31 are callee-saved here. */
void port_StageComp_SEProp_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29];
    const u32 saved_r30 = ctx->gpr[30];
    const u32 saved_r31 = ctx->gpr[31];
    const f64 saved_f30 = ctx->fpr[30], saved_ps1_30 = ctx->ps1[30];
    const f64 saved_f31 = ctx->fpr[31], saved_ps1_31 = ctx->ps1[31];
    const u32 sp = port_frame_enter(ctx, 0x70);
    /* zero the Vec3 at sp+8, bind the stage model texture list, save the draw state */
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3258));
    ctx->gpr[31] = self;
    ctx->gpr[3] = g_u32(ctx, G_GAME_STAGE_COMP);
    write_f32(ctx, sp + 8, ctx->fpr[0]);
    write_f32(ctx, sp + 0xC, ctx->fpr[0]);
    write_f32(ctx, sp + 0x10, ctx->fpr[0]);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + STAGECOMP_PROPS);
    set_fpr(ctx, 30, g_f32(ctx, self + SEPROP_FLOAT));
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW0_TEXLIST);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, ctx->gpr[3]);
    guest_call(ctx, PSO3_NjStateSave_Ctor_8022199C, sp + 0x14);
    /* camera field +0x194 picks the scroll direction (bit 15 of its value + 0x4000) */
    ctx->gpr[3] = g_u32(ctx, G_GAME_CAMERA_OBJ);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + CAMERA_YAW);
    ctx->gpr[0] = ctx->gpr[3] + 0x4000;
    if (ctx->gpr[0] & 0x8000) {
        ctx->fpr[1] = ctx->fpr[30];
        guest_call(ctx, PSO3_StageComp_SEProp_GetCyclePhase, self);                     /* SEProp_GetCyclePhase(self, f1) -> f1 */
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x3250));
        ctx->gpr[29] = 0;
        set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - 0x324C));
        set_fpr(ctx, 0, (float)(ctx->fpr[2] + ctx->fpr[1]));
        set_fpr(ctx, 30, (float)(ctx->fpr[30] - ctx->fpr[2]));
        write_f32(ctx, sp + 0x10, ctx->fpr[0]);
        do {
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            ctx->fpr[1] = ctx->fpr[30];
            const u32 entry = guest_call(ctx, PSO3_StageComp_SEProp_GetCycleEntry, self); /* SEProp_GetCycleEntry(self, f1) */
            ctx->gpr[30] = entry;
            guest_call(ctx, PSO3_Nj_Translate_80388288, sp + 8);
            guest_call(ctx, PSO3_StageComp_SEProp_DrawWithGlowNode, self, entry);          /* SEProp_DrawWithGlowNode */
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x10));
            ctx->gpr[29]++;
            set_fpr(ctx, 30, (float)(ctx->fpr[30] + ctx->fpr[31]));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[31]));
            write_f32(ctx, sp + 0x10, ctx->fpr[0]);
        } while ((s32)ctx->gpr[29] < 10);
    } else {
        ctx->fpr[1] = ctx->fpr[30];
        guest_call(ctx, PSO3_StageComp_SEProp_GetCyclePhase, self);                     /* SEProp_GetCyclePhase(self, f1) -> f1 */
        set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - 0x3248));
        ctx->gpr[30] = 0;
        set_fpr(ctx, 31, g_f32(ctx, GUEST_R2 - 0x324C));
        set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[2]));
        set_fpr(ctx, 30, (float)(ctx->fpr[30] + ctx->fpr[2]));
        write_f32(ctx, sp + 0x10, ctx->fpr[0]);
        do {
            guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
            ctx->fpr[1] = ctx->fpr[30];
            const u32 entry = guest_call(ctx, PSO3_StageComp_SEProp_GetCycleEntry, self); /* SEProp_GetCycleEntry(self, f1) */
            ctx->gpr[29] = entry;
            guest_call(ctx, PSO3_Nj_Translate_80388288, sp + 8);
            guest_call(ctx, PSO3_StageComp_SEProp_DrawWithGlowNode, self, entry);          /* SEProp_DrawWithGlowNode */
            guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            set_fpr(ctx, 0, g_f32(ctx, sp + 0x10));
            ctx->gpr[30]++;
            set_fpr(ctx, 30, (float)(ctx->fpr[30] - ctx->fpr[31]));
            set_fpr(ctx, 0, (float)(ctx->fpr[0] + ctx->fpr[31]));
            write_f32(ctx, sp + 0x10, ctx->fpr[0]);
        } while ((s32)ctx->gpr[30] < 10);
    }
    guest_call(ctx, PSO3_NjStateSave_Dtor_80221934, sp + 0x14, 0xFFFFFFFFu);       /* PSO3_NjStateSave_Dtor(state, -1) */
    ctx->gpr[3] = g_u32(ctx, G_METRO_TRANS_PARTS_BML);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + STAGECOMP_PROPS);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW0_TEXLIST);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, ctx->gpr[3]);
    ctx->gpr[3] = g_u32(ctx, G_METRO_TRANS_PARTS_BML);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + STAGECOMP_PROPS);
    ctx->gpr[29] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW0_OBJ);
    ctx->gpr[30] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW1_OBJ);
    guest_call(ctx, PSO3_Render_CullBackOn_8009EC04);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3244));
    guest_call(ctx, PSO3_Nj_DrawTreeFade, self, ctx->gpr[29], ctx->gpr[30], 0);   /* PSO3_Nj_DrawTreeFade (f1) */
    guest_call(ctx, PSO3_Render_CullOff_8009EBBC);
    ctx->gpr[3] = g_u32(ctx, G_METRO_TRANS_PARTS_BML);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + STAGECOMP_PROPS);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW2_TEXLIST);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, ctx->gpr[3]);
    ctx->gpr[3] = g_u32(ctx, G_METRO_TRANS_PARTS_BML);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + STAGECOMP_PROPS);
    ctx->gpr[29] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW2_OBJ);
    ctx->gpr[30] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW3_OBJ);
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3244));
    guest_call(ctx, PSO3_Nj_DrawTreeFade, self, ctx->gpr[29], ctx->gpr[30], 0);   /* PSO3_Nj_DrawTreeFade (f1) */
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    ctx->fpr[30] = saved_f30; ctx->ps1[30] = saved_ps1_30;
    ctx->fpr[31] = saved_f31; ctx->ps1[31] = saved_ps1_31;
    ctx->gpr[29] = saved_r29;
    ctx->gpr[30] = saved_r30;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x70);
}

/** 802E2C40 PSO3_StageComp_SEProp_Dtor (22 instructions). Sets vtable 0x80484080, runs the Prop base dtor, frees if the flag is positive. */
void port_StageComp_SEProp_Dtor(CPUState* ctx) {
    a101g3_prop_dtor(ctx, G_VT_STAGECOMP_SEPROP /* lis -0x7fb8; addi 0x4080 */, PSO3_StageComp_Prop_Dtor);
}

/* MotionProp fields (named in readability round 3). */
enum {
    MOTIONPROP_FRAME = 0x10,   /* f32 motion frame handed to Nj_DrawMotion */
};

/** 802F2AB4 PSO3_StageComp_MotionProp_Render (90 instructions). Dolor Odor motion prop: for every cell of the stage grid (counts at
 * 0x804EBF70/0x804EBF71) whose byte (object 0x804EDBD0) has type 0x50, asks the global object (vtable +0x2C) for a position, then draws the motion
 * model at it with Nj_DrawMotion(f1 = prop frame at +0x10). Host side effects: draws. Frame 0x50. */
void port_StageComp_MotionProp_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r24 = ctx->gpr[24], saved_r25 = ctx->gpr[25], saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27];
    const u32 saved_r28 = ctx->gpr[28], saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[30] = self;
    ctx->gpr[31] = guest_call(ctx, PSO3_Battle_GetGlobal4900, 0xFFFFFFFFu);    /* PSO3_Battle_GetGlobal4900(-1) */
    const u32 global = ctx->gpr[31];
    if (global) {
        guest_call(ctx, PSO3_Render_CullBackOn_8009EC04);
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20,
            guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_MOTION_PROP_BINMODEL), 0));   /* SetTexList(BinModel_GetEntryAux0C(model, 0)) */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        const u32 grid = G_GAME_STATE;                            /* lis -0x7fb1; addi -0x4098 */
        ctx->gpr[28] = 0;
        ctx->gpr[25] = (u32)g_s8(ctx, grid + GRID_ROWS);
        ctx->gpr[27] = G_DECK_STATE_RULES_OFF;                              /* 0x804EBF68 + 0x1c68 */
        ctx->gpr[24] = (u32)g_s8(ctx, grid + GRID_COLS);
        for (; (s32)ctx->gpr[28] < (s32)ctx->gpr[25]; ctx->gpr[28]++) {
            for (ctx->gpr[26] = 0; (s32)ctx->gpr[26] < (s32)ctx->gpr[24]; ctx->gpr[26]++) {
                const u32 col = ctx->gpr[28], row = ctx->gpr[26];
                const u32 cell = guest_call(ctx, PSO3_Object_GetByteAt, ctx->gpr[27], col, row);
                if ((cell & GRID_CELL_TYPE_MASK) != GRID_CELL_TYPE_PROP) continue;
                set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3058));
                ctx->fpr[3] = read_f64(ctx, G_F64_I2F_BIAS_C0A8);           /* lis -0x7fbd; lfd -0x3f58 : 2^52+2^31 bias */
                g_w32(ctx, sp + 0x24, col ^ 0x80000000u);
                g_w32(ctx, sp + 0x20, 0x43300000u);
                ctx->fpr[0] = read_f64(ctx, sp + 0x20);
                g_w32(ctx, sp + 0x2C, row ^ 0x80000000u);
                set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[3]));
                g_w32(ctx, sp + 0x28, 0x43300000u);
                ctx->fpr[0] = read_f64(ctx, sp + 0x28);
                write_f32(ctx, sp + STK_GRID_CELL, ctx->fpr[2]);
                set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[3]));
                write_f32(ctx, sp + STK_GRID_CELL + 4, ctx->fpr[1]);
                write_f32(ctx, sp + STK_GRID_CELL + 8, ctx->fpr[0]);
                const u32 method = g_u32(ctx, g_u32(ctx, global + OBJ_VTABLE) + GLOBAL_VT_CELL_POS);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, global, sp + STK_GRID_POS, sp + STK_GRID_CELL, 0, 0);
                guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
                guest_call(ctx, PSO3_Nj_Translate_80388288, sp + STK_GRID_POS);
                ctx->gpr[29] = guest_call(ctx, PSO3_BinModel_GetMotion, g_u32(ctx, G_MOTION_PROP_BINMODEL), 0);
                const u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_MOTION_PROP_BINMODEL), 0);
                set_fpr(ctx, 1, g_f32(ctx, self + MOTIONPROP_FRAME));
                guest_call(ctx, PSO3_Nj_DrawMotion_8038AFF0, entry, ctx->gpr[29]);   /* PSO3_Nj_DrawMotion(entry, motion, f1) */
                guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            }
        }
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        guest_call(ctx, PSO3_Render_CullOff_8009EBBC);
    }
    ctx->gpr[24] = saved_r24; ctx->gpr[25] = saved_r25; ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27;
    ctx->gpr[28] = saved_r28; ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 802F2C1C PSO3_StageComp_MotionProp_Update (49 instructions). Plays the looping keyed SE 0x40049100 for the prop, plays SE 0x40049103
 * when (counter r13-0x5BB4 % 0x40049103) equals the float constant r2-0x3054, advances the frame at +0x10 by r2-0x3050 and wraps it by r2-0x304C.
 * Host side effects: plays sounds. Frame 0x20. */
void port_StageComp_MotionProp_Update(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[31] = self;
    /* looping keyed sound of the prop */
    guest_call(ctx, PSO3_SE_PlayKeyed_80130424, 0x40049100u /* lis 0x4005; addi -0x6f00 */, self, 0, 0, 0);
    /* one-shot sound when (tick counter % 0x40049103) equals 300.0 */
    const u32 counter = g_u32(ctx, G_GAME_FIGURE_TICK);
    const u32 period = 0x40049103u;                              /* lis 0x4005; addi -0x6efd */
    ctx->gpr[3] = period;
    const u32 quotient = (u32)port_div((s32)counter, (s32)period);
    g_w32(ctx, sp + 8, 0x43300000u);
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - MOTION_CP_SE_FRAME));
    ctx->fpr[1] = read_f64(ctx, G_F64_I2F_BIAS_C0A8);                       /* lis -0x7fbd; lfd -0x3f58 : bias */
    const u32 remainder = counter - quotient * period;
    g_w32(ctx, sp + 0xC, remainder ^ 0x80000000u);
    ctx->fpr[0] = read_f64(ctx, sp + 8);
    set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[1]));
    if (ctx->fpr[2] == ctx->fpr[0])
        guest_call(ctx, PSO3_SE_Play_80130608, period, 0, 0, 0);
    /* frame += 1.0, wrap at 120.0 */
    set_fpr(ctx, 2, g_f32(ctx, self + MOTION_FRAME));
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - MOTION_CP_STEP));
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - MOTION_CP_WRAP));
    set_fpr(ctx, 1, (float)(ctx->fpr[2] + ctx->fpr[1]));
    write_f32(ctx, self + MOTION_FRAME, ctx->fpr[1]);
    set_fpr(ctx, 1, g_f32(ctx, self + MOTION_FRAME));
    if (ctx->fpr[1] > ctx->fpr[0] || ctx->fpr[1] == ctx->fpr[0]) {
        set_fpr(ctx, 0, (float)(ctx->fpr[1] - ctx->fpr[0]));
        write_f32(ctx, self + MOTION_FRAME, ctx->fpr[0]);
    }
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 802F2CE0 PSO3_StageComp_MotionProp_Dtor (22 instructions). Sets vtable 0x80486140, runs the Prop base dtor, frees if the flag is positive. */
void port_StageComp_MotionProp_Dtor(CPUState* ctx) {
    a101g3_prop_dtor(ctx, G_VT_STAGECOMP_MOTIONPROP /* lis -0x7fb8; addi 0x6140 */, PSO3_StageComp_Prop_Dtor);
}

/** 802F2D38 PSO3_StageComp_MotionProp_Ctor (17 instructions). Prop base ctor, vtable 0x80486140, frame value (+0x10) = r2-0x3058; returns self. */
void port_StageComp_MotionProp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    set_fpr(ctx, 0, g_f32(ctx, GUEST_R2 - 0x3058));
    g_w32(ctx, self + OBJ_VTABLE, G_VT_STAGECOMP_MOTIONPROP /* lis -0x7fb8; addi 0x6140 */);
    write_f32(ctx, self + MOTIONPROP_FRAME, ctx->fpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 802F5080 PSO3_StageComp_RavumProp_Render (84 instructions). Ravum Aedes Sacra prop: for every grid cell (counts at 0x804EBF70/71) whose byte
 * has type 0x50, asks the global object (vtable +0x2C) for a position and draws the model entry with Nj_DrawObject. Host side effects: draws. Frame 0x50. */
void port_StageComp_RavumProp_Render(CPUState* ctx) {
    const u32 saved_r26 = ctx->gpr[26], saved_r27 = ctx->gpr[27], saved_r28 = ctx->gpr[28];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x50);
    ctx->gpr[26] = guest_call(ctx, PSO3_Battle_GetGlobal4900, 0xFFFFFFFFu);    /* PSO3_Battle_GetGlobal4900(-1) */
    const u32 global = ctx->gpr[26];
    if (global) {
        guest_call(ctx, PSO3_Render_CullBackOn_8009EC04);
        guest_call(ctx, PSO3_Nj_SetTexList_80388E20,
            guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, g_u32(ctx, G_RAVUM_PROP_BINMODEL), 0));   /* SetTexList(BinModel_GetEntryAux0C(model, 0)) */
        guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
        const u32 grid = G_GAME_STATE;                            /* lis -0x7fb1; addi -0x4098 */
        ctx->gpr[31] = 0;
        ctx->gpr[28] = (u32)g_s8(ctx, grid + GRID_ROWS);
        ctx->gpr[30] = G_DECK_STATE_RULES_OFF;                              /* 0x804EBF68 + 0x1c68 */
        ctx->gpr[27] = (u32)g_s8(ctx, grid + GRID_COLS);
        for (; (s32)ctx->gpr[31] < (s32)ctx->gpr[28]; ctx->gpr[31]++) {
            for (ctx->gpr[29] = 0; (s32)ctx->gpr[29] < (s32)ctx->gpr[27]; ctx->gpr[29]++) {
                const u32 col = ctx->gpr[31], row = ctx->gpr[29];
                const u32 cell = guest_call(ctx, PSO3_Object_GetByteAt, ctx->gpr[30], col, row);
                if ((cell & GRID_CELL_TYPE_MASK) != GRID_CELL_TYPE_PROP) continue;
                g_w32(ctx, sp + 0x24, col ^ 0x80000000u);
                set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - 0x3020));
                g_w32(ctx, sp + 0x20, 0x43300000u);
                ctx->fpr[3] = read_f64(ctx, G_F64_I2F_BIAS_C2A0);           /* lis -0x7fbd; lfd -0x3d60 : 2^52+2^31 bias */
                ctx->fpr[0] = read_f64(ctx, sp + 0x20);
                g_w32(ctx, sp + 0x2C, row ^ 0x80000000u);
                set_fpr(ctx, 2, (float)(ctx->fpr[0] - ctx->fpr[3]));
                g_w32(ctx, sp + 0x28, 0x43300000u);
                ctx->fpr[0] = read_f64(ctx, sp + 0x28);
                write_f32(ctx, sp + STK_GRID_CELL, ctx->fpr[2]);
                set_fpr(ctx, 0, (float)(ctx->fpr[0] - ctx->fpr[3]));
                write_f32(ctx, sp + STK_GRID_CELL + 4, ctx->fpr[1]);
                write_f32(ctx, sp + STK_GRID_CELL + 8, ctx->fpr[0]);
                const u32 method = g_u32(ctx, g_u32(ctx, global + OBJ_VTABLE) + GLOBAL_VT_CELL_POS);
                ctx->gpr[12] = method; ctx->ctr = method;
                guest_call(ctx, method, global, sp + STK_GRID_POS, sp + STK_GRID_CELL, 0, 0);
                guest_call(ctx, PSO3_Nj_PushMatrix_803881B4);
                guest_call(ctx, PSO3_Nj_Translate_80388288, sp + STK_GRID_POS);
                const u32 entry = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, g_u32(ctx, G_RAVUM_PROP_BINMODEL), 0);
                guest_call(ctx, PSO3_Nj_DrawObject_80389B50, entry);
                guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
            }
        }
        guest_call(ctx, PSO3_Nj_PopMatrix_80388200);
        guest_call(ctx, PSO3_Render_CullOff_8009EBBC);
    }
    ctx->gpr[26] = saved_r26; ctx->gpr[27] = saved_r27; ctx->gpr[28] = saved_r28;
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x50);
}

/** 802F51D0 PSO3_StageComp_RavumProp_Dtor (22 instructions). Sets vtable 0x80486230, runs the Prop base dtor, frees if the flag is positive. */
void port_StageComp_RavumProp_Dtor(CPUState* ctx) {
    a101g3_prop_dtor(ctx, G_VT_STAGECOMP_RAVUMPROP /* lis -0x7fb8; addi 0x6230 */, PSO3_StageComp_Prop_Dtor);
}

/** 802F5228 PSO3_StageComp_RavumProp_Ctor (15 instructions). Prop base ctor, then vtable 0x80486230; returns self. */
void port_StageComp_RavumProp_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, G_VT_STAGECOMP_RAVUMPROP /* lis -0x7fb8; addi 0x6230 */);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80315A34 PSO3_StageComp_Prop_80315fbc_FindPresetById (14 instructions). Leaf. r4 = id; searches the 2 presets (stride 0x18) at 0x8042E724 for
 * one whose first word equals the id (signed compare); returns its address or 0. */
void port_StageComp_Prop_80315fbc_FindPresetById(CPUState* ctx) {
    const u32 id = ctx->gpr[4];
    ctx->gpr[6] = G_STAGECOMP_PROP_PRESETS;                                   /* lis -0x7fbd; addi -0x18dc */
    ctx->gpr[5] = 0;
    for (u32 i = 0; i < 2; i++) {
        ctx->gpr[3] = ctx->gpr[6] + ctx->gpr[5];
        ctx->gpr[0] = g_u32(ctx, ctx->gpr[3]);
        if ((s32)id == (s32)ctx->gpr[0]) { ctx->ctr = 2 - i; return; }
        ctx->gpr[5] += 0x18;
    }
    ctx->ctr = 0;
    ctx->gpr[3] = 0;
}

/** 80315DE4 PSO3_StageComp_Prop_80315fbc_Render (44 instructions). Morgue 2 prop: draws two node trees (first with the blend mode alpha-src, fog on;
 * second with fog off) through DrawNodeTree, clearing the prop's field +0x10 before each. Host side effects: draws. Frame 0x20. */
void port_StageComp_Prop_80315fbc_Render(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* first tree: texture list A, field cleared, alpha-src blend, fog stays on */
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, SMALL_DATA(MORGUE2_G_TEXLIST_A)));
    ctx->gpr[0] = 0;
    g_w32(ctx, self + MORGUE2_FIELD_10, 0);
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
    ctx->gpr[4] = g_u32(ctx, SMALL_DATA(MORGUE2_G_STAGE));
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - MORGUE2_CP_ONE));
    ctx->gpr[5] = g_u32(ctx, ctx->gpr[4] + STAGECOMP_PROPS);
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - MORGUE2_CP_FAR));
    ctx->gpr[4] = g_u32(ctx, ctx->gpr[5] + SEPROP_ROW0_OBJ);
    ctx->gpr[5] = g_u32(ctx, ctx->gpr[5] + SEPROP_ROW3_OBJ);
    guest_call(ctx, PSO3_StageComp_Prop_80315fbc_DrawNodeTree, self, ctx->gpr[4], ctx->gpr[5], 2, 0);   /* DrawNodeTree(self, a, b, 2, 0; f1, f2) */
    /* second tree: texture list B, same setup, fog off while drawing */
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, g_u32(ctx, SMALL_DATA(MORGUE2_G_TEXLIST_B)));
    ctx->gpr[0] = 0;
    g_w32(ctx, self + MORGUE2_FIELD_10, 0);
    guest_call(ctx, PSO3_Nj_SetBlendSrcAlpha_8009F584);
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(MORGUE2_G_STAGE));
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + STAGECOMP_PROPS);
    ctx->gpr[31] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW1_OBJ);
    ctx->gpr[30] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW2_OBJ);
    guest_call(ctx, PSO3_Fog_Disable_800FB938);
    set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - MORGUE2_CP_0_75));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - MORGUE2_CP_FAR));
    guest_call(ctx, PSO3_StageComp_Prop_80315fbc_DrawNodeTree, self, ctx->gpr[31], ctx->gpr[30], 6, 0); /* DrawNodeTree(self, a, b, 6, 0; f1, f2) */
    guest_call(ctx, PSO3_Fog_Enable_800FB95C);
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 80315E94 PSO3_StageComp_Prop_80315fbc_Update (52 instructions). Creates the effects 0x17 and 0x27 (Thunk 0x801B3D80), then walks the
 * list of 2D quads (head at [[[r13-0x39A8]+0x430]+0x18]+0x2C, next at +0x30): quad 1 shifts vertices (0,8,1,1), quad 2 (0,4,4,1), quad 3 (-1,0,5,1).
 * Frame 0x10. */
void port_StageComp_Prop_80315fbc_Update(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* create the effects 0x17 and 0x27 */
    guest_call(ctx, PSO3_Thunk_801960f0_801B3D80, 0x17);
    guest_call(ctx, PSO3_Thunk_801960f0_801B3D80, 0x27);
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(MORGUE2_G_STAGE));
    ctx->gpr[31] = 0;
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + STAGECOMP_PROPS);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW1_OBJ);
    ctx->gpr[30] = g_u32(ctx, ctx->gpr[3] + NJOBJ_CHILD);
    /* walk the 2D quad list; quads 1..3 scroll their vertices */
    while (ctx->gpr[30]) {
        const u32 quad = ctx->gpr[30];
        const u32 index = ctx->gpr[31];
        if (index == 1)
            guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, quad + NJOBJ_MODEL), 0, 8, 1, 1);
        else if (index == 2)
            guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, quad + NJOBJ_MODEL), 0, 4, 4, 1);
        else if (index == 3)
            guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, quad + NJOBJ_MODEL), 0xFFFFFFFFu, 0, 5, 1);
        ctx->gpr[30] = g_u32(ctx, quad + NJOBJ_SIBLING);
        ctx->gpr[31]++;
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80315F64 PSO3_StageComp_Prop_80315fbc_Dtor (22 instructions). Sets vtable 0x8048B0E4, runs the Prop base dtor, frees if the flag is positive. */
void port_StageComp_Prop_80315fbc_Dtor(CPUState* ctx) {
    a101g3_prop_dtor(ctx, 0x8048B0E4u /* lis -0x7fb7; addi -0x4f1c */, PSO3_StageComp_Prop_Dtor);
}

/** 80315FBC PSO3_StageComp_Prop_80315fbc_Ctor (21 instructions). Prop base ctor, vtable 0x8048B0E4, field +0x10 = 0, creates effects 0x17 and 0x27; returns self. */
void port_StageComp_Prop_80315fbc_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    ctx->gpr[0] = 0;
    g_w32(ctx, self + OBJ_VTABLE, 0x8048B0E4u /* lis -0x7fb7; addi -0x4f1c */);
    g_w32(ctx, self + 0x10, 0);
    guest_call(ctx, PSO3_Thunk_801960f0_801B3D80, 0x17);
    guest_call(ctx, PSO3_Thunk_801960f0_801B3D80, 0x27);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 803163E0 PSO3_StageComp_Prop_8031651c_FindPresetById (13 instructions). Leaf. Like 80315A34 but the 2 presets are at 0x8048B134. */
void port_StageComp_Prop_8031651c_FindPresetById(CPUState* ctx) {
    const u32 id = ctx->gpr[4];
    ctx->gpr[6] = 0x8048B134u;                                   /* lis -0x7fb7; addi -0x4ecc */
    ctx->gpr[5] = 0;
    for (u32 i = 0; i < 2; i++) {
        ctx->gpr[3] = ctx->gpr[6] + ctx->gpr[5];
        ctx->gpr[0] = g_u32(ctx, ctx->gpr[3]);
        if ((s32)id == (s32)ctx->gpr[0]) { ctx->ctr = 2 - i; return; }
        ctx->gpr[5] += 0x18;
    }
    ctx->ctr = 0;
    ctx->gpr[3] = 0;
}

/** 80316414 PSO3_StageComp_Prop_8031651c_Update (44 instructions). Creates the effects (low byte of the ints at r2-0x2AF8 and r2-0x2AF4) via Thunk
 * 0x801B3D80, then walks the 2D quad list as 80315E94: quad 2 shifts vertices (0,4,5,1), quad 3 shifts (0,8,1,1). Frame 0x10. */
void port_StageComp_Prop_8031651c_Update(CPUState* ctx) {
    const u32 saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    /* create the two effects (ids are the low bytes of two constant-pool ints) */
    ctx->gpr[0] = g_u32(ctx, GUEST_R2 - MORGUE2_CP_EFFECT_A);
    guest_call(ctx, PSO3_Thunk_801960f0_801B3D80, ctx->gpr[0] & 0xFF);
    ctx->gpr[0] = g_u32(ctx, GUEST_R2 - MORGUE2_CP_EFFECT_B);
    guest_call(ctx, PSO3_Thunk_801960f0_801B3D80, ctx->gpr[0] & 0xFF);
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(MORGUE2_G_STAGE));
    ctx->gpr[31] = 0;
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + STAGECOMP_PROPS);
    ctx->gpr[3] = g_u32(ctx, ctx->gpr[3] + SEPROP_ROW1_OBJ);
    ctx->gpr[30] = g_u32(ctx, ctx->gpr[3] + NJOBJ_CHILD);
    /* walk the 2D quad list; quads 2 and 3 scroll their vertices */
    while (ctx->gpr[30]) {
        const u32 quad = ctx->gpr[30];
        const u32 index = ctx->gpr[31];
        if (index == 3)
            guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, quad + NJOBJ_MODEL), 0, 8, 1, 1);
        else if (index == 2)
            guest_call(ctx, PSO3_Ui2D_ShiftVertices_80149798, g_u32(ctx, quad + NJOBJ_MODEL), 0, 4, 5, 1);
        ctx->gpr[30] = g_u32(ctx, quad + NJOBJ_SIBLING);
        ctx->gpr[31]++;
    }
    ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 803164C4 PSO3_StageComp_Prop_8031651c_Dtor (22 instructions). Sets vtable 0x8048B164, runs the Morgue 2 prop dtor (0x80315F64), frees if the flag is positive. */
void port_StageComp_Prop_8031651c_Dtor(CPUState* ctx) {
    a101g3_prop_dtor(ctx, 0x8048B164u /* lis -0x7fb7; addi -0x4e9c */, PSO3_StageComp_Prop_80315fbc_Dtor);
}

/** 8031651C PSO3_StageComp_Prop_8031651c_Ctor (15 instructions). Morgue 2 prop ctor (0x80315FBC), then vtable 0x8048B164; returns self. */
void port_StageComp_Prop_8031651c_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Prop_80315fbc_Ctor, self);
    ctx->gpr[0] = 0x8048B164u /* lis -0x7fb7; addi -0x4e9c */;
    g_w32(ctx, self + OBJ_VTABLE, ctx->gpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}

/** 80317034 PSO3_Nj_DrawModelAtTransform_Thunk (30 instructions). r3 = transform. Sets the texture list, picks f1 by Creature_CheckSlotFlag(0)
 * (r2-0x2AC8 if set, else r2-0x2AB8), f2 = r2-0x2AB4 and calls Nj_DrawModelAtTransform(transform, model, tree, 2, 0). The near_model_draw host hook wraps
 * this call from outside. Host side effects: draws. Frame 0x20. */
void port_Nj_DrawModelAtTransform_Thunk(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r29 = ctx->gpr[29], saved_r30 = ctx->gpr[30], saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x20);
    ctx->gpr[29] = self;
    /* model and tree from the stage component props table, then bind the texture list */
    ctx->gpr[4] = g_u32(ctx, SMALL_DATA(DRAWMODEL_G_STAGE));
    ctx->gpr[3] = g_u32(ctx, SMALL_DATA(DRAWMODEL_G_TEXLIST));
    ctx->gpr[4] = g_u32(ctx, ctx->gpr[4] + STAGECOMP_PROPS);
    ctx->gpr[31] = g_u32(ctx, ctx->gpr[4] + SEPROP_ROW0_OBJ);
    ctx->gpr[30] = g_u32(ctx, ctx->gpr[4] + SEPROP_ROW1_OBJ);
    guest_call(ctx, PSO3_Nj_SetTexList_80388E20, ctx->gpr[3]);
    /* f1 depends on creature slot 0, f2 = draw distance */
    if (guest_call(ctx, PSO3_Creature_CheckSlotFlag, 0) != 0)
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - DRAWMODEL_CP_ALT));
    else
        set_fpr(ctx, 1, g_f32(ctx, GUEST_R2 - DRAWMODEL_CP_ONE));
    set_fpr(ctx, 2, g_f32(ctx, GUEST_R2 - DRAWMODEL_CP_FAR));
    guest_call(ctx, PSO3_Nj_DrawModelAtTransform, self, ctx->gpr[31], ctx->gpr[30], 2, 0);   /* PSO3_Nj_DrawModelAtTransform (f1, f2) */
    ctx->gpr[29] = saved_r29; ctx->gpr[30] = saved_r30; ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x20);
}

/** 803170AC PSO3_StageComp_Prop_DtorAndFree (22 instructions). Sets vtable 0x8048B1E4, runs the Prop base dtor, frees if the flag is positive. */
void port_StageComp_Prop_DtorAndFree(CPUState* ctx) {
    a101g3_prop_dtor(ctx, 0x8048B1E4u /* lis -0x7fb7; addi -0x4e1c */, PSO3_StageComp_Prop_Dtor);
}

/** 80317104 PSO3_StageComp_Prop_80317104_Ctor (18 instructions). Prop base ctor, vtable 0x8048B1E4, sets bit 0 of the flags word at +8; returns self. */
void port_StageComp_Prop_80317104_Ctor(CPUState* ctx) {
    const u32 self = ctx->gpr[3];
    const u32 saved_r31 = ctx->gpr[31];
    const u32 sp = port_frame_enter(ctx, 0x10);
    ctx->gpr[31] = self;
    guest_call(ctx, PSO3_StageComp_Prop_Ctor, self);
    g_w32(ctx, self + OBJ_VTABLE, 0x8048B1E4u /* lis -0x7fb7; addi -0x4e1c */);
    ctx->gpr[0] = g_u32(ctx, self + 8) | 1;
    g_w32(ctx, self + 8, ctx->gpr[0]);
    ctx->gpr[3] = self;
    ctx->gpr[31] = saved_r31;
    port_frame_leave(ctx, 0x10);
}
