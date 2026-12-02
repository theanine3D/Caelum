/* particle_rndb.c - render: 45 port(s), split out of hand_rndb.c, hand_rndc.c; the original headers are in
 * caelum/port/_split_done/. See port.h for the rules of a port. */

#include "port.h"

static const u32 K_R13 = 0x80581F20u;

/* ---- data addresses ---- */
static const u32 K_LightParams  = G_GAME_LIGHT_PARAMS;

  /* scene light parameter block (r13-less: 0x804A0000 - 0x5540) */
static const u32 K_PCtrlTab     = G_GAME_AREA_LIGHTS_B;

  /* particle-control table, 0x2C bytes per entry (32 entries) */
static const u32 K_PartTab      = G_GAME_AREA_LIGHTS;

            /* (m, vec3*) */
static const u32 K_Vec3_Copy   = PSO3_Vec3_Copy_8000EF4C;

static const u32 K_Particle_Create = PSO3_Particle_Create_800348C4;

          /* (pos, id) */
static const u32 K_SE_Play = PSO3_SE_Play_80130608;

static const u32 K_FieldObj_FindAliveTarget = PSO3_FieldObj_FindAliveTarget;

static const u32 K_ParticleCtrl_CopyRgba = PSO3_TParticleCtrl_CopyRgba_80035654;

static const u32 K_Global_RestorePair = PSO3_Global_RestorePair;

static const u32 K_Global_Restore3194 = PSO3_Global_Restore3194;

static const u32 K_Global_Copy3194 = PSO3_Global_Copy3194;

static const u32 K_Global_SavePair = PSO3_Global_SavePair;

static const u32 K_Nj_SetTextureInfo = PSO3_Nj_SetTextureInfo;

static const u32 K_Nj_SetTextureName = PSO3_Nj_SetTextureName;

static const u32 K_SysAlloc2 = PSO3_SysAlloc2_8002C6BC;

static const u32 K_Object_GetAt18 = PSO3_Object_GetAt18;

static const u32 K_Particle_CreateAtObjThunk = PSO3_Particle_CreateAtObjThunk;

static const u32 K_Particle_CreateOnFieldObj = PSO3_Particle_CreateOnFieldObj;

static const u32 K_psoLoadTexture = PSO3_psoLoadTexture;

static const u32 K_Nj_Vec3_Length       = PSO3_Nj_Vec3_Length_8038725C;

static const u32 K_fabsf                = PSO3_fabsf_80013FE8;

static const u32 K_rand                 = SDK_rand;

static const u32 K_OperatorNew          = PSO3_OperatorNew_800A5494;

static const u32 K_Heap_Alloc           = PSO3_Heap_Alloc_80134514;

   /* (pos*, id) */
static const u32 K_Particle_CreateWithArg     = PSO3_Particle_CreateWithArg;

   /* (pos*, id, arg) */
static const u32 K_ParticleCtrl_NewById3      = PSO3_ParticleCtrl_NewById3;

   /* (pos*, id, a, b, c) */
static const u32 K_ParticleCtrl_NewFromTables = PSO3_ParticleCtrl_NewFromTables;

static const u32 K_TObj_SetU16_2E             = PSO3_TObj_SetU16_2E;

static const u32 K_TObj_SetXY40               = PSO3_TObj_SetXY40;

   /* (obj, f1, f2) */
static const u32 K_TObjMotion_SetTargetFlag200 = PSO3_TObjMotion_SetTargetFlag200;

  /* (obj, a, b, c, flag, f1) */
static const u32 K_FieldObj_FindById          = PSO3_FieldObj_FindById_800B0D30;

static const u32 K_Particle_CreateAtMotionEntry = PSO3_Particle_CreateAtMotionEntry;

static const u32 K_Particle_CreateWithArg_Thunk = PSO3_Particle_CreateWithArg_Thunk;

/* ===================================================================================== */
/* particle swarm                                                                          */
/* ===================================================================================== */
static const u32 K_TWO52_BIAS = G_TWO52_BIAS;

/* ===================================================================================== */
/* colour interpolation (TParticleCtrl_CopyRgba users)                                      */
/* ===================================================================================== */
static const u32 K_TParticleCtrl_CopyRgba = PSO3_TParticleCtrl_CopyRgba_80035654;

     /* (dst, src): 4 words */
static const u32 K_ParticleCtrl_CopyRgba_Thunk = PSO3_ParticleCtrl_CopyRgba_Thunk;

static u32 SD(s32 off) { return K_R13 + (u32)off; }

                 /* the small-data address r13 + off */
static u32 read_u32(CPUState* c, u32 a) { return mem_read32(c, a); }

static u32 read_u16(CPUState* c, u32 a) { return mem_read16(c, a); }

static void write_u32(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static f32 bits_f32(u32 b) { union { u32 u; f32 f; } x = { b }; return x.f; }

static u32 f32_bits(f32 f) { union { f32 f; u32 u; } x = { f }; return x.u; }

static f32 getf(CPUState* c, u32 a) { return bits_f32(mem_read32(c, a)); }

           /* lfs */
static void putf(CPUState* c, u32 a, f32 v) { mem_write32(c, a, f32_bits(v)); }

       /* stfs */
static f32 read_toc_f32(CPUState* c, s32 off) { return bits_f32(mem_read32(c, GUEST_R2 + (u32)off)); }

static f32 fsubs(f32 a, f32 b) { return (f32)((f64)a - (f64)b); }

/* ---- memory / float helpers ---- */
static u32 rd(CPUState* c, u32 a) { return mem_read32(c, a); }

static void wr(CPUState* c, u32 a, u32 v) { mem_write32(c, a, v); }

static f64 lfs(CPUState* c, u32 a) { union { u32 u; f32 f; } x; x.u = mem_read32(c, a); return (f64)x.f; }

static void stfs(CPUState* c, u32 a, f64 v) { union { f32 f; u32 u; } x; x.f = (f32)v; mem_write32(c, a, x.u); }

static f64 lfd(CPUState* c, u32 a) {
    union { u64 u; f64 d; } x;
    x.u = ((u64)mem_read32(c, a) << 32) | mem_read32(c, a + 4);
    return x.d;
}

static void setf(CPUState* c, int n, f64 v) { c->fpr[n] = v; c->ps1[n] = v; }

static f64 round_to_single(f64 v) { return (f64)(f32)v; }

                    /* round to single */
/* the double a 0x43300000:lo word pair reads back as (lfd) */
static f64 magic(u32 hi, u32 lo) { union { u64 u; f64 d; } x; x.u = ((u64)hi << 32) | lo; return x.d; }

/* fmadds / fmsubs / fnmadds / fnmsubs: a * c (+|-) b, optionally negated, one rounding to single */
static f64 fma_s(CPUState* c, f64 a, f64 cc, f64 b, bool sub, bool neg) {
    f64 r = 0;
    if (!ppc_fma(c, a, cc, b, true, sub, neg, &r)) {                 /* not reached in practice */
        f64 t = a * cc;
        t = sub ? t - b : t + b;
        r = (f64)(f32)(neg ? -t : t);
    }
    return r;
}

static f64 fmadds(CPUState* c, f64 a, f64 cc, f64 b)  { return fma_s(c, a, cc, b, false, false); }

static f64 fmsubs(CPUState* c, f64 a, f64 cc, f64 b)  { return fma_s(c, a, cc, b, true, false); }

/* ---- names for this file's magic numbers (values from tools/port_peek.py) ---- */

/* constant pool offsets: CONST_POOL_BELOW(x) = r2 - x */
enum {
    POOL_DROP_Y             = 0x7400,   /* f32 15.0: how far particle 0x1D2 sits below the first two */
    POOL_MOTION_F1          = 0x5084,   /* f32 1.0: f1 argument of TObjMotion_SetTargetFlag200 */
    POOL_XY40_SCALE         = 0x4A3C,   /* f32 2.0: x and y given to TObj_SetXY40 */
    POOL_RGBA_DEFAULT       = 0x4208,   /* f32 1.0: out-of-range colour index gives (1, 1, 1, 1) */
    POOL_MODEL_MOTION_F1    = 0x316C,   /* f32 1.0: f1 argument of TObjMotion_SetTargetFlag200 */
    POOL_ZERO_3170          = 0x3170,   /* f32 0.0 */
    SWARM_POOL_ONE          = 0x4870,   /* f32 1.0: spring k == 1.0 means "no camera drift" */
    SWARM_POOL_MAX_STEP     = 0x486C,   /* f32 50.0: a camera step longer than this is ignored */
    SWARM_POOL_ZERO         = 0x4868,   /* f32 0.0 */
    SWARM_POOL_RAND_SCALE   = 0x4864,   /* f32 2^-15: scales rand() to 0..1 */
    SWARM_POOL_KICK_CHANCE  = 0x4860,   /* f32 0.01: chance of a random kick per point */
    SWARM_POOL_KICK_AMOUNT  = 0x485C,   /* f32 0.2: kick strength */
    SWARM_POOL_KICK_BIAS    = 0x4858,   /* f32 0.5: centres the random kick around 0 */
};

/* small-data offsets: SMALL_DATA_BELOW(x) = r13 - x */
enum {
    SWARM_SD_RATE           = 0x7080,   /* f32 0.02: damping rate numerator (divided by the count) */
    SWARM_SD_DAMP           = 0x7084,   /* f32 0.975: base velocity damping */
    SWARM_SD_SLOPE_Z        = 0x7088,   /* f32 0.008: per-point z spread */
    SWARM_SD_SLOPE_Y        = 0x708C,   /* f32 0.005: per-point y spread */
    SWARM_SD_SLOPE_X        = 0x7090,   /* f32 0.005: per-point x spread */
    SWARM_SD_PULL_SCALE     = 0x7094,   /* f32 0.05: scale of each object's pull vector */
    SWARM_SD_Y_BIAS         = 0x7098,   /* f32 0.1: constant upward drift on y */
    SWARM_SD_LIMIT_XZ       = 0x70AC,   /* f32 130.0: |x| / |z| bounce limit (also the initial spread) */
    SWARM_SD_LIMIT_Y        = 0x70B0,   /* f32 40.0: |y| bounce limit */
};

/* particle swarm object fields */
enum {
    SWARM_INIT_F1   = 0x30,   /* f32: first Init argument (f1) */
    SWARM_SPRING_K  = 0x34,   /* f32: spring constant k (second Init float) */
    SWARM_FRAME     = 0x38,   /* u32: frame counter */
    SWARM_POS       = 0x3C,   /* u32: pointer to the positions (n x 3 f32) */
    SWARM_VEL       = 0x40,   /* u32: pointer to the velocities (n x 3 f32) */
    SWARM_COUNT     = 0x44,   /* s32: number of points */
    SWARM_FLAG48    = 0x48,   /* u32: cleared by Init */
    SWARM_PREV_X    = 0x4C,   /* previous centre (vec3) */
    SWARM_PREV_Y    = 0x50,
    SWARM_PREV_Z    = 0x54,
    SWARM_CENTRE_X  = 0x58,   /* current centre (vec3), copied from the camera */
    SWARM_CENTRE_Y  = 0x5C,
    SWARM_CENTRE_Z  = 0x60,
};

/* swarm: camera object position (vec3) and stack slots of ParticleSwarm_Update */
enum {
    CAMERA_POS          = 0x174,   /* vec3: camera object position */
    STK_SWARM_PULL_X    = 8,       /* vec3 filled by an object's virtual pull method */
    STK_SWARM_PULL_Y    = 0xC,
    STK_SWARM_PULL_Z    = 0x10,
    STK_SWARM_DELTA_X   = 0x14,    /* vec3: -(centre - previous centre) */
    STK_SWARM_DELTA_Y   = 0x18,
    STK_SWARM_DELTA_Z   = 0x1C,
};

/* TEF dynamic texture object fields and the source texture header it reads */
enum {
    TEX_HEIGHT  = 0,      /* u32 */
    TEX_WIDTH   = 4,      /* u32 */
    TEX_FORMAT  = 8,      /* u32: format word (src+8 | src+0xA << 16) */
    TEX_LINK    = 0xC,    /* list entry linked into TEX_LIST */
    TEX_INFO    = 0x18,   /* texture info built by Nj_SetTextureInfo */
    TEX_LIST    = 0x3C,   /* pointer to the texture list (entry, count) */
    TEX_SRC     = 0x40,   /* source texture header */
    TEX_BUFFER  = 0x44,   /* allocated pixel buffer (2*w*h + 0x20) */
    TEX_NAME    = 0x48,   /* texture name */
    TEXSRC_FORMAT_LO = 8,     /* source header: low format half */
    TEXSRC_FORMAT_HI = 0xA,   /* source header: high format half */
    TEXSRC_WIDTH     = 0x1C,  /* source header: width (u16) */
    TEXSRC_HEIGHT    = 0x1E,  /* source header: height (u16) */
};

/* particle colour/position tables: entry layout of the 0x2C-byte entries (K_PCtrlTab / K_PartTab) */
enum {
    PENT_COLOUR      = 0xC,      /* rgba (4 floats) */
    PENT_FLAGS       = 0x24,     /* u32 flags */
    PENT_KEY         = 0x28,     /* u32 lookup key (0xFFFF = empty slot) */
    PENT_SIZE        = 0x2C,     /* bytes per entry */
    PENT_FLAG_BIT2   = 2,        /* flag set when an entry is updated or appended */
    PENT_KEY_EMPTY   = 0xFFFF,
    PCTRL_TAB_MAX    = 0x20,     /* capacity of the ParticleCtrl table */
    PART_TAB_MAX     = 8,        /* capacity of the Particle table */
    SD_PCTRL_COUNT   = 0x59E4,   /* r13 - x: entries in use in the ParticleCtrl table */
    SD_PART_COUNT    = 0x59E0,   /* r13 - x: entries in use in the Particle table */
    PSRC_POS         = 0xE4,     /* source object: position (vec3) copied into a table entry */
    PSRC_COLOUR      = 0xF0,     /* source object: rgba copied into a table entry */
};

/* game object fields used by the particle creators */
enum {
    OBJ_VTABLE       = 0x18,     /* vtable pointer */
    VT_GET_POS       = 0x104,    /* vtable slot: fill a position (obj, 0x30, out) */
    OBJ_EFFECT_POS   = 0x2FC,    /* vec3: where effect particles spawn */
    FOBJ_POS         = 0x74,     /* field object: position record for particles */
    TARGET_POS       = 0x38,     /* alive target: position (vec3) */
    TARGET_HEIGHT    = 0x300,    /* alive target: height (f32) */
    RGBA_END         = 0x10,     /* colour fade control: end colour (start colour is at +0) */
    RGBA_STEP        = 0x20,     /* colour fade control: current step */
    RGBA_STEPS       = 0x24,     /* colour fade control: number of steps */
};

/* stack slots shared by the creators: a vec3 in the frame, and the two colours of copy_rgba_colors */
enum {
    STK_VEC_X        = 8,
    STK_VEC_Y        = 0xC,
    STK_VEC_Z        = 0x10,
    STK_COPY_X       = 0x14,     /* ParticleCtrlPos_CreateAndPlaySE: copied position */
    STK_COPY_Y       = 0x18,
    STK_COPY_Z       = 0x1C,
    STK_COL_B        = 8,        /* copy_rgba_colors: second colour (4 words at +8..+0x14) */
    STK_COL_B1       = 0xC,
    STK_COL_B2       = 0x10,
    STK_COL_B3       = 0x14,
    STK_COL_A        = 0x18,     /* copy_rgba_colors: first colour (4 words at +0x18..+0x24) */
    STK_COL_A1       = 0x1C,
    STK_COL_A2       = 0x20,
    STK_COL_A3       = 0x24,
};

/* more object fields (names as in the other port files) */
enum {
    OBJ_YAW          = 0x60,     /* TObject: Y rotation (s32 angle) */
    OBJ_SCALE        = 0x68,     /* TObject: scale x (y follows at +0x6C) */
    OBJ_SCALE_Y      = 0x6C,
    OBJ_POS          = 0x38,     /* TObjMotion based: position (vec3) */
    MOTION_FRAME     = 0xC0,     /* TObjMotion: f32 motion frame */
    FIG_POS          = 0x174,    /* figure: position (vec3) */
    FIG_ROT          = 0x184,    /* figure: three rotation words */
    FIG_ROT_Y        = 0x188,
    FIG_ROT_Z        = 0x18C,
    VT_SWARM_PULL    = 0x10,     /* vtable slot: pull method of a swarm attractor */
    LPARAM_DIR       = 0xC,      /* K_LightParams: light direction (vec3) */
    LPARAM_COLOUR    = 0x24,     /* K_LightParams: light colour (rgba) */
};

/* particle ids (named by value) */
enum {
    PTCL_45 = 0x45, PTCL_1D0 = 0x1D0, PTCL_1D1 = 0x1D1, PTCL_1D2 = 0x1D2,
    PTCL_1AB = 0x1AB, PTCL_1AA = 0x1AA, PTCL_6A = 0x6A,
    PTCL_C6 = 0xC6, PTCL_C9 = 0xC9, PTCL_1C5 = 0x1C5, PTCL_1C8 = 0x1C8,
    PTCL_1A8 = 0x1A8, PTCL_1A9 = 0x1A9, PTCL_68 = 0x68, PTCL_69 = 0x69,
    PTCL_153 = 0x153, PTCL_33 = 0x33,
};

/* sound effect played by Particle_CreateAndPlaySE */
#define SE_PARTICLE_STING 0x4001A312u

/* ===================================================================================== */
/* particle effect creators (virtual call through obj->vtable +0x104)                      */
/* ===================================================================================== */

/* `if (mode == 0)`: the object's virtual method (vtable = *(obj+0x18), slot at +0x104) is called as
 * vfn(obj, 0x30, frame+8) to fill a position in frame+8, then Particle_Create(frame+8, id). */
static void create_via_vfunc(CPUState* ctx, u32 obj, u32 sp, u32 id) {
    /* find the object's position method in its vtable */
    const u32 vtable = rd(ctx, obj + OBJ_VTABLE);
    const u32 vfn = rd(ctx, vtable + VT_GET_POS);
    ctx->gpr[12] = vfn;
    /* fill the position in the frame, then create the particle there */
    guest_call(ctx, vfn, obj, 0x30, sp + STK_VEC_X);
    ctx->gpr[3] = guest_call(ctx, K_Particle_Create, sp + STK_VEC_X, id);
}

/* PSO3_Particle_CreateThunk4 / Thunk3 / Thunk2(obj r3, r4, r5, mode r6) (originals: 0x801D3F68,
 * 0x801D3FB0, 0x801D4420; 18 ins): when mode == 0 a position is fetched through the object's virtual
 * method and a particle created at it with the id 0x1AB / 0x1AA / 0x6A. */
static void create_thunk(CPUState* ctx, u32 id) {
    const u32 obj = ctx->gpr[3];
    const s32 mode = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* only mode 0 creates a particle */
    if (mode == 0) create_via_vfunc(ctx, obj, sp, id);
    port_frame_leave(ctx, 0x20);
}

/* the two CopyRgba_Thunk{A,B} builders: copy two 4-word colours from the tables (t0 .. t0+0xC and t1
 * .. t1+0xC) to frame+0x18 / frame+8, clamp the step (r4 < 0 -> 10), then
 * CopyRgba_Thunk(obj + 0xA4, frame+0x18, frame+8, step) */
static void copy_rgba_colors(CPUState* ctx, u32 t0, u32 t1) {
    const u32 obj = ctx->gpr[3];
    s32 step = (s32)ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* load both colours from the tables */
    const u32 r12 = rd(ctx, t0), r11 = rd(ctx, t0 + 4), r10 = rd(ctx, t0 + 8), r9 = rd(ctx, t0 + 12);
    const u32 r7 = rd(ctx, t1), r6 = rd(ctx, t1 + 4), r5 = rd(ctx, t1 + 8), r0 = rd(ctx, t1 + 12);
    /* store the first colour, then the second, in the frame */
    wr(ctx, sp + STK_COL_A, r12);
    wr(ctx, sp + STK_COL_A1, r11);
    wr(ctx, sp + STK_COL_A2, r10);
    wr(ctx, sp + STK_COL_A3, r9);
    wr(ctx, sp + STK_COL_B, r7);
    wr(ctx, sp + STK_COL_B1, r6);
    wr(ctx, sp + STK_COL_B2, r5);
    wr(ctx, sp + STK_COL_B3, r0);
    /* a negative step count means the default of 10 */
    if (step < 0) step = 10;
    ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_CopyRgba_Thunk, obj + 0xA4, sp + STK_COL_A, sp + STK_COL_B, (u32)step);
    port_frame_leave(ctx, 0x30);
}

/* ======================================================================================
 * Particles
 * ====================================================================================== */

/* PSO3_Particle_CreateAndPlaySE(a, b, c, pos) (original: 0x800641A4, 16 ins): creates particle 0x45
 * at `pos` (r6), then plays sound effect 0x4001A312 (SE_Play(id, 0, 0, 0)). Plays a sound. */
void port_Particle_CreateAndPlaySE(CPUState* ctx) {
    const u32 pos = ctx->gpr[6];
    /* particle, then its sound */
    guest_call(ctx, K_Particle_Create, pos, PTCL_45);
    ctx->gpr[3] = guest_call(ctx, K_SE_Play, SE_PARTICLE_STING, 0, 0, 0);
}

/* PSO3_Particle_CreateThunk(pos) (original: 0x8006482C, 26 ins): copies the 3 floats at *pos to a
 * local and creates particles 0x1D0 and 0x1D1 at it, then 0x1D2 with y lowered by the constant
 * r2-0x7400. */
void port_Particle_CreateThunk(CPUState* ctx) {
    const u32 pos = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* copy the position into the frame */
    const u32 a = read_u32(ctx, pos), b = read_u32(ctx, pos + 4), c = read_u32(ctx, pos + 8);
    write_u32(ctx, sp + STK_VEC_X, a);
    write_u32(ctx, sp + STK_VEC_Y, b);
    write_u32(ctx, sp + STK_VEC_Z, c);
    /* two particles at the position itself */
    guest_call(ctx, K_Particle_Create, sp + STK_VEC_X, PTCL_1D0);
    guest_call(ctx, K_Particle_Create, sp + STK_VEC_X, PTCL_1D1);
    /* the third sits lower by POOL_DROP_Y (f32 15.0) */
    putf(ctx, sp + STK_VEC_Y, fsubs(getf(ctx, sp + STK_VEC_Y), read_toc_f32(ctx, -POOL_DROP_Y)));
    ctx->gpr[3] = guest_call(ctx, K_Particle_Create, sp + STK_VEC_X, PTCL_1D2);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_CreateViaThunkA(a, pos) (original: 0x80064894, 9 ins): CreateThunk(r4) */
void port_Particle_CreateViaThunkA(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Particle_CreateThunk, ctx->gpr[4]);
}

/* PSO3_Particle_CreateViaThunkB(a, b, c, pos) (original: 0x800648B8, 9 ins): CreateThunk(r6) */
void port_Particle_CreateViaThunkB(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, PSO3_Particle_CreateThunk, ctx->gpr[6]);
}

/* PSO3_Particle_CreateAtFoundTarget(a, b, key, idx) (original: 0x80065B5C, 22 ins): finds an alive
 * target with FindAliveTarget(key, (s16)idx); when found copies its position (+0x38) and height
 * (+0x300) to a local vec3, otherwise the local stays as the stack left it; creates particle 0x45
 * there. */
void port_Particle_CreateAtFoundTarget(CPUState* ctx) {
    const u32 key = ctx->gpr[5], idx = (u32)(s32)(s16)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* look for an alive target */
    const u32 t = guest_call(ctx, K_FieldObj_FindAliveTarget, key, idx);
    /* found: use its position and height */
    if (t != 0) {
        guest_call(ctx, K_Vec3_Copy, sp + STK_VEC_X, t + TARGET_POS);
        putf(ctx, sp + STK_VEC_Y, getf(ctx, t + TARGET_HEIGHT));
    }
    /* create the particle at the local position */
    ctx->gpr[3] = guest_call(ctx, K_Particle_Create, sp + STK_VEC_X, PTCL_45);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleCtrl_CopyPosAndRgba2(outPos, outRgba, key) (original: 0x8008F0E8, 41 ins): looks up
 * `key` among the first r13-0x59E4 entries of the 0x2C-byte table at 0x8049AB1C (key at +0x28);
 * on a hit copies the entry's position and colour out, otherwise the defaults (light colour +0x24 and
 * light direction +0xC). */
void port_ParticleCtrl_CopyPosAndRgba2(CPUState* ctx) {
    const u32 outp = ctx->gpr[3], outc = ctx->gpr[4], key = ctx->gpr[5];
    const s32 n = (s32)read_u32(ctx, SD(-SD_PCTRL_COUNT));
    u32 off = 0;
    /* search the table for the key */
    for (s32 i = 0; i < n; i++, off += PENT_SIZE) {
        const u32 e = K_PCtrlTab + off;
        if (key == read_u32(ctx, e + PENT_KEY)) {
            guest_call(ctx, K_Vec3_Copy, outp, e);
            ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_CopyRgba, outc, e + PENT_COLOUR);
            return;
        }
    }
    /* not found: the light defaults */
    guest_call(ctx, K_ParticleCtrl_CopyRgba, outc, K_LightParams + LPARAM_COLOUR);
    ctx->gpr[3] = guest_call(ctx, K_Vec3_Copy, outp, K_LightParams + LPARAM_DIR);
}

/* PSO3_Particle_CopyColorAndPos(key, pos, rgba) (original: 0x8008F23C, 75 ins): when fewer than 8
 * entries are in use (r13-0x59E0), looks in the 8-entry table at 0x8049B09C (0x2C bytes each) for the
 * entry with this key (stopping at an empty 0xFFFF key); a hit is updated in place, otherwise a new
 * entry is appended at index r13-0x59E0 (which then increments). Updating = key, pos (vec3 at +0),
 * colour (+0xC), flag bit 2 of +0x24. */
void port_Particle_CopyColorAndPos(CPUState* ctx) {
    const u32 key = ctx->gpr[3], pos = ctx->gpr[4], col = ctx->gpr[5];
    if ((s32)read_u32(ctx, SD(-SD_PART_COUNT)) >= PART_TAB_MAX) return;
    /* table full: nothing to do (above); else look for an existing entry with this key */
    bool append = true;
    u32 off = 0;
    for (int i = 0; i < PART_TAB_MAX; i++, off += PENT_SIZE) {
        const u32 e = K_PartTab + off;
        const u32 k = read_u32(ctx, e + PENT_KEY);
        /* hit: update the entry in place */
        if (key == k) {
            write_u32(ctx, e + PENT_KEY, key);
            guest_call(ctx, K_Vec3_Copy, e, pos);
            guest_call(ctx, K_ParticleCtrl_CopyRgba, e + PENT_COLOUR, col);
            append = false;
            write_u32(ctx, e + PENT_FLAGS, read_u32(ctx, e + PENT_FLAGS) | PENT_FLAG_BIT2);
            break;
        }
        if (k == PENT_KEY_EMPTY) break;
    }
    /* miss: append a new entry and count it */
    if (append) {
        const u32 d = K_PartTab + read_u32(ctx, SD(-SD_PART_COUNT)) * PENT_SIZE;
        write_u32(ctx, d + PENT_KEY, key);
        guest_call(ctx, K_Vec3_Copy, d, pos);
        const u32 d2 = K_PartTab + read_u32(ctx, SD(-SD_PART_COUNT)) * PENT_SIZE;
        guest_call(ctx, K_ParticleCtrl_CopyRgba, d2 + PENT_COLOUR, col);
        const u32 n = read_u32(ctx, SD(-SD_PART_COUNT));
        write_u32(ctx, SD(-SD_PART_COUNT), n + 1);
        const u32 e = K_PartTab + n * PENT_SIZE;
        write_u32(ctx, e + PENT_FLAGS, read_u32(ctx, e + PENT_FLAGS) | PENT_FLAG_BIT2);
    }
}

/* PSO3_ParticleCtrl_CopyPosAndRgba(key, src) (original: 0x8008F368, 32 ins): appends an entry to
 * the 0x2C-byte table at 0x8049AB1C when fewer than 0x20 are in use (r13-0x59E4): key at +0x28,
 * position from src+0xE4, colour from src+0xF0; the count increments. */
void port_ParticleCtrl_CopyPosAndRgba(CPUState* ctx) {
    const u32 key = ctx->gpr[3], src = ctx->gpr[4];
    const s32 n = (s32)read_u32(ctx, SD(-SD_PCTRL_COUNT));
    if (n >= PCTRL_TAB_MAX) return;
    const u32 d = K_PCtrlTab + (u32)n * PENT_SIZE;
    /* new entry: key, position, colour */
    write_u32(ctx, d + PENT_KEY, key);
    guest_call(ctx, K_Vec3_Copy, d, src + PSRC_POS);
    const u32 d2 = K_PCtrlTab + read_u32(ctx, SD(-SD_PCTRL_COUNT)) * PENT_SIZE;
    ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_CopyRgba, d2 + PENT_COLOUR, src + PSRC_COLOUR);
    /* one more entry in use */
    write_u32(ctx, SD(-SD_PCTRL_COUNT), read_u32(ctx, SD(-SD_PCTRL_COUNT)) + 1);
}

/* PSO3_ParticleCtrl_CopyRgba_Thunk6() (original: 0x8009FC6C, 12 ins): CopyRgba(0x8053D370, 0x804A0790) */
void port_ParticleCtrl_CopyRgba_Thunk6(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_CopyRgba, G_NJ_ENV_VALUE, G_PARTICLE_RGBA_SCRATCH);
}

/* PSO3_ParticleCtrl_CopyRgba_Thunk5() (original: 0x8009FD00, 12 ins): CopyRgba(0x804A0790, 0x8053D370) */
void port_ParticleCtrl_CopyRgba_Thunk5(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_CopyRgba, G_PARTICLE_RGBA_SCRATCH, G_NJ_ENV_VALUE);
}

/* PSO3_ParticleCtrl_CopyRgba_Thunk9(x) (original: 0x8009FC24, 15 ins): RestorePair, Thunk6, Restore3194
 * (restores the render-state words from their backup slots around a colour copy) */
void port_ParticleCtrl_CopyRgba_Thunk9(CPUState* ctx) {
    const u32 x = ctx->gpr[3];
    guest_call(ctx, K_Global_RestorePair);
    guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_Thunk6, x);
    ctx->gpr[3] = guest_call(ctx, K_Global_Restore3194, x);
}

/* PSO3_ParticleCtrl_CopyRgba_Thunk8(x) (original: 0x8009FCB0, 15 ins): Copy3194, Thunk5, SavePair */
void port_ParticleCtrl_CopyRgba_Thunk8(CPUState* ctx) {
    const u32 x = ctx->gpr[3];
    guest_call(ctx, K_Global_Copy3194);
    guest_call(ctx, PSO3_ParticleCtrl_CopyRgba_Thunk5, x);
    ctx->gpr[3] = guest_call(ctx, K_Global_SavePair, x);
}

/* PSO3_Particle_CreateAtObjViaThunk2(obj) (original: 0x800D0A40, 14 ins): CreateAtObjThunk2(obj + 4,
 * Object_GetAt18(obj)) */
void port_Particle_CreateAtObjViaThunk2(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 r = guest_call(ctx, K_Object_GetAt18, obj);
    ctx->gpr[3] = guest_call(ctx, PSO3_Particle_CreateAtObjThunk2, obj + 4, r);
}

/* PSO3_Particle_CreateAtObjThunk2(a, b) (original: 0x800D0A78, 9 ins): CreateAtObjThunk(a, b, 0x23A) */
void port_Particle_CreateAtObjThunk2(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Particle_CreateAtObjThunk, ctx->gpr[3], ctx->gpr[4], 0x23A);
}

/* PSO3_Particle_CreateOnFieldObj_Thunk2(p) (original: 0x800D10DC, 10 ins):
 * CreateOnFieldObj_Thunk(p + 4, *(u16*)p) */
void port_Particle_CreateOnFieldObj_Thunk2(CPUState* ctx) {
    const u32 p = ctx->gpr[3];
    ctx->gpr[3] = guest_call(ctx, PSO3_Particle_CreateOnFieldObj_Thunk, p + 4, read_u16(ctx, p));
}

/* ======================================================================================
 * Particle creation thunks, vector helpers
 * ====================================================================================== */

/* PSO3_Particle_CreateOnFieldObj_Thunk(a, b) (original: 0x800D1104, 21 ins): CreateOnFieldObj(a, b, 5),
 * (a, b, 0x2C), (a, b, 0x3B) */
void port_Particle_CreateOnFieldObj_Thunk(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    guest_call(ctx, K_Particle_CreateOnFieldObj, a, b, 5);
    guest_call(ctx, K_Particle_CreateOnFieldObj, a, b, 0x2C);
    ctx->gpr[3] = guest_call(ctx, K_Particle_CreateOnFieldObj, a, b, 0x3B);
}

/* PSO3_TEF_CreateDynamicTexture(obj, src, name) (original: 0x800FD868, 53 ins): obj+0x40 = src,
 * obj+0x48 = name; width/height (obj+4 / +0) from src+0x1C / +0x1E, format word obj+8 = src+8 |
 * src+0xA << 16; allocates 2*w*h + 0x20 bytes (obj+0x44); links obj+0xC into the list at obj+0x3C
 * (count 1), builds the texture info at obj+0x18 over buffer + 0x20 (format 5), names it (flags
 * 0x40800000) and loads it (psoLoadTexture). Allocates memory, uploads a texture. */
void port_TEF_CreateDynamicTexture(CPUState* ctx) {
    const u32 o = ctx->gpr[3];
    write_u32(ctx, o + TEX_SRC, ctx->gpr[4]);
    write_u32(ctx, o + TEX_NAME, ctx->gpr[5]);
    write_u32(ctx, o + TEX_WIDTH, read_u16(ctx, read_u32(ctx, o + TEX_SRC) + TEXSRC_WIDTH));
    write_u32(ctx, o + TEX_HEIGHT, read_u16(ctx, read_u32(ctx, o + TEX_SRC) + TEXSRC_HEIGHT));
    const u32 s = read_u32(ctx, o + TEX_SRC);
    write_u32(ctx, o + TEX_FORMAT, read_u16(ctx, s + TEXSRC_FORMAT_LO));
    const u32 hi = read_u16(ctx, s + TEXSRC_FORMAT_HI);
    write_u32(ctx, o + TEX_FORMAT, read_u32(ctx, o + TEX_FORMAT) | (hi << 16));
    const u32 bytes = read_u32(ctx, o) * (read_u32(ctx, o + TEX_WIDTH) << 1) + 0x20;
    write_u32(ctx, o + TEX_BUFFER, guest_call(ctx, K_SysAlloc2, bytes));
    const u32 list = read_u32(ctx, o + TEX_LIST);
    write_u32(ctx, list, o + TEX_LINK);
    write_u32(ctx, read_u32(ctx, o + TEX_LIST) + 4, 1);
    guest_call(ctx, K_Nj_SetTextureInfo, o + TEX_INFO, read_u32(ctx, o + TEX_BUFFER) + 0x20, 5, read_u32(ctx, o + TEX_WIDTH), read_u32(ctx, o));
    guest_call(ctx, K_Nj_SetTextureName, o + TEX_LINK, o + TEX_INFO, read_u32(ctx, o + TEX_FORMAT), 0x40800000u);
    ctx->gpr[3] = guest_call(ctx, K_psoLoadTexture, read_u32(ctx, o + TEX_LIST));
}

/* PSO3_Particle_CreateThunk5(pos) (original: 0x801A3454, 9 ins): Particle_Create(pos, 0x1BF). */
void port_Particle_CreateThunk5(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Particle_Create, ctx->gpr[3], 0x1BF);
}

/* PSO3_Particle_CreateNormalized(r3, r4, r5) (original: 0x801A3478, 12 ins): Vec3_Normalize_Thunk(r4,
 * frame+8, r5) then Particle_CreateThunk5(frame+8). */
void port_Particle_CreateNormalized(CPUState* ctx) {
    const u32 a = ctx->gpr[4], c = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    guest_call(ctx, PSO3_Nj_Vec3_Normalize_Thunk, a, sp + 8, c);
    ctx->gpr[3] = guest_call(ctx, PSO3_Particle_CreateThunk5, sp + 8);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_CreateOnFieldObj_Thunk3(r3, r4) (original: 0x801ABFB4, 9 ins): CreateOnFieldObj(r3,
 * r4, 0x1AF). */
void port_Particle_CreateOnFieldObj_Thunk3(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Particle_CreateOnFieldObj, ctx->gpr[3], ctx->gpr[4], 0x1AF);
}

/* PSO3_Particle_CreateAtMotionEntryAlt(a r3, b r4) (original: 0x801ABFD8, 18 ins):
 * CreateWithArg_Thunk(a, b, 0xA2) then CreateAtMotionEntry(a, b, 0xA6, 2). */
void port_Particle_CreateAtMotionEntryAlt(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    guest_call(ctx, K_Particle_CreateWithArg_Thunk, a, b, 0xA2);
    ctx->gpr[3] = guest_call(ctx, K_Particle_CreateAtMotionEntry, a, b, 0xA6, 2);
}

/* PSO3_Particle_CreateAtObjThunk4(a, b) (original: 0x801AC020, 23 ins): CreateAtMotionEntry(a, b,
 * 0x23D, 2); CreateAtMotionEntry(a, b, 0x23F, 0); CreateAtObjThunk(a, b, 0x23E). */
void port_Particle_CreateAtObjThunk4(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    guest_call(ctx, K_Particle_CreateAtMotionEntry, a, b, 0x23D, 2);
    guest_call(ctx, K_Particle_CreateAtMotionEntry, a, b, 0x23F, 0);
    ctx->gpr[3] = guest_call(ctx, K_Particle_CreateAtObjThunk, a, b, 0x23E);
}

/* PSO3_Particle_CreateAtObjThunk3(a, b) (original: 0x801AC07C, 23 ins): the same with 0x237 (2),
 * 0x239 (0), 0x238. */
void port_Particle_CreateAtObjThunk3(CPUState* ctx) {
    const u32 a = ctx->gpr[3], b = ctx->gpr[4];
    guest_call(ctx, K_Particle_CreateAtMotionEntry, a, b, 0x237, 2);
    guest_call(ctx, K_Particle_CreateAtMotionEntry, a, b, 0x239, 0);
    ctx->gpr[3] = guest_call(ctx, K_Particle_CreateAtObjThunk, a, b, 0x238);
}

/* PSO3_Particle_CreateWithArg_Thunk(r3, pos r4, id r5) (original: 0x801AC238, 12 ins):
 * Particle_CreateWithArg(r4, r5, 0x2000). */
void port_Particle_CreateWithArg_Thunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Particle_CreateWithArg, ctx->gpr[4], ctx->gpr[5], 0x2000);
}

/* PSO3_Particle_CreateAtMotionEntry(r3, r4, r5, entry r6) (original: 0x801AC268, 25 ins):
 * p = CreateAtObjThunk(r3, r4, r5); when p: TObjMotion_SetTargetFlag200(p, BinModel_GetEntry_Thunk(
 * entry), Global_Get5cac(), 0, 1, f1 = r2-0x5084). Returns p. */
void port_Particle_CreateAtMotionEntry(CPUState* ctx) {
    const u32 entry = ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    /* create the particle at the object */
    const u32 p = guest_call(ctx, K_Particle_CreateAtObjThunk, ctx->gpr[3], ctx->gpr[4], ctx->gpr[5]);
    /* when made, point its motion at the model entry */
    if (p != 0) {
        const u32 g = guest_call(ctx, PSO3_Global_Get5cac);                /* Global_Get5cac */
        const u32 e = guest_call(ctx, PSO3_BinModel_GetEntry_Thunk, entry);         /* BinModel_GetEntry_Thunk */
        setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_MOTION_F1)));
        guest_call(ctx, K_TObjMotion_SetTargetFlag200, p, e, g, 0, 1);
    }
    ctx->gpr[3] = p;
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleCtrl_NewFromTablesAtObj(r3, id r4, tables r5) (original: 0x801AC2CC, 32 ins): finds the
 * field object `id`; none -> 0. Else a position-record {0, 0, 0xFFFF8000} in frame+8 and
 * ParticleCtrl_NewFromTables(obj + 0x74, frame+8, tables, 0x50); when it made one TObj_SetU16_2E(it,
 * id). Returns the particle (or 0). */
void port_ParticleCtrl_NewFromTablesAtObj(CPUState* ctx) {
    const u32 id = ctx->gpr[4], tables = ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* the field object must exist */
    const u32 fo = guest_call(ctx, K_FieldObj_FindById, id);
    if (fo == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* position record {0, 0, 0xFFFF8000} */
        wr(ctx, sp + STK_VEC_Y, 0);
        wr(ctx, sp + STK_VEC_X, 0);
        wr(ctx, sp + STK_VEC_Z, 0xFFFF8000u);
        /* create from the tables, tag with the id */
        const u32 p = guest_call(ctx, K_ParticleCtrl_NewFromTables, fo + FOBJ_POS, sp + STK_VEC_X, tables, 0x50);
        if (p != 0) guest_call(ctx, K_TObj_SetU16_2E, p, id);
        ctx->gpr[3] = p;
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_CreateOnFieldObj(r3, id r4, arg r5) (original: 0x801AC34C, 26 ins): finds the field
 * object `id` (none -> 0); p = Particle_CreateWithArg(obj + 0x74, arg, 0x50); when p: TObj_SetU16_2E(p,
 * id). Returns p. */
void port_Particle_CreateOnFieldObj(CPUState* ctx) {
    const u32 id = ctx->gpr[4], arg = ctx->gpr[5];
    port_frame_enter(ctx, 0x10);
    /* the field object must exist */
    const u32 fo = guest_call(ctx, K_FieldObj_FindById, id);
    if (fo == 0) {
        ctx->gpr[3] = 0;
    } else {
        /* create at the object, tag with the id */
        const u32 p = guest_call(ctx, K_Particle_CreateWithArg, fo + FOBJ_POS, arg, 0x50);
        if (p != 0) guest_call(ctx, K_TObj_SetU16_2E, p, id);
        ctx->gpr[3] = p;
    }
    port_frame_leave(ctx, 0x10);
}

/* PSO3_Particle_CreateAtObjThunk(r3, pos r4, id r5) (original: 0x801AC3B4, 10 ins):
 * Particle_Create(r4, r5). */
void port_Particle_CreateAtObjThunk(CPUState* ctx) {
    ctx->gpr[3] = guest_call(ctx, K_Particle_Create, ctx->gpr[4], ctx->gpr[5]);
}

void port_Particle_CreateThunk4(CPUState* ctx) { create_thunk(ctx, PTCL_1AB); }

void port_Particle_CreateThunk3(CPUState* ctx) { create_thunk(ctx, PTCL_1AA); }

void port_Particle_CreateThunk2(CPUState* ctx) { create_thunk(ctx, PTCL_6A); }

/* PSO3_Particle_CreateAndSetXY40(obj r3, r4, pos r5, mode r6) (original: 0x801D3FF8, 37 ins): mode 0:
 * Particle_Create(obj + 0x2FC, 0xC6) and (obj + 0x2FC, 0xC9). Mode 1: p = Particle_Create(pos,
 * 0x1C5) and, when made, TObj_SetXY40(p, k, k) with k = r2-0x4A3C; then the same with 0x1C8. */
void port_Particle_CreateAndSetXY40(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], pos = ctx->gpr[5];
    const s32 mode = (s32)ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    /* mode 0: two particles at the object's effect position */
    if (mode == 0) {
        guest_call(ctx, K_Particle_Create, obj + OBJ_EFFECT_POS, PTCL_C6);
        guest_call(ctx, K_Particle_Create, obj + OBJ_EFFECT_POS, PTCL_C9);
    }
    /* mode 1: two particles at pos, each scaled with TObj_SetXY40 */
    if (mode == 1) {
        u32 p = guest_call(ctx, K_Particle_Create, pos, PTCL_1C5);
        if (p != 0) {
            setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_XY40_SCALE)));
            ctx->fpr[2] = ctx->fpr[1];
            guest_call(ctx, K_TObj_SetXY40, p);
        }
        p = guest_call(ctx, K_Particle_Create, pos, PTCL_1C8);
        if (p != 0) {
            setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_XY40_SCALE)));
            ctx->fpr[2] = ctx->fpr[1];
            ctx->gpr[3] = guest_call(ctx, K_TObj_SetXY40, p);
        }
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_CreateOnly(obj r3, r4, pos r5, mode r6) (original: 0x801D408C, 27 ins): mode 0:
 * Particle_Create(obj + 0x2FC, 0xC6), (obj + 0x2FC, 0xC9); mode 1: Particle_Create(pos, 0x1C5),
 * (pos, 0x1C8). */
void port_Particle_CreateOnly(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], pos = ctx->gpr[5];
    const s32 mode = (s32)ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    /* mode 0: object's effect position; mode 1: pos */
    if (mode == 0) {
        guest_call(ctx, K_Particle_Create, obj + OBJ_EFFECT_POS, PTCL_C6);
        ctx->gpr[3] = guest_call(ctx, K_Particle_Create, obj + OBJ_EFFECT_POS, PTCL_C9);
    }
    if (mode == 1) {
        guest_call(ctx, K_Particle_Create, pos, PTCL_1C5);
        ctx->gpr[3] = guest_call(ctx, K_Particle_Create, pos, PTCL_1C8);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_CreateById3(obj r3, r4, pos r5, mode r6) (original: 0x801D40F8, 36 ins): mode 0: a
 * position through the object's virtual method, Particle_Create(it, 0x1A8) and (it, 0x1A9). Mode 1:
 * Particle_CreateWithArg(pos, 0xC8, 0x40) and ParticleCtrl_NewById3(pos, 0x101, 0, 0x1E, 0x40). */
void port_Particle_CreateById3(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], pos = ctx->gpr[5];
    const s32 mode = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* mode 0: ask the object for a position, create two particles there */
    if (mode == 0) {
        const u32 vfn = rd(ctx, rd(ctx, obj + OBJ_VTABLE) + VT_GET_POS);
        ctx->gpr[12] = vfn;
        guest_call(ctx, vfn, obj, 0x30, sp + STK_VEC_X);
        guest_call(ctx, K_Particle_Create, sp + STK_VEC_X, PTCL_1A8);
        ctx->gpr[3] = guest_call(ctx, K_Particle_Create, sp + STK_VEC_X, PTCL_1A9);
    }
    /* mode 1: particle and controller at pos */
    if (mode == 1) {
        guest_call(ctx, K_Particle_CreateWithArg, pos, 0xC8, 0x40);
        ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_NewById3, pos, 0x101, 0, 0x1E, 0x40);
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_CreateById3B(obj r3, r4, pos r5, mode r6) (original: 0x801D4580, 29 ins): mode 0: a
 * position through the virtual method, Particle_Create(it, 0x68); mode 1: ParticleCtrl_NewById3(pos,
 * 0x18, 0, 5, 0x40). */
void port_Particle_CreateById3B(CPUState* ctx) {
    const u32 obj = ctx->gpr[3], pos = ctx->gpr[5];
    const s32 mode = (s32)ctx->gpr[6];
    const u32 sp = port_frame_enter(ctx, 0x20);
    /* mode 0: position from the object; mode 1: controller at pos */
    if (mode == 0) create_via_vfunc(ctx, obj, sp, PTCL_68);
    if (mode == 1) ctx->gpr[3] = guest_call(ctx, K_ParticleCtrl_NewById3, pos, 0x18, 0, 5, 0x40);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_Particle_CreateAndAlloc(obj r3, owner r4, arg r5, mode r6) (original: 0x801D44F4, 35 ins):
 * mode 0: Particle_Create(obj + 0x2FC, 0x69). Mode 1: two 0x50-byte allocations (Heap_Alloc), each
 * constructed with TCircleMarker_Create(mem, the word at r13-0x5054, arg, owner+0x60) - the second
 * with owner+0x60 - 0x8000 - only when the allocation succeeded. */
void port_Particle_CreateAndAlloc(CPUState* ctx) {
    static const u32 K_TCircleMarker_Create = PSO3_TCircleMarker_Create;
    const u32 obj = ctx->gpr[3], owner = ctx->gpr[4], arg = ctx->gpr[5];
    const s32 mode = (s32)ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    /* mode 0: one particle at the effect position */
    if (mode == 0) ctx->gpr[3] = guest_call(ctx, K_Particle_Create, obj + OBJ_EFFECT_POS, PTCL_69);
    /* mode 1: two circle markers, the second turned by 0x8000 */
    if (mode == 1) {
        u32 m = guest_call(ctx, K_Heap_Alloc, 0x50);
        if (m != 0) {
            const u32 r4 = rd(ctx, G_WEIGHT_OWNER_PTR);
            const u32 r6 = rd(ctx, owner + OBJ_YAW);
            ctx->gpr[3] = guest_call(ctx, K_TCircleMarker_Create, m, r4, arg, r6);
        }
        m = guest_call(ctx, K_Heap_Alloc, 0x50);
        if (m != 0) {
            const u32 r6 = rd(ctx, owner + OBJ_YAW);
            const u32 r4 = rd(ctx, G_WEIGHT_OWNER_PTR);
            ctx->gpr[3] = guest_call(ctx, K_TCircleMarker_Create, m, r4, arg, r6 - 0x8000u);
        }
    }
    port_frame_leave(ctx, 0x20);
}

     /* the double 0x4330000080000000 (2^52 + 2^31) */

/* PSO3_ParticleSwarm_Update(swarm r3, objs r4, count r5) (original: 0x801E0810, 341 ins, loops 2,
 * indirect calls 1). The swarm object: +0x34 spring k, +0x38 frame counter, +0x3C positions (n x 3
 * floats), +0x40 velocities, +0x44 n, +0x4C previous centre, +0x58 centre. Per call: counter++;
 * centre = camera (r13-0x5DB8) + 0x174 when there is one; delta = -(centre - previous) in frame+0x14,
 * previous = centre, delta zeroed when k == r2-0x4870 or |delta| > r2-0x486C. Then for each point i
 * (12 bytes): sum = the `count` objects' pulls (every object's virtual method, slot +0x10 of its
 * vtable, is called (obj, position, frame+8) and its vector * r13-0x7094 accumulated, fused); with
 * probability (rand * r2-0x4864 < r2-0x4860) a random kick on the three velocity components;
 * velocity = velocity * (f25 * i + r13-0x7084) + sum; position += delta + sum + (i - n/2 or i) *
 * r13-0x7090 / 0x708C / 0x7088 terms (all fused / single-rounded as the original); finally for each
 * axis with |position| > r13-0x70AC (x, z) / r13-0x70B0 (y) the position is pulled back
 * (k * -position + sum + c, fused). Host effect: calls rand() (the RNG state advances: the fuzzer
 * cannot rewind it) and the objects' virtual methods. The loops are bounded by n (+0x44, signed) and
 * count (r5, signed). */
void port_ParticleSwarm_Update(CPUState* ctx) {
    const u32 sw = ctx->gpr[3], objs = ctx->gpr[4];
    const s32 count = (s32)ctx->gpr[5];
    const u32 sp = port_frame_enter(ctx, 0xE0);
    /* frame counter++ */
    wr(ctx, sw + SWARM_FRAME, rd(ctx, sw + SWARM_FRAME) + 1);
    /* centre follows the camera; delta = -(centre - previous centre) */
    const u32 cam = rd(ctx, G_GAME_CAMERA_OBJ);
    if (cam != 0) guest_call(ctx, K_Vec3_Copy, sw + SWARM_CENTRE_X, cam + CAMERA_POS);
    {
        f64 f0;
        f0 = round_to_single(lfs(ctx, sw + SWARM_CENTRE_X) - lfs(ctx, sw + SWARM_PREV_X));
        stfs(ctx, sp + STK_SWARM_DELTA_X, -f0);
        f0 = round_to_single(lfs(ctx, sw + SWARM_CENTRE_Y) - lfs(ctx, sw + SWARM_PREV_Y));
        stfs(ctx, sp + STK_SWARM_DELTA_Y, -f0);
        f0 = round_to_single(lfs(ctx, sw + SWARM_CENTRE_Z) - lfs(ctx, sw + SWARM_PREV_Z));
        stfs(ctx, sp + STK_SWARM_DELTA_Z, -f0);
    }
    /* previous centre = centre; ignore the delta when k == 1.0 or the step is longer than 50 */
    guest_call(ctx, K_Vec3_Copy, sw + SWARM_PREV_X, sw + SWARM_CENTRE_X);
    bool zero_delta;
    if (lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_ONE)) == lfs(ctx, sw + SWARM_SPRING_K)) {
        zero_delta = true;
    } else {
        guest_call(ctx, K_Nj_Vec3_Length, sp + STK_SWARM_DELTA_X);
        zero_delta = ctx->fpr[1] > lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_MAX_STEP));           /* ble skips the zeroing */
    }
    if (zero_delta) {
        const f64 z = lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_ZERO));
        stfs(ctx, sp + STK_SWARM_DELTA_X, z);
        stfs(ctx, sp + STK_SWARM_DELTA_Y, z);
        stfs(ctx, sp + STK_SWARM_DELTA_Z, z);
    }
    /* constants for the per-point loop (int -> float via the 2^52 bias trick) */
    const f64 bias = lfd(ctx, K_TWO52_BIAS);                       /* f29 */
    {
        const s32 nn = (s32)rd(ctx, sw + SWARM_COUNT);
        wr(ctx, sp + 0x20, 0x43300000u);
        wr(ctx, sp + 0x24, (u32)nn ^ 0x80000000u);
    }
    const f64 n_f = round_to_single(magic(0x43300000u, rd(ctx, sp + 0x24)) - bias);
    const f64 c_rate = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_RATE));
    const f64 f30 = lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_RAND_SCALE));
    const f64 f31 = lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_KICK_CHANCE));
    const f64 f25 = round_to_single(c_rate / n_f);
    s32 i = 0;
    u32 off = 0;                                                   /* r25 = i * 12 */
    for (;;) {
        const s32 n = (s32)rd(ctx, sw + SWARM_COUNT);
        if (!(i < n)) break;
        f64 f28 = lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_ZERO)), f27 = f28, f26 = f28;
        const s32 half = n / 2;                                    /* srawi + addze: toward zero */
        const s32 d = i - half;                                    /* r29 */
        for (s32 j = 0; j < count; j++) {
            const u32 o = rd(ctx, objs + 4u * (u32)j);
            const u32 vfn = rd(ctx, rd(ctx, o) + VT_SWARM_PULL);
            ctx->gpr[12] = vfn;
            guest_call(ctx, vfn, o, rd(ctx, sw + SWARM_POS) + off, sp + STK_SWARM_PULL_X);
            const f64 f2 = lfs(ctx, sp + STK_SWARM_PULL_X);
            const f64 f3 = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_PULL_SCALE));
            const f64 f1 = lfs(ctx, sp + STK_SWARM_PULL_Y);
            const f64 f0 = lfs(ctx, sp + STK_SWARM_PULL_Z);
            f28 = fmadds(ctx, f2, f3, f28);
            f27 = fmadds(ctx, f1, f3, f27);
            f26 = fmadds(ctx, f0, f3, f26);
        }
        guest_call(ctx, K_rand);
        wr(ctx, sp + 0x20, 0x43300000u);
        wr(ctx, sp + 0x24, ctx->gpr[3] ^ 0x80000000u);
        {
            f64 t = round_to_single(magic(0x43300000u, rd(ctx, sp + 0x24)) - bias);
            t = round_to_single(f30 * t);
            if (t < f31) {
                /* a random kick on the three velocity components (rand x 3) */
                static const u32 hi_at[3] = { 0x20, 0x28, 0x30 };
                static const u32 lo_at[3] = { 0x24, 0x2C, 0x34 };
                for (u32 k = 0; k < 3; k++) {
                    guest_call(ctx, K_rand);
                    const u32 r3 = ctx->gpr[3] ^ 0x80000000u;
                    wr(ctx, sp + lo_at[k], r3);
                    wr(ctx, sp + hi_at[k], 0x43300000u);
                    const f64 f4 = round_to_single(magic(0x43300000u, r3) - lfd(ctx, K_TWO52_BIAS));
                    const f64 f3b = lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_RAND_SCALE));
                    const f64 f2 = lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_KICK_BIAS));
                    const u32 vel = rd(ctx, sw + SWARM_VEL);
                    const f64 f1 = lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_KICK_AMOUNT));
                    f64 f0 = lfs(ctx, vel + off + 4u * k);
                    const f64 r = fmsubs(ctx, f3b, f4, f2);
                    f0 = fmadds(ctx, f1, r, f0);
                    stfs(ctx, vel + off + 4u * k, f0);
                }
            }
        }
        /* the velocity update (damped, plus the objects' pull) */
        const u32 r4i = (u32)i ^ 0x80000000u, r0d = (u32)d ^ 0x80000000u;
        const u32 r5 = off + 4, r6 = off + 8;
        u32 vel = rd(ctx, sw + SWARM_VEL);
        wr(ctx, sp + 0x34, r4i);
        wr(ctx, sp + 0x30, 0x43300000u);
        const f64 f0c = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_DAMP));
        f64 f2 = magic(0x43300000u, r4i);
        const f64 fv0 = lfs(ctx, vel + off);
        f2 = round_to_single(f2 - bias);
        wr(ctx, sp + 0x2C, r0d);
        wr(ctx, sp + 0x28, 0x43300000u);
        const f64 f5 = fmadds(ctx, f25, f2, f0c);
        f64 f0 = magic(0x43300000u, r0d);
        wr(ctx, sp + 0x24, r4i);
        const f64 f1v = fmadds(ctx, f5, fv0, f28);
        wr(ctx, sp + 0x20, 0x43300000u);
        const f64 f3 = round_to_single(f0 - bias);                              /* (double)d */
        stfs(ctx, vel + off, f1v);
        f0 = magic(0x43300000u, r4i);
        vel = rd(ctx, sw + SWARM_VEL);
        const f64 f4 = round_to_single(f0 - bias);                              /* (double)i */
        wr(ctx, sp + 0x3C, r0d);
        const f64 fv1 = lfs(ctx, vel + r5);
        wr(ctx, sp + 0x38, 0x43300000u);
        const f64 f1w = fmadds(ctx, f5, fv1, f27);
        f0 = magic(0x43300000u, r0d);
        stfs(ctx, vel + r5, f1w);
        const f64 f2d = round_to_single(f0 - bias);                             /* (double)d, second copy */
        vel = rd(ctx, sw + SWARM_VEL);
        const f64 fv2 = lfs(ctx, vel + r6);
        const f64 fz = fmadds(ctx, f5, fv2, f26);
        stfs(ctx, vel + r6, fz);
        /* positions += delta + pull + per-point slope terms */
        {
            u32 v = rd(ctx, sw + SWARM_VEL);
            u32 p = rd(ctx, sw + SWARM_POS);
            f64 a = lfs(ctx, v + off);
            f64 f1 = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_SLOPE_X));
            a = round_to_single(f28 + a);
            const f64 f5b = lfs(ctx, sp + STK_SWARM_DELTA_X);
            const f64 f6 = lfs(ctx, p + off);
            a = fmadds(ctx, f3, f1, a);
            a = round_to_single(f5b + a);
            a = round_to_single(f6 + a);
            stfs(ctx, p + off, a);
            const f64 c = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_Y_BIAS));
            v = rd(ctx, sw + SWARM_VEL);
            f1 = round_to_single(f27 + c);
            p = rd(ctx, sw + SWARM_POS);
            a = lfs(ctx, v + r5);
            const f64 f3c = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_SLOPE_Y));
            a = round_to_single(f1 + a);
            f1 = lfs(ctx, sp + STK_SWARM_DELTA_Y);
            const f64 f5c = lfs(ctx, p + r5);
            a = fmadds(ctx, f4, f3c, a);
            a = round_to_single(f1 + a);
            a = round_to_single(f5c + a);
            stfs(ctx, p + r5, a);
            v = rd(ctx, sw + SWARM_VEL);
            p = rd(ctx, sw + SWARM_POS);
            a = lfs(ctx, v + r6);
            f1 = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_SLOPE_Z));
            a = round_to_single(f26 + a);
            const f64 f3d = lfs(ctx, sp + STK_SWARM_DELTA_Z);
            const f64 f4c = lfs(ctx, p + r6);
            a = fmadds(ctx, f2d, f1, a);
            a = round_to_single(f3d + a);
            a = round_to_single(f4c + a);
            stfs(ctx, p + r6, a);
        }
        /* the three bounce checks: |position| > threshold pulls the velocity back toward the centre */
        {
            /* x */
            u32 p = rd(ctx, sw + SWARM_POS);
            setf(ctx, 1, lfs(ctx, p + off));
            guest_call(ctx, K_fabsf);
            if (ctx->fpr[1] > lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_LIMIT_XZ))) {
                const u32 p6 = rd(ctx, sw + SWARM_POS);
                const u32 v = rd(ctx, sw + SWARM_VEL);
                f64 g0 = lfs(ctx, p6 + off);
                const f64 k = lfs(ctx, sw + SWARM_SPRING_K);
                g0 = -g0;
                wr(ctx, sp + 0x3C, (u32)d ^ 0x80000000u);
                const f64 f4b = lfd(ctx, K_TWO52_BIAS);
                wr(ctx, sp + 0x38, 0x43300000u);
                f64 g1 = fmadds(ctx, k, g0, f28);
                g0 = lfs(ctx, v + off);
                const f64 f3e = lfd(ctx, sp + 0x38);
                g0 = round_to_single(g1 + g0);
                const f64 f2e = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_SLOPE_X));
                const f64 f3s = round_to_single(f3e - f4b);
                g0 = fmadds(ctx, f3s, f2e, g0);
                stfs(ctx, p6 + off, g0);
            }
            /* y */
            p = rd(ctx, sw + SWARM_POS);
            setf(ctx, 1, lfs(ctx, p + r5));
            guest_call(ctx, K_fabsf);
            if (ctx->fpr[1] > lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_LIMIT_Y))) {
                const u32 p6 = rd(ctx, sw + SWARM_POS);
                f64 g0 = lfs(ctx, p6 + r5);
                const f64 k = lfs(ctx, sw + SWARM_SPRING_K);
                g0 = -g0;
                const f64 f2e = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_Y_BIAS));
                const u32 v = rd(ctx, sw + SWARM_VEL);
                wr(ctx, sp + 0x3C, (u32)i ^ 0x80000000u);
                f64 g1 = fmadds(ctx, k, g0, f27);
                const f64 f4b = lfd(ctx, K_TWO52_BIAS);
                wr(ctx, sp + 0x38, 0x43300000u);
                g0 = lfs(ctx, v + r5);
                g1 = round_to_single(f2e + g1);
                const f64 f3e = lfd(ctx, sp + 0x38);
                const f64 f2f = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_SLOPE_Y));
                const f64 f3s = round_to_single(f3e - f4b);
                g0 = round_to_single(g1 + g0);
                g0 = fmadds(ctx, f3s, f2f, g0);
                stfs(ctx, p6 + r5, g0);
            }
            /* z */
            p = rd(ctx, sw + SWARM_POS);
            setf(ctx, 1, lfs(ctx, p + r6));
            guest_call(ctx, K_fabsf);
            if (ctx->fpr[1] > lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_LIMIT_XZ))) {
                const u32 p6 = rd(ctx, sw + SWARM_POS);
                f64 g0 = lfs(ctx, p6 + r6);
                const f64 k = lfs(ctx, sw + SWARM_SPRING_K);
                g0 = -g0;
                const u32 v = rd(ctx, sw + SWARM_VEL);
                wr(ctx, sp + 0x3C, (u32)d ^ 0x80000000u);
                const f64 f3b = lfd(ctx, K_TWO52_BIAS);
                wr(ctx, sp + 0x38, 0x43300000u);
                f64 g1 = fmadds(ctx, k, g0, f26);
                g0 = lfs(ctx, v + r6);
                const f64 f2e = lfd(ctx, sp + 0x38);
                g0 = round_to_single(g1 + g0);
                const f64 f1e = lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_SLOPE_Z));
                const f64 f2s = round_to_single(f2e - f3b);
                g0 = fmadds(ctx, f2s, f1e, g0);
                stfs(ctx, p6 + r6, g0);
            }
        }
        i += 1;
        off += 0xC;
    }
    port_frame_leave(ctx, 0xE0);
}

/* PSO3_ParticleSwarm_Init(swarm r3, count r4, f1 k_x, f2 k) (original: 0x801E0EFC, 74 ins, loops 1):
 * swarm+0x30 = f1 (single), swarm+0x44 = count, two operator-new'd arrays of count * 12 bytes at
 * +0x3C (positions) and +0x40 (velocities), swarm+0x34 = f2; for each i: Rand_SelectValueAlt2(swarm,
 * pos + 12*i, 0, f1 = r13-0x70AC) fills the position and the velocity is zeroed (r2-0x4868); then
 * +0x38 = 0, +0x48 = 0 and both centre vectors (+0x58, +0x4C) = the camera's +0x174 position (or
 * zeros without a camera). Returns the swarm. Host effect: allocation (OperatorNew) and whatever
 * Rand_SelectValueAlt2 does (random numbers). The loop runs count (signed) times. */
void port_ParticleSwarm_Init(CPUState* ctx) {
    const u32 sw = ctx->gpr[3];
    const s32 count = (s32)ctx->gpr[4];
    const f64 f30 = ctx->fpr[2];
    const u32 sp = port_frame_enter(ctx, 0x40);
    (void)sp;
    stfs(ctx, sw + SWARM_INIT_F1, ctx->fpr[1]);
    const u32 bytes = (u32)count * 0xCu;
    wr(ctx, sw + SWARM_COUNT, (u32)count);
    u32 r3 = guest_call(ctx, K_OperatorNew, bytes);
    wr(ctx, sw + SWARM_POS, r3);
    r3 = guest_call(ctx, K_OperatorNew, bytes);
    wr(ctx, sw + SWARM_VEL, r3);
    const f64 zero = lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_ZERO));
    u32 off = 0;
    s32 i = 0;
    stfs(ctx, sw + SWARM_SPRING_K, f30);
    while (i < (s32)rd(ctx, sw + SWARM_COUNT)) {
        const u32 pos = rd(ctx, sw + SWARM_POS) + off;
        setf(ctx, 1, lfs(ctx, SMALL_DATA_BELOW(SWARM_SD_LIMIT_XZ)));
        guest_call(ctx, PSO3_Rand_SelectValueAlt2, sw, pos, 0);                  /* Rand_SelectValueAlt2 */
        u32 vel = rd(ctx, sw + SWARM_VEL);
        i += 1;
        stfs(ctx, vel + off, zero);
        off += 0xC;
        vel = rd(ctx, sw + SWARM_VEL);
        stfs(ctx, vel + (off - 0xC + 4), zero);
        vel = rd(ctx, sw + SWARM_VEL);
        stfs(ctx, vel + (off - 0xC + 8), zero);
    }
    wr(ctx, sw + SWARM_FRAME, 0);
    wr(ctx, sw + SWARM_FLAG48, 0);
    const u32 cam = rd(ctx, G_GAME_CAMERA_OBJ);
    if (cam != 0) {
        guest_call(ctx, K_Vec3_Copy, sw + SWARM_CENTRE_X, cam + CAMERA_POS);
        const u32 cam2 = rd(ctx, G_GAME_CAMERA_OBJ);
        guest_call(ctx, K_Vec3_Copy, sw + SWARM_PREV_X, cam2 + CAMERA_POS);
    } else {
        const f64 z = lfs(ctx, CONST_POOL_BELOW(SWARM_POOL_ZERO));
        stfs(ctx, sw + SWARM_PREV_Z, z);
        stfs(ctx, sw + SWARM_PREV_Y, z);
        stfs(ctx, sw + SWARM_PREV_X, z);
        stfs(ctx, sw + SWARM_CENTRE_Z, z);
        stfs(ctx, sw + SWARM_CENTRE_Y, z);
        stfs(ctx, sw + SWARM_CENTRE_X, z);
    }
    ctx->gpr[3] = sw;
    port_frame_leave(ctx, 0x40);
}

/* PSO3_ParticleCtrlPos_CreateAndPlaySE(obj r3) (original: 0x80204260, 43 ins): copies obj+0x184..0x18C
 * to frame+0x14 and ParticleCtrlPos_NewFromTables(obj + 0x584, frame+0x14, 0x109); then a record
 * {obj+0x60 - 0x4000, 0, 0x4000} in frame+8 -> ParticleCtrl_NewById2(obj + 0x584, frame+8, 0x108)
 * stored in obj+0x548; SE_Play(0x40038F16, obj+0x174, 0, 0); TObjMotion_Set16_B8(obj, 9);
 * obj+0x544 = 0x5A. Host effect: plays a sound effect and creates particles. */
void port_ParticleCtrlPos_CreateAndPlaySE(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    const u32 sp = port_frame_enter(ctx, 0x30);
    /* copy the position and start the first effect */
    wr(ctx, sp + STK_COPY_X, rd(ctx, obj + FIG_ROT));
    wr(ctx, sp + STK_COPY_Y, rd(ctx, obj + FIG_ROT_Y));
    wr(ctx, sp + STK_COPY_Z, rd(ctx, obj + FIG_ROT_Z));
    guest_call(ctx, PSO3_ParticleCtrlPos_NewFromTables, obj + 0x584, sp + STK_COPY_X, 0x109);    /* ParticleCtrlPos_NewFromTables */
    /* second effect: record {obj+0x60 - 0x4000, 0, 0x4000}, handle kept in obj+0x548 */
    const u32 r5 = rd(ctx, obj + OBJ_YAW);
    const u32 r6 = r5 - 0x4000u;
    wr(ctx, sp + STK_VEC_Y, 0);
    wr(ctx, sp + STK_VEC_X, r6);
    wr(ctx, sp + STK_VEC_Z, 0x4000);
    const u32 h = guest_call(ctx, PSO3_ParticleCtrl_NewById2, obj + 0x584, sp + STK_VEC_X, 0x108, r6);   /* NewById2 */
    wr(ctx, obj + 0x548, h);
    /* sound, motion, then the 0x5A counter */
    guest_call(ctx, PSO3_SE_Play_80130608, 0x40038F16u, obj + FIG_POS, 0, 0);   /* SE_Play */
    guest_call(ctx, PSO3_TObjMotion_Set16_B8, obj, 9);                            /* TObjMotion_Set16_B8 */
    wr(ctx, obj + 0x544, 0x5A);
    port_frame_leave(ctx, 0x30);
}

/* ParticleCtrl fields (named in readability round 3). */
enum {
    RGBA_ALPHA = 0xC,   /* f32 alpha: 4th float of an r,g,b,a colour */
};

/* PSO3_ParticleCtrl_CopyRgba_Thunk2(idx r3, dst r4) (original: 0x80227048, 22 ins): when idx is
 * outside 0..15 the destination's four floats are set to r2-0x4208 (written +0xC, +8, +4, +0); then
 * TParticleCtrl_CopyRgba(dst, 0x804774E0 + idx * 16) - also for an out-of-range idx. */
void port_ParticleCtrl_CopyRgba_Thunk2(CPUState* ctx) {
    const s32 idx = (s32)ctx->gpr[3];
    const u32 dst = ctx->gpr[4];
    port_frame_enter(ctx, 0x10);
    if (idx < 0 || (u32)idx >= 0x10) {
        const f64 f0 = lfs(ctx, CONST_POOL_BELOW(POOL_RGBA_DEFAULT));
        stfs(ctx, dst + RGBA_ALPHA, f0);
        stfs(ctx, dst + 8, f0);
        stfs(ctx, dst + 4, f0);
        stfs(ctx, dst, f0);
    }
    ctx->gpr[3] = guest_call(ctx, PSO3_TParticleCtrl_CopyRgba_80035654, dst, G_PARTICLE_RGBA_TABLE + ((u32)idx << 4));
    port_frame_leave(ctx, 0x10);
}

/* PSO3_ParticleCtrl_CopyRgba_ThunkA(obj r3, steps r4) (original: 0x8029232C, 34 ins): the colours at
 * 0x8041E300 (-> frame+0x18) and 0x8041E310 (-> frame+8), step = r4 (10 when negative), then
 * CopyRgba_Thunk(obj + 0xA4, frame+0x18, frame+8, step). */
void port_ParticleCtrl_CopyRgba_ThunkA(CPUState* ctx) { copy_rgba_colors(ctx, G_PARTICLE_RGBA_A_SRC, G_PARTICLE_RGBA_A_DST); }

/* PSO3_ParticleCtrl_CopyRgba_ThunkB(obj r3, steps r4) (original: 0x802923B4, 34 ins): the same with
 * the tables 0x8041E2E0 and 0x8041E2F0. */
void port_ParticleCtrl_CopyRgba_ThunkB(CPUState* ctx) { copy_rgba_colors(ctx, G_PARTICLE_RGBA_B_SRC, G_PARTICLE_RGBA_B_DST); }

/* ParticleCtrl fields (named in readability round 3). */
enum {
    RGBA_END_G = 0x14,   /* f32 green of the fade end colour (RGBA_END + 4) */
    RGBA_END_B = 0x18,   /* f32 blue of the fade end colour (RGBA_END + 8) */
    RGBA_START_A = 0xC,   /* f32 alpha of the fade start colour (4th float at +0) */
    RGBA_END_A = 0x1C,   /* f32 alpha of the fade end colour (RGBA_END + 0xC) */
};

/* PSO3_ParticleCtrl_CopyRgba_Thunk7(ctl r3, dst r4) (original: 0x80293608, 50 ins): ctl+0x20 = step,
 * ctl+0x24 = steps. When step < steps: t = step / steps (both through the magic double, single
 * division) and dst[i] = ctl[i] + t * (ctl[4+i] - ctl[i]) for the four floats (fused); else the end
 * colour (ctl + 0x10) is copied (TParticleCtrl_CopyRgba(dst, ctl + 0x10)). */
void port_ParticleCtrl_CopyRgba_Thunk7(CPUState* ctx) {
    const u32 c = ctx->gpr[3], dst = ctx->gpr[4];
    const u32 sp = port_frame_enter(ctx, 0x20);
    const s32 step = (s32)rd(ctx, c + RGBA_STEP), steps = (s32)rd(ctx, c + RGBA_STEPS);
    /* fade finished: the end colour */
    if (step >= steps) {
        ctx->gpr[3] = guest_call(ctx, K_TParticleCtrl_CopyRgba, dst, c + RGBA_END);
    } else {
        /* t = step / steps; each component start + t * (end - start) */
        const f64 bias = lfd(ctx, G_PARTICLE_INT_TO_DOUBLE_BIAS);
        wr(ctx, sp + 0xC, (u32)step ^ 0x80000000u);
        const f64 f4 = lfs(ctx, c);
        wr(ctx, sp + 8, 0x43300000u);
        const f64 f0a = magic(0x43300000u, (u32)step ^ 0x80000000u);
        wr(ctx, sp + 0x14, (u32)steps ^ 0x80000000u);
        f64 f2 = round_to_single(f0a - bias);
        f64 f0 = lfs(ctx, c + RGBA_END);
        wr(ctx, sp + 0x10, 0x43300000u);
        f0 = round_to_single(f0 - f4);
        f64 f1 = magic(0x43300000u, (u32)steps ^ 0x80000000u);
        f1 = round_to_single(f1 - bias);
        f2 = round_to_single(f2 / f1);
        stfs(ctx, dst, fmadds(ctx, f2, f0, f4));
        f1 = lfs(ctx, c + 4);
        f0 = lfs(ctx, c + RGBA_END_G);
        f0 = round_to_single(f0 - f1);
        stfs(ctx, dst + 4, fmadds(ctx, f2, f0, f1));
        f1 = lfs(ctx, c + 8);
        f0 = lfs(ctx, c + RGBA_END_B);
        f0 = round_to_single(f0 - f1);
        stfs(ctx, dst + 8, fmadds(ctx, f2, f0, f1));
        f1 = lfs(ctx, c + RGBA_START_A);
        f0 = lfs(ctx, c + RGBA_END_A);
        f0 = round_to_single(f0 - f1);
        stfs(ctx, dst + RGBA_ALPHA, fmadds(ctx, f2, f0, f1));
    }
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleCtrl_CopyRgba_Thunk(ctl r3, a r4, b r5, steps r6) (original: 0x802936D0, 22 ins):
 * steps = max(r6, 0); CopyRgba(ctl, a); CopyRgba(ctl + 0x10, b); ctl+0x20 = 0; ctl+0x24 = steps. */
void port_ParticleCtrl_CopyRgba_Thunk(CPUState* ctx) {
    const u32 c = ctx->gpr[3], b = ctx->gpr[5];
    s32 steps = (s32)ctx->gpr[6];
    port_frame_enter(ctx, 0x20);
    /* clamp, copy start and end colours, restart the fade */
    if (steps < 0) steps = 0;
    guest_call(ctx, K_TParticleCtrl_CopyRgba, c, ctx->gpr[4]);
    guest_call(ctx, K_TParticleCtrl_CopyRgba, c + RGBA_END, b);
    wr(ctx, c + RGBA_STEP, 0);
    wr(ctx, c + RGBA_STEPS, (u32)steps);
    port_frame_leave(ctx, 0x20);
}

/* PSO3_ParticleSystem_CreateWithModel(obj r3) (original: 0x802E95F0, 56 ins): obj+0x334 = 2; a
 * particle 0x153 at obj+0x358 whose motion is set from BinModel_GetEntry(model r13-0x500C, 5) / r13-
 * 0x5008 (TObjMotion_SetTargetFlag200(p, e, r13-0x5008, 0, 0, f1 = r2-0x316C)); a particle 0x33 at
 * obj+0x38 with motion (r13-0x5CE0 model: GetMotion(0), GetEntryAux0C(1), GetEntry(0)) and
 * TObj_SetXY40(p, obj+0x68, obj+0x6C); obj+0xC0 = r2-0x3170. Host effect: creates particles. */
void port_ParticleSystem_CreateWithModel(CPUState* ctx) {
    const u32 obj = ctx->gpr[3];
    port_frame_enter(ctx, 0x20);
    /* state 2, then a particle with a model motion */
    wr(ctx, obj + 0x334, 2);
    u32 p = guest_call(ctx, K_Particle_Create, obj + 0x358, PTCL_153);
    if (p != 0) {
        const u32 e = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, rd(ctx, G_SD_TECHNIC_MODEL), 5);   /* BinModel_GetEntry */
        const u32 r5 = rd(ctx, G_SD_TECHNIC_TEXLIST);
        setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_MODEL_MOTION_F1)));
        guest_call(ctx, K_TObjMotion_SetTargetFlag200, p, e, r5, 0, 0);
    }
    /* second particle, sized from the object */
    p = guest_call(ctx, K_Particle_Create, obj + OBJ_POS, PTCL_33);
    if (p != 0) {
        const u32 motion = guest_call(ctx, PSO3_BinModel_GetMotion, rd(ctx, G_ICE_EFF_MODEL), 0);  /* GetMotion */
        const u32 aux = guest_call(ctx, PSO3_BinModel_GetEntryAux0C_8001B69C, rd(ctx, G_ICE_EFF_MODEL), 1);     /* GetEntryAux0C */
        const u32 e = guest_call(ctx, PSO3_BinModel_GetEntry_8001B6B0, rd(ctx, G_ICE_EFF_MODEL), 0);       /* GetEntry */
        setf(ctx, 1, lfs(ctx, CONST_POOL_BELOW(POOL_MODEL_MOTION_F1)));
        guest_call(ctx, K_TObjMotion_SetTargetFlag200, p, e, aux, motion, 0);
        setf(ctx, 1, lfs(ctx, obj + OBJ_SCALE));
        setf(ctx, 2, lfs(ctx, obj + OBJ_SCALE_Y));
        guest_call(ctx, K_TObj_SetXY40, p);
    }
    /* clear obj+0xC0 */
    stfs(ctx, obj + MOTION_FRAME, lfs(ctx, CONST_POOL_BELOW(POOL_ZERO_3170)));
    port_frame_leave(ctx, 0x20);
}
